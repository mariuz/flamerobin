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

#ifndef FR_FBCPP_DATABASE_H
#define FR_FBCPP_DATABASE_H

#include "engine/db/IDatabase.h"
#include "engine/db/fbcpp/FbCppExtensions.h"
#include <fb-cpp/fb-cpp.h>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace fr
{

class FbCppDatabase : public IDatabase
{
public:
    FbCppDatabase();
    virtual ~FbCppDatabase() = default;

    virtual void connect() override;
    virtual void disconnect() override;
    virtual bool isConnected() override;
    virtual void create(int pagesize, int dialect, const std::string& owner = "",
        const std::string& initialUser = "") override;
    virtual void drop() override;
    virtual int getDialect() override;
    int getOdsMajorVersion();
    virtual std::string getUserPassword() override;
    virtual std::string getUsername() override;
    virtual std::string getRole() override;

    virtual void getConnectedUsers(std::vector<std::string>& users) override;
    virtual std::string getEngineVersion() override;

    virtual void setConnectionString(const std::string& connStr) override;
    virtual void setCredentials(const std::string& user, const std::string& password) override;
    virtual void setRole(const std::string& role) override;
    virtual void setCharset(const std::string& charset) override;
    virtual void setClientLibrary(const std::string& clientLib) override;
    virtual void setCryptKeyData(const std::string& cryptKeyData) override;
    virtual void setConfig(const std::string& config) override;
    virtual void setHeaderPageBuffers(int buffers) override;
    virtual void cancelOperation(bool forceAbort = false) override;

    virtual ITransactionPtr createTransaction() override;
    virtual IStatementPtr createStatement(ITransactionPtr tr) override;

    virtual std::string getTimezoneName(int timezoneId) override;
    virtual void getInfo(DatabaseInfoData* data) override;
    virtual void getActiveTransactions(std::vector<TransactionInfo>& transactions) override;

    virtual void getStatistics(int* fetch, int* mark, int* read, int* write, int* mem) override;
    virtual void getCounts(int* ins, int* upd, int* del, int* ridx, int* rseq) override;
    virtual void getDetailedCounts(std::map<int, CountInfo>& counts) override;
    virtual void getCompiledStatementInfo(std::vector<CompiledStatementInfo>& statements) override;
    virtual void getMemoryUsageInfo(std::vector<MemoryUsageInfo>& memoryUsage) override;
    virtual void getMemoryPoolInfo(std::vector<MemoryPoolInfo>& memoryPools) override;
    virtual void getConnectionPoolInfo(std::vector<ConnectionPoolInfo>& connPools) override;

    virtual IBlobPtr createBlob(ITransactionPtr tr) override;

    virtual DatabaseBackend getBackendType() const override { return DatabaseBackend::FbCpp; }

    fbcpp::Attachment& getAttachment() 
    { 
        if (!attachmentM)
            throw std::runtime_error("Database not connected");
        return *attachmentM; 
    }

    std::shared_ptr<fbcpp::Attachment> getAttachmentPtr() const
    {
        std::lock_guard<std::mutex> lk(cancelHandleMutexM);
        return attachmentM;
    }

    std::recursive_mutex& getAttachmentMutex() const
    {
        return attachmentMutexM;
    }

    uint64_t getAttachmentGeneration() const
    {
        return attachmentGenerationM.load(std::memory_order_acquire);
    }

    // Returns the Firebird client library with the given path, loading it on
    // first use.  An empty path means the client library FlameRobin is linked
    // against.  Clients are cached per path: a database registered with its own
    // client library must not be silently served by the one some other database
    // happened to load first (GitHub issue #721).
    static fbcpp::Client& getClient(const std::string& clientLib);
    static fbcpp::Client& getClient();
    static bool isClientInitialized();
    static void prewarmSrpClientSingleton(fbcpp::Client& client);
    static void shutdownClients();

private:
    fbcpp::Client& getOwnClient();

    static std::mutex clientsMutexM;
    static std::map<std::string, fbcpp::Client> clientsM;

private:
    std::vector<uint8_t> buildDpb(bool creating, int pagesize = 0, const std::string& owner = "",
        const std::string& initialUser = "");
    std::vector<uint8_t> buildConnectDpb();
    void ensureAttachmentInfoCached();

    mutable std::recursive_mutex attachmentMutexM;
    mutable std::mutex cancelHandleMutexM;
    std::atomic<uint64_t> attachmentGenerationM{0};
    std::shared_ptr<fbcpp::AttachmentExt> attachmentM;
    uint64_t cachedInfoGenerationM = 0;
    int cachedDialectM = 3;
    int cachedOdsVersionM = 0;
    std::string cachedEngineVersionM;
    std::string connStrM;
    std::string userM;
    std::string passwordM;
    std::string roleM;
    std::string charsetM;
    std::string clientLibM;
    std::string cryptKeyDataM;
    std::string configM;
    std::optional<int> headerPageBuffersM;
};

} // namespace fr

#endif // FR_FBCPP_DATABASE_H
