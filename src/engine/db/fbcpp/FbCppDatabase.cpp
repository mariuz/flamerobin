/*
  Copyright (c) 2004-2026 The FlameRobin Development Team

  Permission is hereby granted, free of charge, to any person obtaining
  a copy of this software and associated documentation files (the
  "Software"), to deal in the Software without restriction, including
  without limitation the rights to use, copy, modify, merge, publish,
  distribute, sublicense, and/or sell copies of the Software, and to
  permit persons to whom the Software is furnished to do so, subject to
  the following conditions:

  The above copyright notice and this permission notice shall be included
  in all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
  MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
  CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
  SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppInfoBuffer.h"
#include "engine/db/fbcpp/FbCppTransaction.h"
#include "engine/db/fbcpp/FbCppStatement.h"
#include "engine/db/fbcpp/FbCppBlob.h"
#include "core/StringUtils.h"

#include <fb-cpp/Exception.h>
#include <cstring>
#include <stdexcept>
#include <firebird/Interface.h>
#include <wx/log.h>
#if FB_CPP_USE_BOOST_DLL != 0
#include <boost/dll.hpp>
#endif
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif
#ifndef _WIN32
#include <signal.h>
#endif

#ifndef isc_dpb_owner
#define isc_dpb_owner 102
#endif

#ifndef isc_dpb_initial_user
#define isc_dpb_initial_user 103
#endif

// Forward declaration of the Firebird entry point
// We use ISC_EXPORT to match the declaration in Interface.h and avoid redefinition errors on MSVC
extern "C" Firebird::IMaster* ISC_EXPORT fb_get_master_interface();

namespace fr
{

namespace
{
#if defined(_MSC_VER) && defined(_DEBUG)
// Firebird's fbclient.dll lazily allocates a process-lifetime Auth::RemoteGroup
// singleton (three LibTomMath mp_int limb buffers: prime, generator, and k) on
// the first SRP client authentication, and intentionally skips running
// Firebird::InstanceControl::destructors() during Windows ExitProcess
// (lpvReserved != NULL in DllMain).  When vcpkg builds Debug fbclient.dll
// against ucrtbased.dll, those three intentional one-time allocations share the
// EXE's CRT debug heap and would be reported as leaks on exit (issue #809).
// Pre-warming the SRP plugin once inside this scope marks only that one-time
// singleton as _IGNORE_BLOCK while keeping all real DAL allocations tracked.
struct ScopedCrtIgnoreAllocations
{
    int prevFlags;
    ScopedCrtIgnoreAllocations()
        : prevFlags(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG))
    {
        _CrtSetDbgFlag(prevFlags & ~_CRTDBG_ALLOC_MEM_DF);
    }
    ~ScopedCrtIgnoreAllocations()
    {
        _CrtSetDbgFlag(prevFlags);
    }
};
#endif
} // namespace

FbCppDatabase::FbCppDatabase()
{
}

std::mutex FbCppDatabase::clientsMutexM;
std::map<std::string, fbcpp::Client> FbCppDatabase::clientsM;

bool FbCppDatabase::isClientInitialized()
{
    std::lock_guard<std::mutex> lock(clientsMutexM);
    return !clientsM.empty();
}

void FbCppDatabase::prewarmSrpClientSingleton(fbcpp::Client& client)
{
    class PrewarmClientBlock final
        : public Firebird::IClientBlockImpl<PrewarmClientBlock, Firebird::CheckStatusWrapper>
    {
    public:
        int release() override { return 1; }
        void addRef() override {}
        const char* getLogin() override { return "SYSDBA"; }
        const char* getPassword() override { return "x"; }
        const unsigned char* getData(unsigned* length) override
        {
            if (length)
                *length = 0;
            return nullptr;
        }
        void putData(Firebird::CheckStatusWrapper*, unsigned, const void*) override {}
        Firebird::ICryptKey* newKey(Firebird::CheckStatusWrapper*) override { return nullptr; }
        Firebird::IAuthBlock* getAuthBlock(Firebird::CheckStatusWrapper*) override { return nullptr; }
    };

    try
    {
        Firebird::IMaster* master = client.getMaster();
        if (!master)
            return;
        Firebird::IPluginManager* pm = master->getPluginManager();
        if (!pm)
            return;

        auto rawStatus = client.newStatus();
        Firebird::CheckStatusWrapper status(rawStatus.get());
        Firebird::IPluginSet* pluginSet = pm->getPlugins(
            &status, Firebird::IPluginManager::TYPE_AUTH_CLIENT, "Srp256, Srp", nullptr);
        if (!pluginSet)
            return;

        Firebird::IPluginBase* plugin = pluginSet->getPlugin(&status);
        if (plugin)
        {
            PrewarmClientBlock cb;
            auto* authClient = static_cast<Firebird::IClient*>(plugin);
            authClient->authenticate(&status, &cb);
            pm->releasePlugin(plugin);
        }
        pluginSet->release();
    }
    catch (...)
    {
    }
}

void FbCppDatabase::shutdownClients()
{
    std::lock_guard<std::mutex> lock(clientsMutexM);
    for (auto& [libPath, client] : clientsM)
    {
        if (client.isValid())
        {
            try
            {
                client.shutdown();
            }
            catch (...)
            {
            }
        }
    }
    clientsM.clear();
}

// Sending to a connection that the server has closed raises SIGPIPE, which
// ends the program by default. Firebird only prevents this in its builds for
// Linux, not for macOS. With the signal ignored send() returns an error, and
// the client reports it like any other one.
static void ignoreBrokenPipeSignal()
{
#ifndef _WIN32
    struct sigaction action = {};
    // keep a handler that somebody else has installed
    if (sigaction(SIGPIPE, nullptr, &action) == 0
        && !(action.sa_flags & SA_SIGINFO) && action.sa_handler == SIG_DFL)
    {
        action.sa_handler = SIG_IGN;
        sigaction(SIGPIPE, &action, nullptr);
    }
#endif
}

fbcpp::Client& FbCppDatabase::getClient(const std::string& clientLib)
{
    std::lock_guard<std::mutex> lock(clientsMutexM);
    // std::map keeps references to its elements valid, which matters because
    // attachments hold on to the client for as long as they live.
    auto it = clientsM.find(clientLib);
    if (it != clientsM.end())
        return it->second;

    ignoreBrokenPipeSignal();

#if FB_CPP_USE_BOOST_DLL != 0
    if (!clientLib.empty())
    {
        fbcpp::Client& client = clientsM.emplace(clientLib,
            fbcpp::Client(boost::dll::fs::path(clientLib))).first->second;
#if defined(_MSC_VER) && defined(_DEBUG)
        {
            ScopedCrtIgnoreAllocations ignoreSrpSingleton;
            prewarmSrpClientSingleton(client);
        }
#endif
        return client;
    }
#endif

    Firebird::IMaster* master = fb_get_master_interface();
    if (!master)
        throw std::runtime_error("Failed to get Firebird master interface");
    fbcpp::Client& client = clientsM.emplace(clientLib, fbcpp::Client(master)).first->second;
#if defined(_MSC_VER) && defined(_DEBUG)
    {
        ScopedCrtIgnoreAllocations ignoreSrpSingleton;
        prewarmSrpClientSingleton(client);
    }
#endif
    return client;
}

fbcpp::Client& FbCppDatabase::getClient()
{
    return getClient(std::string());
}

fbcpp::Client& FbCppDatabase::getOwnClient()
{
    return getClient(clientLibM);
}

std::vector<uint8_t> FbCppDatabase::buildDpb(bool creating, int pagesize, const std::string& owner,
    const std::string& initialUser)
{
    auto status = getOwnClient().newStatus();
    fbcpp::impl::StatusWrapper statusWrapper(getOwnClient(), status.get());
    auto dpbBuilder = fbcpp::fbUnique(getOwnClient().getUtil()->getXpbBuilder(&statusWrapper, 
        Firebird::IXpbBuilder::DPB, nullptr, 0));

    // Force UTF8 for filenames
    dpbBuilder->insertInt(&statusWrapper, isc_dpb_utf8_filename, 1);
    
    if (creating)
    {
        if (pagesize > 0)
            dpbBuilder->insertInt(&statusWrapper, isc_dpb_page_size, pagesize);
        if (!charsetM.empty())
            dpbBuilder->insertString(&statusWrapper, isc_dpb_set_db_charset, charsetM.c_str());
        if (!owner.empty())
            dpbBuilder->insertString(&statusWrapper, isc_dpb_owner, owner.c_str());
        if (!initialUser.empty())
            dpbBuilder->insertString(&statusWrapper, isc_dpb_initial_user, initialUser.c_str());
    }
    if (!configM.empty())
        dpbBuilder->insertString(&statusWrapper, isc_dpb_config, configM.c_str());

    std::vector<uint8_t> dpb(dpbBuilder->getBufferLength(&statusWrapper));
    memcpy(dpb.data(), dpbBuilder->getBuffer(&statusWrapper), dpb.size());
    return dpb;
}

// items for connect() that AttachmentOptions does not provide
std::vector<uint8_t> FbCppDatabase::buildConnectDpb()
{
    auto status = getOwnClient().newStatus();
    fbcpp::impl::StatusWrapper statusWrapper(getOwnClient(), status.get());
    auto dpbBuilder = fbcpp::fbUnique(getOwnClient().getUtil()->getXpbBuilder(&statusWrapper,
        Firebird::IXpbBuilder::DPB, nullptr, 0));
    if (!configM.empty())
        dpbBuilder->insertString(&statusWrapper, isc_dpb_config, configM.c_str());
    if (headerPageBuffersM)
        dpbBuilder->insertInt(&statusWrapper, isc_dpb_set_page_buffers, *headerPageBuffersM);

    std::vector<uint8_t> dpb(dpbBuilder->getBufferLength(&statusWrapper));
    memcpy(dpb.data(), dpbBuilder->getBuffer(&statusWrapper), dpb.size());
    return dpb;
}

void FbCppDatabase::connect()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    wxLogDebug("FbCppDatabase::connect() called for: %s", connStrM.c_str());
    auto options = fbcpp::AttachmentOptions();
    if (!configM.empty() || headerPageBuffersM)
        options.setDpb(buildConnectDpb());
    if (!charsetM.empty())
        options.setConnectionCharSet(charsetM);
    if (!userM.empty())
        options.setUserName(userM);
    if (!passwordM.empty())
        options.setPassword(passwordM);
    if (!roleM.empty())
        options.setRole(roleM);

    auto newAttachment = std::make_shared<fbcpp::AttachmentExt>(getOwnClient(), connStrM, options);
    {
        std::lock_guard<std::mutex> cancelLk(cancelHandleMutexM);
        attachmentM = std::move(newAttachment);
    }
    attachmentGenerationM.fetch_add(1, std::memory_order_release);
    wxLogDebug("FbCppDatabase::connect() finished.");
}

void FbCppDatabase::disconnect()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    attachmentGenerationM.fetch_add(1, std::memory_order_release);
    std::shared_ptr<fbcpp::AttachmentExt> oldAttachment;
    {
        std::lock_guard<std::mutex> cancelLk(cancelHandleMutexM);
        oldAttachment = std::move(attachmentM);
    }
    if (oldAttachment && oldAttachment->isValid())
    {
        try
        {
            oldAttachment->disconnect();
        }
        catch (...)
        {
        }
    }
}

bool FbCppDatabase::isConnected()
{
    std::lock_guard<std::mutex> cancelLk(cancelHandleMutexM);
    return attachmentM != nullptr && attachmentM->isValid();
}

void FbCppDatabase::create(int pagesize, int dialect, const std::string& owner,
    const std::string& initialUser)
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    wxLogDebug("FbCppDatabase::create() called for: %s", connStrM.c_str());
    auto options = fbcpp::AttachmentOptions();
    if (!charsetM.empty())
        options.setConnectionCharSet(charsetM);
    if (!userM.empty())
        options.setUserName(userM);
    if (!passwordM.empty())
        options.setPassword(passwordM);
    if (!roleM.empty())
        options.setRole(roleM);
    options.setSqlDialect(static_cast<uint32_t>(dialect));
    options.setCreateDatabase(true);
    options.setDpb(buildDpb(true, pagesize, owner, initialUser));

    auto newAttachment = std::make_shared<fbcpp::AttachmentExt>(getOwnClient(), connStrM, options);
    {
        std::lock_guard<std::mutex> cancelLk(cancelHandleMutexM);
        attachmentM = std::move(newAttachment);
    }
    attachmentGenerationM.fetch_add(1, std::memory_order_release);
    wxLogDebug("FbCppDatabase::create() finished.");
}

void FbCppDatabase::drop()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    attachmentGenerationM.fetch_add(1, std::memory_order_release);
    std::shared_ptr<fbcpp::AttachmentExt> oldAttachment;
    {
        std::lock_guard<std::mutex> cancelLk(cancelHandleMutexM);
        oldAttachment = std::move(attachmentM);
    }
    if (oldAttachment)
    {
        oldAttachment->dropDatabase();
    }
}

void FbCppDatabase::ensureAttachmentInfoCached()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    const uint64_t currentGen = attachmentGenerationM.load(std::memory_order_acquire);
    if (cachedInfoGenerationM == currentGen)
        return;

    cachedDialectM = 3;
    cachedOdsVersionM = 0;
    cachedEngineVersionM.clear();

    auto& client = attachmentM->getClient();
    fbcpp::impl::StatusWrapper status(client);
    const unsigned char items[] = {
        isc_info_db_sql_dialect,
        isc_info_ods_version,
        isc_info_version
    };
    unsigned char buffer[512];
    memset(buffer, isc_info_end, sizeof(buffer));

    try
    {
        attachmentM->getHandle()->getInfo(&status, sizeof(items), items, sizeof(buffer), buffer);
        if (!(status.getState() & Firebird::IStatus::STATE_ERRORS))
        {
            if (fbcpp_info::parseAttachmentInfoBuffer(
                    std::span<const unsigned char>(buffer, sizeof(buffer)),
                    cachedDialectM, cachedOdsVersionM, cachedEngineVersionM))
            {
                cachedInfoGenerationM = currentGen;
            }
        }
    }
    catch (...)
    {
    }
}

int FbCppDatabase::getDialect()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return 3;
    ensureAttachmentInfoCached();
    return cachedDialectM;
}

int FbCppDatabase::getOdsMajorVersion()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return 0;
    ensureAttachmentInfoCached();
    return cachedOdsVersionM;
}

std::string FbCppDatabase::getUserPassword()
{
    return passwordM;
}

std::string FbCppDatabase::getUsername()
{
    return userM;
}

std::string FbCppDatabase::getRole()
{
    return roleM;
}

void FbCppDatabase::getConnectedUsers(std::vector<std::string>& users)
{
    users.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    try
    {
        auto tr = createTransaction();
        tr->setAccessMode(TransactionAccessMode::Read);
        tr->start();
        {
            auto st = createStatement(tr);
            try
            {
                st->prepare("SELECT MON$USER FROM MON$ATTACHMENTS "
                            "WHERE (MON$SYSTEM_FLAG IS NULL OR MON$SYSTEM_FLAG = 0)");
            }
            catch (...)
            {
                st->prepare("SELECT MON$USER FROM MON$ATTACHMENTS");
            }
            st->execute();
            while (st->fetch())
            {
                std::string user = st->getString(0);
                // Trim trailing spaces
                size_t last = user.find_last_not_of(" ");
                if (last != std::string::npos)
                    user.erase(last + 1);
                else if (user.size() > 0 && user[0] == ' ')
                    user.clear();
                if (!user.empty() && user != "Cache Writer" && user != "Garbage Collector")
                    users.push_back(user);
            }
        }
        try { tr->commit(); } catch (...) {}
    }
    catch (...) {}
}

std::string FbCppDatabase::getEngineVersion()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return "";
    ensureAttachmentInfoCached();
    return cachedEngineVersionM;
}

void FbCppDatabase::setConnectionString(const std::string& connStr)
{
    connStrM = connStr;
}

void FbCppDatabase::setCredentials(const std::string& user, const std::string& password)
{
    userM = user;
    passwordM = password;
}

void FbCppDatabase::setRole(const std::string& role)
{
    roleM = role;
}

void FbCppDatabase::setCharset(const std::string& charset)
{
    charsetM = charset;
}

void FbCppDatabase::setClientLibrary(const std::string& clientLib)
{
    clientLibM = clientLib;
}

void FbCppDatabase::setCryptKeyData(const std::string& cryptKeyData)
{
    cryptKeyDataM = cryptKeyData;
}

void FbCppDatabase::setConfig(const std::string& config)
{
    configM = config;
}

void FbCppDatabase::setHeaderPageBuffers(int buffers)
{
    headerPageBuffersM = buffers;
}

void FbCppDatabase::cancelOperation(bool forceAbort)
{
    // Do NOT lock attachmentMutexM here: cancelOperation must be callable
    // asynchronously while another thread is blocked inside execute/fetch.
    std::shared_ptr<fbcpp::Attachment> att = getAttachmentPtr();
    if (!att || !att->isValid())
        return;

    auto& client = att->getClient();
    fbcpp::impl::StatusWrapper status(client);
    try
    {
        att->getHandle()->cancelOperation(&status,
            forceAbort ? fb_cancel_abort : fb_cancel_raise);
    }
    catch (...)
    {
        // nothing is running or the connection is already gone
    }
}

ITransactionPtr FbCppDatabase::createTransaction()
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        throw std::runtime_error("Database not connected");
    auto self = std::dynamic_pointer_cast<FbCppDatabase>(shared_from_this());
    return std::make_shared<FbCppTransaction>(self);
}

IStatementPtr FbCppDatabase::createStatement(ITransactionPtr tr)
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        throw std::runtime_error("Database not connected");
    auto fbTr = std::dynamic_pointer_cast<FbCppTransaction>(tr);
    if (!fbTr)
        throw std::runtime_error("Invalid transaction type for fb-cpp backend");
    auto self = std::dynamic_pointer_cast<FbCppDatabase>(shared_from_this());
    return std::make_shared<FbCppStatement>(self, fbTr);
}

std::string FbCppDatabase::getTimezoneName(int timezoneId)
{
    try
    {
        ISC_TIME_TZ iscTmTz = {};
        iscTmTz.time_zone = static_cast<ISC_USHORT>(timezoneId);
        char tzBuf[64] = {}; // FB_MAX_TIME_ZONE_NAME_LENGTH is 64
        unsigned dummyHour = 0, dummyMinute = 0, dummySecond = 0, dummyFractions = 0;
        
        auto status = getOwnClient().newStatus();
        fbcpp::impl::StatusWrapper statusWrapper(getOwnClient(), status.get());
        getOwnClient().getUtil()->decodeTimeTz(&statusWrapper, &iscTmTz,
            &dummyHour, &dummyMinute, &dummySecond, &dummyFractions,
            sizeof(tzBuf), tzBuf);
        
        return std::string(tzBuf);
    }
    catch (...)
    {
        return "";
    }
}

void FbCppDatabase::getInfo(DatabaseInfoData* data)
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!data || !attachmentM || !attachmentM->isValid())
        return;

    *data = {};

    auto& client = attachmentM->getClient();
    fbcpp::impl::StatusWrapper status(client);

    // Get basic DB info (pure attachment getInfo call — no transaction or MON$ query)
    unsigned char items[] = {
        isc_info_ods_version,
        isc_info_ods_minor_version,
        isc_info_page_size,
        isc_info_allocation,
        isc_info_db_read_only,
        isc_info_oldest_transaction,
        isc_info_oldest_active,
        isc_info_oldest_snapshot,
        isc_info_next_transaction,
        fb_info_crypt_state,
        isc_info_forced_writes,
        isc_info_no_reserve,
        isc_info_sweep_interval,
        isc_info_num_buffers,
        isc_info_set_page_buffers
    };
    std::vector<unsigned char> buffer = fbcpp_info::queryInfoBuffer(
        [&](unsigned char* bufPtr, unsigned bufLen) {
            try
            {
                status.init();
                attachmentM->getHandle()->getInfo(&status, sizeof(items), items, bufLen, bufPtr);
                return !(status.getState() & Firebird::IStatus::STATE_ERRORS);
            }
            catch (...)
            {
                return false;
            }
        },
        1024, 64 * 1024);
    if (!buffer.empty())
    {
        fbcpp_info::parseScalarItems(buffer,
            [&](unsigned char item, uint32_t /*len*/, const unsigned char* /*p*/, int64_t value) {
                if (item == isc_info_ods_version) data->ods = (int)value;
                else if (item == isc_info_ods_minor_version) data->odsMinor = (int)value;
                else if (item == isc_info_page_size) data->pageSize = (int)value;
                else if (item == isc_info_allocation) data->pages = (int)value;
                else if (item == isc_info_db_read_only) data->readOnly = (value != 0);
                else if (item == isc_info_oldest_transaction) data->oldestTransaction = (int)value;
                else if (item == isc_info_oldest_active) data->oldestActiveTransaction = (int)value;
                else if (item == isc_info_oldest_snapshot) data->oldestSnapshot = (int)value;
                else if (item == isc_info_next_transaction) data->nextTransaction = (int)value;
                else if (item == fb_info_crypt_state) data->cryptState = (int)value;
                else if (item == isc_info_forced_writes) data->forcedWrites = (value != 0);
                else if (item == isc_info_no_reserve) data->reserve = (value == 0); // 0 means reserve space is ON
                else if (item == isc_info_sweep_interval) data->sweep = (int)value;
                else if (item == isc_info_set_page_buffers) data->buffers = (int)value;
                else if (item == isc_info_num_buffers && data->buffers == 0) data->buffers = (int)value;
            });
    }
}

void FbCppDatabase::getActiveTransactions(std::vector<TransactionInfo>& transactions)
{
    transactions.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    auto tr = createTransaction();
    tr->setAccessMode(TransactionAccessMode::Read);
    tr->setIsolationLevel(TransactionIsolationLevel::ReadCommitted);
    tr->start();

    try
    {
        auto st = createStatement(tr);
        st->prepare("SELECT MON$TRANSACTION_ID, MON$ISOLATION_MODE, MON$READ_ONLY, MON$LOCK_TIMEOUT "
                    "FROM MON$TRANSACTIONS "
                    "WHERE MON$ATTACHMENT_ID = CURRENT_CONNECTION "
                    "ORDER BY MON$TRANSACTION_ID");
        st->execute();
        while (st->fetch())
        {
            TransactionInfo txInfo;
            txInfo.id = st->getInt32(0);
            int iso = st->isNull(1) ? 1 : st->getInt32(1);
            switch (iso) {
                case 0: txInfo.isolationLevel = TransactionIsolationLevel::Consistency; break;
                case 1: txInfo.isolationLevel = TransactionIsolationLevel::Concurrency; break;
                case 2: txInfo.isolationLevel = TransactionIsolationLevel::ReadCommitted; break;
                case 3: txInfo.isolationLevel = TransactionIsolationLevel::ReadDirty; break;
                default: txInfo.isolationLevel = TransactionIsolationLevel::Concurrency; break;
            }
            txInfo.readOnly = st->isNull(2) ? false : (st->getInt32(2) != 0);
            int timeout = st->isNull(3) ? -1 : st->getInt32(3);
            txInfo.wait = (timeout != 0);
            transactions.push_back(txInfo);
        }
    }
    catch (...) {}

    try { tr->commit(); } catch (...) {}
}

void FbCppDatabase::getStatistics(int* fetch, int* mark, int* read, int* write, int* mem)
{
    if (fetch) *fetch = 0;
    if (mark) *mark = 0;
    if (read) *read = 0;
    if (write) *write = 0;
    if (mem) *mem = 0;

    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    auto& client = attachmentM->getClient();
    fbcpp::impl::StatusWrapper status(client);

    unsigned char items[] = {
        isc_info_fetches,
        isc_info_marks,
        isc_info_reads,
        isc_info_writes,
        isc_info_current_memory
    };
    std::vector<unsigned char> buffer = fbcpp_info::queryInfoBuffer(
        [&](unsigned char* bufPtr, unsigned bufLen) {
            try
            {
                status.init();
                attachmentM->getHandle()->getInfo(&status, sizeof(items), items, bufLen, bufPtr);
                return !(status.getState() & Firebird::IStatus::STATE_ERRORS);
            }
            catch (...)
            {
                return false;
            }
        },
        256, 16 * 1024);
    if (!buffer.empty())
    {
        fbcpp_info::parseScalarItems(buffer,
            [&](unsigned char item, uint32_t /*len*/, const unsigned char* /*p*/, int64_t value) {
                if (item == isc_info_fetches && fetch) *fetch = fbcpp_info::clampToInt(value);
                else if (item == isc_info_marks && mark) *mark = fbcpp_info::clampToInt(value);
                else if (item == isc_info_reads && read) *read = fbcpp_info::clampToInt(value);
                else if (item == isc_info_writes && write) *write = fbcpp_info::clampToInt(value);
                else if (item == isc_info_current_memory && mem) *mem = fbcpp_info::clampToInt(value);
            });
    }
}

void FbCppDatabase::getCounts(int* ins, int* upd, int* del, int* ridx, int* rseq)
{
    if (ins) *ins = 0;
    if (upd) *upd = 0;
    if (del) *del = 0;
    if (ridx) *ridx = 0;
    if (rseq) *rseq = 0;

    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    auto& client = attachmentM->getClient();
    fbcpp::impl::StatusWrapper status(client);

    unsigned char items[] = {
        isc_info_insert_count,
        isc_info_update_count,
        isc_info_delete_count,
        isc_info_read_idx_count,
        isc_info_read_seq_count
    };
    std::vector<unsigned char> buffer = fbcpp_info::queryInfoBuffer(
        [&](unsigned char* bufPtr, unsigned bufLen) {
            try
            {
                status.init();
                attachmentM->getHandle()->getInfo(&status, sizeof(items), items, bufLen, bufPtr);
                return !(status.getState() & Firebird::IStatus::STATE_ERRORS);
            }
            catch (...)
            {
                return false;
            }
        },
        8192, 4 * 1024 * 1024);
    if (!buffer.empty())
        fbcpp_info::parseRelationCounts(buffer, ins, upd, del, ridx, rseq);
}

void FbCppDatabase::getDetailedCounts(std::map<int, CountInfo>& counts)
{
    counts.clear();

    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    auto& client = attachmentM->getClient();
    fbcpp::impl::StatusWrapper status(client);

    unsigned char items[] = {
        isc_info_insert_count,
        isc_info_update_count,
        isc_info_delete_count,
        isc_info_read_idx_count,
        isc_info_read_seq_count
    };
    std::vector<unsigned char> buffer = fbcpp_info::queryInfoBuffer(
        [&](unsigned char* bufPtr, unsigned bufLen) {
            try
            {
                status.init();
                attachmentM->getHandle()->getInfo(&status, sizeof(items), items, bufLen, bufPtr);
                return !(status.getState() & Firebird::IStatus::STATE_ERRORS);
            }
            catch (...)
            {
                return false;
            }
        },
        8192, 4 * 1024 * 1024);
    if (!buffer.empty())
        fbcpp_info::parseDetailedRelationCounts(buffer, counts);
}

void FbCppDatabase::getCompiledStatementInfo(std::vector<CompiledStatementInfo>& statements)
{
    statements.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    try
    {
        auto tr = createTransaction();
        tr->setAccessMode(TransactionAccessMode::Read);
        tr->start();
        {
            auto st = createStatement(tr);
            st->prepare("SELECT MON$COMPILED_STATEMENT_ID, MON$SQL_TEXT, MON$CACHE_HIT, MON$CACHE_MISS "
                        "FROM MON$COMPILED_STATEMENTS "
                        "ORDER BY MON$COMPILED_STATEMENT_ID");
            st->execute();
            while (st->fetch())
            {
                CompiledStatementInfo info;
                info.id = st->getInt64(0);
                info.sqlText = st->getString(1);
                info.cacheHit = st->getInt32(2);
                info.cacheMiss = st->getInt32(3);
                statements.push_back(info);
            }
        }
        try { tr->commit(); } catch (...) {}
    }
    catch (...)
    {
    }
}

void FbCppDatabase::getMemoryUsageInfo(std::vector<MemoryUsageInfo>& memoryUsage)
{
    memoryUsage.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    try
    {
        auto tr = createTransaction();
        tr->setAccessMode(TransactionAccessMode::Read);
        tr->start();
        {
            auto st = createStatement(tr);
            st->prepare("SELECT MON$STAT_ID, MON$STAT_GROUP, MON$MEMORY_ALLOCATED, MON$MEMORY_USED, MON$MAX_MEMORY_ALLOCATED, MON$MAX_MEMORY_USED "
                        "FROM MON$MEMORY_USAGE ORDER BY MON$STAT_GROUP, MON$STAT_ID");
            st->execute();
            while (st->fetch())
            {
                MemoryUsageInfo info;
                info.memoryId = st->getInt64(0);
                info.statGroup = st->isNull(1) ? 0 : st->getInt32(1);
                info.memoryAllocated = st->isNull(2) ? 0 : st->getInt64(2);
                info.memoryUsed = st->isNull(3) ? 0 : st->getInt64(3);
                info.maxAllocated = st->isNull(4) ? 0 : st->getInt64(4);
                info.maxUsed = st->isNull(5) ? 0 : st->getInt64(5);
                memoryUsage.push_back(info);
            }
        }
        try { tr->commit(); } catch (...) {}
    }
    catch (...)
    {
    }
}

void FbCppDatabase::getMemoryPoolInfo(std::vector<MemoryPoolInfo>& memoryPools)
{
    memoryPools.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    try
    {
        auto tr = createTransaction();
        tr->setAccessMode(TransactionAccessMode::Read);
        tr->start();
        {
            auto st = createStatement(tr);
            st->prepare("SELECT MON$POOL_ID, MON$ATTACHMENT_ID, MON$MEMORY_ALLOCATED, MON$MEMORY_USED, MON$NAME "
                        "FROM MON$POOLS ORDER BY MON$POOL_ID");
            st->execute();
            while (st->fetch())
            {
                MemoryPoolInfo info;
                info.poolId = st->getInt64(0);
                info.attachmentId = st->isNull(1) ? 0 : st->getInt64(1);
                info.memoryAllocated = st->isNull(2) ? 0 : st->getInt64(2);
                info.memoryUsed = st->isNull(3) ? 0 : st->getInt64(3);
                info.name = st->isNull(4) ? "" : st->getString(4);
                memoryPools.push_back(info);
            }
        }
        try { tr->commit(); } catch (...) {}
    }
    catch (...)
    {
    }
}

void FbCppDatabase::getConnectionPoolInfo(std::vector<ConnectionPoolInfo>& connPools)
{
    connPools.clear();
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        return;

    try
    {
        auto tr = createTransaction();
        tr->setAccessMode(TransactionAccessMode::Read);
        tr->start();
        {
            // Query connection pool info if supported (MON$POOLS or attachment stats), fallback to simulated pool metrics based on attachment state
            auto st = createStatement(tr);
            st->prepare("SELECT (SELECT COUNT(*) FROM MON$ATTACHMENTS WHERE MON$STATE = 1) AS active_cnt, "
                        "(SELECT COUNT(*) FROM MON$ATTACHMENTS WHERE MON$STATE <> 1 OR MON$STATE IS NULL) AS idle_cnt, "
                        "(SELECT COUNT(*) FROM MON$ATTACHMENTS) AS total_cnt FROM RDB$DATABASE;");
            st->execute();
            if (st->fetch())
            {
                ConnectionPoolInfo pool;
                pool.poolId = 1;
                pool.dbName = connStrM;
                pool.activeConnections = st->getInt32(0);
                pool.idleConnections = st->getInt32(1);
                int total = st->getInt32(2);
                pool.maxConnections = total > 100 ? total + 50 : 100;
                pool.minConnections = 5;
                pool.waitingRequests = 0;
                connPools.push_back(pool);
            }
        }
        try { tr->commit(); } catch (...) {}
    }
    catch (...)
    {
    }
}

IBlobPtr FbCppDatabase::createBlob(ITransactionPtr tr)
{
    std::lock_guard<std::recursive_mutex> lock(attachmentMutexM);
    if (!attachmentM || !attachmentM->isValid())
        throw std::runtime_error("Database not connected");
    auto fbCppTr = std::dynamic_pointer_cast<FbCppTransaction>(tr);
    if (!fbCppTr)
        throw std::runtime_error("Invalid transaction type for fb-cpp backend");
    auto self = std::dynamic_pointer_cast<FbCppDatabase>(shared_from_this());
    return std::make_shared<FbCppBlob>(self, fbCppTr);
}

} // namespace fr

extern "C" bool fbcpp_is_client_initialized()
{
    return fr::FbCppDatabase::isClientInitialized();
}
