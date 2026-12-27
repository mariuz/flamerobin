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

// Regression test for issue #862 ("Reconnect x Refresh"):
// Reconnecting a connected database after a lost connection must:
// 1. Re-establish only the underlying DAL attachment without running the slow
//    full metadata refresh (loadCollections()).
// 2. Never transition Database::isConnected() to false or destroy loaded
//    metadata items, so open ExecuteSqlFrame windows/tabs (with unsaved SQL)
//    and property windows are not closed.
// 3. Reset MetadataLoader and cached security status so subsequent queries use
//    the new attachment generation.
// 4. Preserve open windows and loaded metadata even if a reconnect attempt
//    fails while the network is still down, allowing a retry.

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/fileconf.h>
#include <wx/filename.h>

#include <cctype>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "config/Config.h"
#include "core/Observer.h"
#include "core/ProgressIndicator.h"
#include "core/StringUtils.h"
#include "engine/MetadataLoader.h"
#include "engine/db/DatabaseFactory.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "frutils.h"
#include "gui/AdvancedMessageDialog.h"
#include "metadata/database.h"
#include "metadata/server.h"
#include "metadata/table.h"

// Minimal non-GUI stubs for symbols declared in frutils.h / AdvancedMessageDialog.h
void adjustControlsMinWidth(std::list<wxWindow*>) {}
void readBlob(fr::IStatementPtr& st, int column, wxString& result, wxMBConv* conv)
{
    result = wxString(st->getString(column).c_str(), *conv);
}
wxString selectRelationColumns(Relation*, wxWindow*) { return wxEmptyString; }
bool selectRelationColumnsIntoVector(Relation*, wxWindow*, std::vector<wxString>&) { return false; }
bool connectDatabase(Database*, wxWindow*, ProgressDialog*) { return false; }
bool reconnectDatabase(Database*, wxWindow*, ProgressDialog*) { return false; }
fr::IServicePtr getDALService(Server*, ProgressIndicator*, bool) { return nullptr; }
wxString getClientLibrary() { return wxEmptyString; }

AdvancedMessageDialogButtons::AdvancedMessageDialogButtons() {}
void AdvancedMessageDialogButtons::addAffirmativeButton(int, const wxString&) {}
void AdvancedMessageDialogButtons::addAlternateButton(int, const wxString&) {}
void AdvancedMessageDialogButtons::addNegativeButton(int, const wxString&) {}
AdvancedMessageDialogButtonsOk::AdvancedMessageDialogButtonsOk(const wxString) {}
AdvancedMessageDialogButtonsOkCancel::AdvancedMessageDialogButtonsOkCancel(
    const wxString, const wxString) {}
AdvancedMessageDialogButtonsYesNoCancel::AdvancedMessageDialogButtonsYesNoCancel(
    const wxString, const wxString, const wxString) {}

int showInformationDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons) { return wxID_OK; }
int showInformationDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons, Config&, const wxString&, const wxString&) { return wxID_OK; }
int showQuestionDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons) { return wxID_YES; }
int showQuestionDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons, Config&, const wxString&, const wxString&) { return wxID_YES; }
int showWarningDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons) { return wxID_OK; }
int showWarningDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons, Config&, const wxString&, const wxString&) { return wxID_OK; }
int showErrorDialog(wxWindow*, const wxString&, const wxString&,
    AdvancedMessageDialogButtons) { return wxID_OK; }

namespace
{

bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

std::string toUpperAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

struct MockReconnectState
{
    int connectCalls = 0;
    int disconnectCalls = 0;
    uint64_t attachmentGeneration = 0;
    uint64_t lastTxStartGeneration = 0;
    bool throwOnDisconnect = false;
    bool throwOnConnect = false;
    std::string wireEncrypted = "TRUE";
    std::vector<std::string> preparedStatements;
};

class MockReconnectDatabase;

class MockReconnectTransaction : public fr::ITransaction
{
public:
    MockReconnectTransaction(std::shared_ptr<MockReconnectState> state)
        : stateM(std::move(state))
    {
    }

    std::shared_ptr<MockReconnectState> stateM;
    bool startedM = false;
    uint64_t generationAtStartM = 0;

    void start() override
    {
        startedM = true;
        generationAtStartM = stateM->attachmentGeneration;
        stateM->lastTxStartGeneration = generationAtStartM;
    }

    void commit() override { startedM = false; }
    void rollback() override { startedM = false; }
    void commitRetain() override {}
    void rollbackRetain() override {}

    bool isActive() override
    {
        return startedM && stateM
            && stateM->attachmentGeneration == generationAtStartM;
    }

    void setAccessMode(fr::TransactionAccessMode) override {}
    void setIsolationLevel(fr::TransactionIsolationLevel) override {}
    void setLockResolution(fr::TransactionLockResolution) override {}
};

class MockReconnectStatement : public fr::IStatement
{
public:
    MockReconnectStatement(fr::IDatabasePtr db, fr::ITransactionPtr tr,
        std::shared_ptr<MockReconnectState> state)
        : dbM(std::move(db)), trM(std::move(tr)), stateM(std::move(state))
    {
    }

    struct RowCell
    {
        bool isNull = true;
        std::string strVal;
        int32_t intVal = 0;
        bool boolVal = false;
    };

    fr::IDatabasePtr dbM;
    fr::ITransactionPtr trM;
    std::shared_ptr<MockReconnectState> stateM;
    int preparedGenM = -1;
    std::string sqlM;
    std::vector<std::vector<RowCell>> rowsM;
    int rowIdxM = -1;

    void prepare(const std::string& sql) override
    {
        sqlM = sql;
        rowsM.clear();
        rowIdxM = -1;
        preparedGenM = stateM ? stateM->attachmentGeneration : -1;
        if (stateM)
            stateM->preparedStatements.push_back(sql);
    }

    std::string getSql() const override { return sqlM; }

    bool rebindTransaction(fr::ITransactionPtr tr) override
    {
        if (!tr || !tr->isActive() || !stateM)
            return false;
        if (preparedGenM != stateM->attachmentGeneration)
            return false;
        close();
        trM = std::move(tr);
        return true;
    }

    void execute() override
    {
        rowIdxM = -1;
        rowsM.clear();
        const std::string up = toUpperAscii(sqlM);

        if (up.find("RDB$CHARACTER_SET_NAME") != std::string::npos)
        {
            std::vector<RowCell> r(5);
            r[0] = { false, "UTF8", 0, false };
            r[1] = { false, "SYSDBA", 0, false };
            r[2] = { false, "NONE", 0, false };
            rowsM.push_back(r);
        }
        else if (up.find("FROM RDB$RELATIONS") != std::string::npos)
        {
            std::vector<RowCell> r(4);
            r[0] = { false, "CUSTOMERS", 0, false };
            r[1] = { false, "", 0, false };
            r[2] = { true, "", 0, false };
            r[3] = { false, "", 0, false };
            rowsM.push_back(r);
        }
        else if (up.find("'NETWORK_PROTOCOL'") != std::string::npos)
        {
            std::vector<RowCell> r(4);
            r[0] = { false, "TCPv4", 0, false };
            r[1] = { false, "127.0.0.1", 0, false };
            r[2] = { false, "5.0.1", 0, false };
            r[3] = { false, stateM ? stateM->wireEncrypted : "TRUE", 0, false };
            rowsM.push_back(r);
        }
    }

    bool fetch() override
    {
        if (rowIdxM + 1 < static_cast<int>(rowsM.size()))
        {
            ++rowIdxM;
            return true;
        }
        return false;
    }

    void close() override { rowIdxM = -1; }

    void setNull(int) override {}
    void setString(int, const std::string&) override {}
    void setInt32(int, int32_t) override {}
    void setInt64(int, int64_t) override {}
    void setDouble(int, double) override {}
    void setBool(int, bool) override {}
    void setDate(int, int, int, int) override {}
    void setTime(int, int, int, int, int) override {}
    void setTimestamp(int, int, int, int, int, int, int, int) override {}
    void setBytes(int, const void*, int) override {}
    void setBlob(int, fr::IBlobPtr) override {}

    bool isNull(int index) override
    {
        if (rowIdxM < 0 || rowIdxM >= static_cast<int>(rowsM.size()))
            return true;
        const auto& r = rowsM[static_cast<size_t>(rowIdxM)];
        if (index < 0 || index >= static_cast<int>(r.size()))
            return true;
        return r[static_cast<size_t>(index)].isNull;
    }

    std::string getString(int index) override
    {
        return isNull(index)
            ? "" : rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].strVal;
    }

    int32_t getInt32(int index) override
    {
        return isNull(index)
            ? 0 : rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].intVal;
    }

    int64_t getInt64(int index) override { return getInt32(index); }
    double getDouble(int) override { return 0.0; }
    bool getBool(int index) override
    {
        return isNull(index)
            ? false : rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].boolVal;
    }
    void getBytes(int, void*, int) override {}
    fr::IBlobPtr getBlob(int) override { return nullptr; }
    std::string getDate(int) override { return ""; }
    std::string getTime(int) override { return ""; }
    std::string getTimestamp(int) override { return ""; }
    std::string getTimeTz(int) override { return ""; }
    std::string getTimestampTz(int) override { return ""; }
    void getDate(int, int&, int&, int&) override {}
    void getTime(int, int&, int&, int&, int&) override {}
    void getTimestamp(int, int&, int&, int&, int&, int&, int&, int&) override {}
    void getTimeTz(int, int&, int&, int&, int&, int&, std::string&) override {}
    void getTimestampTz(int, int&, int&, int&, int&, int&, int&, int&, int&, std::string&) override {}

    int getColumnCount() override { return 0; }
    std::string getColumnName(int) override { return ""; }
    fr::ColumnType getColumnType(int) override { return fr::ColumnType::Unknown; }
    int getColumnSubtype(int) override { return 0; }
    int getColumnScale(int) override { return 0; }
    int getColumnSize(int) override { return 0; }
    std::string getColumnAlias(int) override { return ""; }
    std::string getColumnTable(int) override { return ""; }
    std::string getPlan() override { return ""; }
    fr::StatementType getType() override { return fr::StatementType::Select; }
    int getParameterCount() override { return 0; }
    std::string getParameterName(int) override { return ""; }
    std::vector<int> findParameterIndicesByName(const std::string&) override { return {}; }
    fr::ColumnType getParameterType(int) override { return fr::ColumnType::Char; }
    int getParameterSubtype(int) override { return 0; }
    int getParameterScale(int) override { return 0; }
    int getParameterSize(int) override { return 0; }
    int getAffectedRows() override { return 0; }
    fr::IDatabasePtr getDatabase() override { return dbM; }
    fr::ITransactionPtr getTransaction() override { return trM; }
};

class MockReconnectDatabase : public fr::IDatabase
{
public:
    explicit MockReconnectDatabase(std::shared_ptr<MockReconnectState> state)
        : stateM(std::move(state))
    {
    }

    std::shared_ptr<MockReconnectState> stateM;
    bool connectedM = false;

    void setConnectionString(const std::string&) override {}
    void setCredentials(const std::string&, const std::string&) override {}
    void setRole(const std::string&) override {}
    void setCharset(const std::string&) override {}
    void setClientLibrary(const std::string&) override {}
    void setCryptKeyData(const std::string&) override {}
    void setConfig(const std::string&) override {}
    void setHeaderPageBuffers(int) override {}
    void cancelOperation(bool) override {}

    void connect() override
    {
        ++stateM->connectCalls;
        if (stateM->throwOnConnect)
            throw std::runtime_error("Unable to complete network request");
        ++stateM->attachmentGeneration;
        connectedM = true;
    }

    void disconnect() override
    {
        ++stateM->disconnectCalls;
        ++stateM->attachmentGeneration;
        connectedM = false;
        if (stateM->throwOnDisconnect)
            throw std::runtime_error("Error writing data to the connection");
    }

    bool isConnected() override { return connectedM; }
    void create(int, int, const std::string&, const std::string&) override { connectedM = true; }
    void drop() override { connectedM = false; }

    fr::ITransactionPtr createTransaction() override
    {
        return std::make_shared<MockReconnectTransaction>(stateM);
    }

    fr::IStatementPtr createStatement(fr::ITransactionPtr tr) override
    {
        return std::make_shared<MockReconnectStatement>(shared_from_this(), tr, stateM);
    }

    fr::IBlobPtr createBlob(fr::ITransactionPtr) override { return nullptr; }
    int getDialect() override { return 3; }
    std::string getUserPassword() override { return ""; }
    std::string getUsername() override { return "SYSDBA"; }
    std::string getRole() override { return ""; }
    void getConnectedUsers(std::vector<std::string>&) override {}
    std::string getEngineVersion() override { return "5.0.1"; }
    std::string getTimezoneName(int) override { return "UTC"; }

    void getInfo(fr::DatabaseInfoData* data) override
    {
        if (data)
        {
            *data = {};
            data->ods = 13;
            data->odsMinor = 1;
            data->pageSize = 8192;
            data->pages = 100;
        }
    }

    void getStatistics(int* f, int* m, int* r, int* w, int* mem) override
    {
        if (f) *f = 0;
        if (m) *m = 0;
        if (r) *r = 0;
        if (w) *w = 0;
        if (mem) *mem = 0;
    }

    void getCounts(int* ins, int* upd, int* del, int* rIdx, int* rSeq) override
    {
        if (ins) *ins = 0;
        if (upd) *upd = 0;
        if (del) *del = 0;
        if (rIdx) *rIdx = 0;
        if (rSeq) *rSeq = 0;
    }

    void getDetailedCounts(std::map<int, fr::CountInfo>&) override {}
    void getCompiledStatementInfo(std::vector<fr::CompiledStatementInfo>&) override {}
    void getMemoryUsageInfo(std::vector<fr::MemoryUsageInfo>&) override {}
    void getMemoryPoolInfo(std::vector<fr::MemoryPoolInfo>&) override {}
    void getConnectionPoolInfo(std::vector<fr::ConnectionPoolInfo>&) override {}
    fr::DatabaseBackend getBackendType() const override { return fr::DatabaseBackend::FbCpp; }
};

// Emulates ExecuteSqlFrame / MetadataItemPropertiesPanel observing Database
// or a loaded Table: ExecuteSqlFrame closes whenever !db->isConnected() in
// update(), and MetadataItemPropertiesPanel closes on subjectRemoved().
class WindowObserver : public Observer
{
public:
    explicit WindowObserver(Database* db) : dbM(db) {}

    Database* dbM;
    int updateCalls = 0;
    int removedCalls = 0;
    bool wouldHaveClosedOnDisconnect = false;

    void update(Subject*) override
    {
        ++updateCalls;
        if (dbM && !dbM->isConnected())
            wouldHaveClosedOnDisconnect = true;
    }

    void subjectRemoved(Subject*) override
    {
        ++removedCalls;
    }
};

class CancelledIndicator : public ProgressIndicator
{
public:
    bool isCanceled() override { return true; }
    void initProgress(wxString, size_t, size_t, size_t) override {}
    void initProgressIndeterminate(wxString, size_t) override {}
    void setProgressMessage(wxString, size_t) override {}
    void setProgressPosition(size_t, size_t) override {}
    void stepProgress(int, size_t) override {}
    void doShow() override {}
    void doHide() override {}
    void setProgressLevelCount(size_t) override {}
};

std::shared_ptr<MockReconnectState> g_mockState;

DatabasePtr createDatabaseWithState(const std::shared_ptr<MockReconnectState>& state)
{
    g_mockState = state;
    ServerPtr server = std::make_shared<Server>();
    server->setName_("localhost");
    server->setHostname("localhost");

    DatabasePtr db = std::make_shared<Database>();
    db->setServer(server);
    db->setPath("/tmp/reconnect_test.fdb");
    db->setUsername("SYSDBA");
    db->setConnectionCharset("UTF8");
    return db;
}

bool runTests()
{
    bool ok = true;

    // 1. In-place reconnect preserves open windows, loaded metadata, and runs 0 catalog queries
    {
        auto state = std::make_shared<MockReconnectState>();
        DatabasePtr db = createDatabaseWithState(state);
        db->connect("");

        ok = check(db->isConnected() && state->connectCalls == 1,
            "initial connect succeeds and loads collections once") && ok;
        ok = check(!state->preparedStatements.empty(),
            "initial connect ran metadata collection queries") && ok;

        MetadataItem* customersBefore = db->findByNameAndType(ntTable, "CUSTOMERS");
        ok = check(customersBefore != nullptr,
            "CUSTOMERS table is loaded in metadata cache") && ok;

        // Prime MetadataLoader, an active SQL editor transaction, and security cache
        MetadataLoader* oldLoader = db->getMetadataLoader();
        {
            MetadataLoaderTransaction tr(oldLoader);
            oldLoader->getStatement("select 1 from rdb$database");
        }
        fr::ITransactionPtr editorTx = db->getDALDatabase()->createTransaction();
        editorTx->start();
        ok = check(editorTx->isActive(),
            "SQL editor transaction is active before connection loss") && ok;

        DatabaseSecurityStatus secBefore = db->getCachedSecurityProtocolStatus(false);
        ok = check(secBefore.wireEncryption == "Enabled",
            "initial wire encryption status is cached") && ok;

        WindowObserver sqlEditorObserver(db.get());
        db->attachObserver(&sqlEditorObserver, false);

        WindowObserver tablePropsObserver(db.get());
        customersBefore->attachObserver(&tablePropsObserver, false);

        // Simulate dead socket throwing on disconnect and new connection having different wire status
        state->throwOnDisconnect = true;
        state->wireEncrypted = "FALSE";
        state->preparedStatements.clear();
        const uint64_t genBeforeReconnect = state->attachmentGeneration;

        db->reconnect();

        ok = check(state->disconnectCalls == 1 && state->connectCalls == 2,
            "reconnect tore down dead DAL handle and established new DAL attachment") && ok;
        ok = check(db->isConnected(),
            "database remains connected after reconnect") && ok;
        ok = check(!sqlEditorObserver.wouldHaveClosedOnDisconnect
            && sqlEditorObserver.removedCalls == 0,
            "open ExecuteSqlFrame observer never saw !isConnected() (unsaved SQL preserved)") && ok;
        ok = check(sqlEditorObserver.updateCalls == 1,
            "open ExecuteSqlFrame observer was notified once after reconnect") && ok;
        ok = check(tablePropsObserver.removedCalls == 0
            && db->findByNameAndType(ntTable, "CUSTOMERS") == customersBefore,
            "existing Table metadata objects and property observers stay alive") && ok;
        ok = check(state->preparedStatements.empty(),
            "reconnect executed zero metadata refresh queries") && ok;
        ok = check(!editorTx->isActive(),
            "transaction from previous attachment generation becomes inactive") && ok;

        // New MetadataLoader uses the new attachment generation
        {
            MetadataLoader* newLoader = db->getMetadataLoader();
            MetadataLoaderTransaction tr(newLoader);
            newLoader->getStatement("select 1 from rdb$database");
        }
        ok = check(state->lastTxStartGeneration > genBeforeReconnect
            && state->lastTxStartGeneration == state->attachmentGeneration,
            "recreated MetadataLoader runs transactions on the new attachment") && ok;

        // Cached security status was invalidated and refreshes on demand
        DatabaseSecurityStatus secAfter = db->getCachedSecurityProtocolStatus(false);
        ok = check(secAfter.wireEncryption == "Disabled",
            "cached security status refreshes on the reconnected attachment") && ok;

        customersBefore->detachObserver(&tablePropsObserver);
        db->detachObserver(&sqlEditorObserver);
    }

    // 2. Failed reconnect (network still down) does NOT close open SQL editors or wipe metadata
    {
        auto state = std::make_shared<MockReconnectState>();
        DatabasePtr db = createDatabaseWithState(state);
        db->connect("");

        MetadataItem* customers = db->findByNameAndType(ntTable, "CUSTOMERS");
        WindowObserver sqlEditorObserver(db.get());
        db->attachObserver(&sqlEditorObserver, false);
        WindowObserver tableObserver(db.get());
        customers->attachObserver(&tableObserver, false);

        state->throwOnDisconnect = true;
        state->throwOnConnect = true;

        bool threw = false;
        try
        {
            db->reconnect();
        }
        catch (const std::exception&)
        {
            threw = true;
        }

        ok = check(threw,
            "failed reconnect throws connection error so the user is informed") && ok;
        ok = check(db->isConnected()
            && !sqlEditorObserver.wouldHaveClosedOnDisconnect
            && tableObserver.removedCalls == 0
            && db->findByNameAndType(ntTable, "CUSTOMERS") == customers,
            "failed reconnect keeps open SQL editors and cached metadata alive for retry") && ok;

        // Network recovers: retry succeeds cleanly
        state->throwOnConnect = false;
        state->preparedStatements.clear();
        db->reconnect();
        ok = check(db->getDALDatabase()->isConnected()
            && state->preparedStatements.empty()
            && !sqlEditorObserver.wouldHaveClosedOnDisconnect,
            "subsequent reconnect retry succeeds without refreshing metadata or closing frames") && ok;

        customers->detachObserver(&tableObserver);
        db->detachObserver(&sqlEditorObserver);
    }

    // 3. Cancelled reconnect leaves session intact; disconnected database reconnect falls back to connect
    {
        auto state = std::make_shared<MockReconnectState>();
        DatabasePtr db = createDatabaseWithState(state);

        // Not connected yet: reconnect("", nullptr) performs initial connect
        db->reconnect("", nullptr);
        ok = check(db->isConnected() && db->findByNameAndType(ntTable, "CUSTOMERS") != nullptr,
            "reconnect on a disconnected database performs initial connect") && ok;

        WindowObserver sqlEditorObserver(db.get());
        db->attachObserver(&sqlEditorObserver, false);
        CancelledIndicator cancelled;
        db->reconnect("", &cancelled);
        ok = check(db->isConnected() && !sqlEditorObserver.wouldHaveClosedOnDisconnect,
            "cancelling reconnect progress keeps open SQL editors alive") && ok;
        db->detachObserver(&sqlEditorObserver);
    }

    // 5. Tier 2 #7: MetadataLoader reuses prepared statements across transactions
    //    with O(1) LRU eviction and invalidates cleanly on attachment change
    {
        auto state = std::make_shared<MockReconnectState>();
        DatabasePtr db = createDatabaseWithState(state);
        db->connect("");
        MetadataLoader* loader = db->getMetadataLoader();
        loader->releaseStatements();
        loader->setMaximumConcurrentStatements(2);
        state->preparedStatements.clear();

        fr::IStatement* firstStmtPtr = nullptr;
        {
            MetadataLoaderTransaction tr1(loader);
            fr::IStatementPtr& s1 = loader->getStatement("select 'A' from rdb$database");
            firstStmtPtr = s1.get();
            s1->execute();
        }
        ok = check(state->preparedStatements.size() == 1,
            "first transaction prepares statement A once") && ok;

        // Second separate transaction should reuse the cached statement without re-preparing
        {
            MetadataLoaderTransaction tr2(loader);
            fr::IStatementPtr& s2 = loader->getStatement("select 'A' from rdb$database");
            ok = check(s2.get() == firstStmtPtr && state->preparedStatements.size() == 1,
                "second transaction reuses cached statement A without re-preparing") && ok;

            // Load B, touch A (so B is LRU), then load C -> B evicted, A retained
            loader->getStatement("select 'B' from rdb$database");
            loader->getStatement("select 'A' from rdb$database");
            loader->getStatement("select 'C' from rdb$database");
            const size_t preparesAfterC = state->preparedStatements.size();
            loader->getStatement("select 'A' from rdb$database");
            ok = check(state->preparedStatements.size() == preparesAfterC,
                "LRU keeps recently used statement A cached after evicting B") && ok;

            loader->getStatement("select 'B' from rdb$database");
            ok = check(state->preparedStatements.size() == preparesAfterC + 1,
                "evicted statement B re-prepares cleanly when requested again") && ok;
        }

        // Simulate new attachment generation (reconnect): cached statement must not be reused
        state->attachmentGeneration++;
        const size_t preparesBeforeGenChange = state->preparedStatements.size();
        {
            MetadataLoaderTransaction tr3(loader);
            loader->getStatement("select 'B' from rdb$database");
        }
        ok = check(state->preparedStatements.size() == preparesBeforeGenChange + 1,
            "statement from stale attachment generation is discarded and re-prepared") && ok;
    }

    return ok;
}

} // namespace

namespace fr
{
IDatabasePtr DatabaseFactory::createDatabase(DatabaseBackend)
{
    return std::make_shared<MockReconnectDatabase>(g_mockState);
}

IServicePtr DatabaseFactory::createService(DatabaseBackend)
{
    return nullptr;
}

void DatabaseFactory::shutdown()
{
}
} // namespace fr

int main(int argc, char** argv)
{
    wxInitializer initializer(argc, argv);
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    wxString tmpHome = wxFileName::GetTempDir() + wxString::Format("/fr_issue862_home_%lu",
        static_cast<unsigned long>(wxGetProcessId()));
    wxFileName::Mkdir(tmpHome, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    config().setUserHomePath(tmpHome);
    wxFileName tmpCfg(tmpHome, "fr_settings.conf");
    config().setConfigFileName(tmpCfg);

    const bool ok = runTests();

    if (wxFileExists(tmpCfg.GetFullPath()))
        wxRemoveFile(tmpCfg.GetFullPath());
    wxFileName::Rmdir(tmpHome, wxPATH_RMDIR_RECURSIVE);

    return ok ? 0 : 1;
}
