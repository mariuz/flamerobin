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

// Regression tests for PR #812: Database::getSecurityProtocolStatus() across
// Firebird 2.0, 2.5, 3.0.3, 3.0.12, and 4.0+/5.0+ (remote and embedded).

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/fileconf.h>
#include <wx/filename.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "config/Config.h"
#include "core/StringUtils.h"
#include "engine/db/DatabaseFactory.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "frutils.h"
#include "gui/AdvancedMessageDialog.h"
#include "metadata/database.h"
#include "metadata/server.h"

// Minimal non-GUI stubs for symbols declared in frutils.h / AdvancedMessageDialog.h
void adjustControlsMinWidth(std::list<wxWindow*>) {}
void readBlob(fr::IStatementPtr& st, int column, wxString& result, wxMBConv* conv)
{
    result = wxString(st->getString(column).c_str(), *conv);
}
wxString selectRelationColumns(Relation*, wxWindow*) { return wxEmptyString; }
bool selectRelationColumnsIntoVector(Relation*, wxWindow*, std::vector<wxString>&) { return false; }
bool connectDatabase(Database*, wxWindow*, ProgressDialog*) { return false; }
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
    if (condition)
    {
        std::cout << "[PASS] " << testName << "\n";
        return true;
    }
    std::cerr << "[FAIL] " << testName << "\n";
    return false;
}

std::string toUpperAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

struct MockSecurityState
{
    int odsMajor = 12;
    int odsMinor = 0;
    std::string engineVersion = "3.0.12";
    bool engineVersionSupportsWireEncryptedContext = true;

    bool embedded = false;
    std::string remoteProtocol = "TCPv4";
    std::string remoteAddress = "127.0.0.1/54321";

    bool authMethodIsNull = false;
    std::string authMethod = "Srp";

    bool contextWireEncryptedIsNull = false;
    std::string contextWireEncrypted = "TRUE";

    // Tracking during getSecurityProtocolStatus()
    bool strictSecurityPhase = false;
    bool prepareOrExecuteThrew = false;
    std::string throwReason;
    std::vector<std::string> preparedStatements;
    int securityTransactionsCreated = 0;
    int securityTransactionsCommitted = 0;
    fr::TransactionAccessMode lastSecurityTxMode = fr::TransactionAccessMode::Write;
};

class MockSecurityTransaction : public fr::ITransaction
{
public:
    explicit MockSecurityTransaction(std::shared_ptr<MockSecurityState> state)
        : stateM(std::move(state))
    {
        if (stateM && stateM->strictSecurityPhase)
            ++stateM->securityTransactionsCreated;
    }

    std::shared_ptr<MockSecurityState> stateM;
    bool activeM = false;
    fr::TransactionAccessMode modeM = fr::TransactionAccessMode::Write;

    void start() override
    {
        activeM = true;
        if (stateM && stateM->strictSecurityPhase)
            stateM->lastSecurityTxMode = modeM;
    }

    void commit() override
    {
        activeM = false;
        if (stateM && stateM->strictSecurityPhase)
            ++stateM->securityTransactionsCommitted;
    }

    void rollback() override { activeM = false; }
    void commitRetain() override {}
    void rollbackRetain() override {}
    bool isActive() override { return activeM; }
    void setAccessMode(fr::TransactionAccessMode mode) override { modeM = mode; }
    void setIsolationLevel(fr::TransactionIsolationLevel) override {}
    void setLockResolution(fr::TransactionLockResolution) override {}
};

class MockSecurityDatabase;

class MockSecurityStatement : public fr::IStatement,
    public std::enable_shared_from_this<MockSecurityStatement>
{
public:
    MockSecurityStatement(std::shared_ptr<MockSecurityDatabase> db,
        fr::ITransactionPtr tr, std::shared_ptr<MockSecurityState> state)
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

    std::shared_ptr<MockSecurityDatabase> dbM;
    fr::ITransactionPtr trM;
    std::shared_ptr<MockSecurityState> stateM;
    std::string sqlM;
    std::vector<std::vector<RowCell>> rowsM;
    int rowIdxM = -1;

    void failSchemaCheck(const std::string& reason)
    {
        stateM->prepareOrExecuteThrew = true;
        stateM->throwReason = reason;
        throw std::runtime_error(reason);
    }

    void prepare(const std::string& sql) override
    {
        sqlM = sql;
        rowsM.clear();
        rowIdxM = -1;

        if (!stateM || !stateM->strictSecurityPhase)
            return;

        stateM->preparedStatements.push_back(sql);
        const std::string up = toUpperAscii(sql);

        const bool isFB21 = (stateM->odsMajor > 11)
            || (stateM->odsMajor == 11 && stateM->odsMinor >= 1);
        const bool isFB30 = (stateM->odsMajor >= 12);
        const bool isFB40 = (stateM->odsMajor >= 13);

        if (!isFB21 && up.find("MON$ATTACHMENTS") != std::string::npos)
            failSchemaCheck("Table unknown MON$ATTACHMENTS before ODS 11.1");
        if (!isFB30 && up.find("MON$AUTH_METHOD") != std::string::npos)
            failSchemaCheck("Column unknown MON$AUTH_METHOD before ODS 12.0");
        if (!isFB40 && up.find("MON$WIRE_ENCRYPTED") != std::string::npos)
            failSchemaCheck("Column unknown MON$WIRE_ENCRYPTED before ODS 13.0");
        if (!isFB40 && up.find("MON$WIRE_CRYPT_PLUGIN") != std::string::npos)
            failSchemaCheck("Column unknown MON$WIRE_CRYPT_PLUGIN before ODS 13.0");
        if (!stateM->engineVersionSupportsWireEncryptedContext
            && up.find("'WIRE_ENCRYPTED'") != std::string::npos)
        {
            failSchemaCheck("Context variable WIRE_ENCRYPTED is not found in namespace SYSTEM");
        }
    }

    std::string getSql() const override { return sqlM; }

    void execute() override
    {
        rowIdxM = -1;
        rowsM.clear();
        const std::string up = toUpperAscii(sqlM);

        // Database::loadDatabaseInfoFromRDBDatabase() during Database::connect()
        if (up.find("RDB$CHARACTER_SET_NAME") != std::string::npos)
        {
            std::vector<RowCell> r(5);
            r[0].isNull = false;
            r[0].strVal = "UTF8";
            r[1].isNull = false;
            r[1].strVal = "SYSDBA";
            r[2].isNull = false;
            r[2].strVal = "NONE";
            rowsM.push_back(r);
            return;
        }

        if (!stateM || !stateM->strictSecurityPhase)
            return;

        // connection details from RDB$GET_CONTEXT('SYSTEM', ...)
        if (up.find("'NETWORK_PROTOCOL'") != std::string::npos)
        {
            std::vector<RowCell> r(4);
            if (!stateM->embedded)
            {
                r[0].isNull = false;
                r[0].strVal = stateM->remoteProtocol;
                r[1].isNull = false;
                r[1].strVal = stateM->remoteAddress;
            }
            r[2].isNull = stateM->engineVersion.empty();
            r[2].strVal = stateM->engineVersion;
            if (up.find("'WIRE_ENCRYPTED'") != std::string::npos)
            {
                r[3].isNull = stateM->embedded || stateM->contextWireEncryptedIsNull;
                r[3].strVal = stateM->contextWireEncrypted;
            }
            rowsM.push_back(r);
            return;
        }

        if (up.find("FROM MON$ATTACHMENTS") != std::string::npos)
        {
            std::vector<RowCell> r(1);
            if (stateM->odsMajor >= 12)
            {
                r[0].isNull = stateM->authMethodIsNull;
                r[0].strVal = stateM->authMethod;
            }
            rowsM.push_back(r);
            return;
        }

        if (up.find("'WIRE_ENCRYPTED'") != std::string::npos)
        {
            std::vector<RowCell> r(1);
            r[0].isNull = stateM->contextWireEncryptedIsNull;
            r[0].strVal = stateM->contextWireEncrypted;
            rowsM.push_back(r);
            return;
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

    fr::IDatabasePtr getDatabase() override;
    fr::ITransactionPtr getTransaction() override { return trM; }
};

class MockSecurityDatabase : public fr::IDatabase
{
public:
    explicit MockSecurityDatabase(std::shared_ptr<MockSecurityState> state)
        : stateM(std::move(state))
    {
    }

    std::shared_ptr<MockSecurityState> stateM;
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
    void connect() override { connectedM = true; }
    void disconnect() override { connectedM = false; }
    bool isConnected() override { return connectedM; }
    void create(int, int, const std::string&, const std::string&) override { connectedM = true; }
    void drop() override { connectedM = false; }

    fr::ITransactionPtr createTransaction() override
    {
        return std::make_shared<MockSecurityTransaction>(stateM);
    }

    fr::IStatementPtr createStatement(fr::ITransactionPtr tr) override
    {
        return std::make_shared<MockSecurityStatement>(
            std::static_pointer_cast<MockSecurityDatabase>(shared_from_this()), tr, stateM);
    }

    fr::IBlobPtr createBlob(fr::ITransactionPtr) override { return nullptr; }

    int getDialect() override { return 3; }
    std::string getUserPassword() override { return ""; }
    std::string getUsername() override { return "SYSDBA"; }
    std::string getRole() override { return ""; }
    void getConnectedUsers(std::vector<std::string>&) override {}
    std::string getEngineVersion() override { return stateM ? stateM->engineVersion : ""; }
    std::string getTimezoneName(int) override { return "UTC"; }

    void getInfo(fr::DatabaseInfoData* data) override
    {
        if (data && stateM)
        {
            *data = {};
            data->ods = stateM->odsMajor;
            data->odsMinor = stateM->odsMinor;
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

fr::IDatabasePtr MockSecurityStatement::getDatabase()
{
    return dbM;
}

bool g_useRealFbCppDatabase = false;
std::shared_ptr<MockSecurityState> g_activeMockState;

DatabasePtr createConnectedMockDatabase(const std::shared_ptr<MockSecurityState>& state)
{
    g_useRealFbCppDatabase = false;
    g_activeMockState = state;

    ServerPtr server = std::make_shared<Server>();
    server->setName_("localhost");

    DatabasePtr db = std::make_shared<Database>();
    db->setServer(server);
    db->setPath("mock.fdb");
    db->setUsername("SYSDBA");
    db->setConnectionCharset("UTF8");
    db->connect("");

    state->strictSecurityPhase = true;
    return db;
}

bool runOfflineTests()
{
    bool ok = true;
    std::cout << "Running offline Database::getSecurityProtocolStatus() tests (PR #812)...\n";

    // 1. Disconnected database returns fallback status without touching DAL
    {
        DatabasePtr db = std::make_shared<Database>();
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();
        ok = check(sec.wireEncryption == "Disabled / Standard"
            && sec.authPlugin == "SRP / Legacy",
            "Disconnected database returns fallback security status") && ok;
    }

    // 2. Firebird 2.0 (ODS 11.0, < FB 2.1): must NOT query MON$ATTACHMENTS
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 11;
        state->odsMinor = 0;
        state->engineVersion = "2.0.7";
        state->engineVersionSupportsWireEncryptedContext = false;

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 2.0 (ODS 11.0): does not throw preparing MON$ATTACHMENTS") && ok;
        ok = check(state->preparedStatements.empty(),
            "FB 2.0 (ODS 11.0): skips MON$ATTACHMENTS query") && ok;
        ok = check(sec.wireEncryption == "N/A" && sec.authPlugin == "Legacy",
            "FB 2.0 (ODS 11.0): reports wireEncryption='N/A' and authPlugin='Legacy'") && ok;
    }

    // 3. Firebird 2.5 (ODS 11.2): queries protocol/address only, read-only transaction
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 11;
        state->odsMinor = 2;
        state->engineVersion = "2.5.9";
        state->engineVersionSupportsWireEncryptedContext = false;
        state->remoteProtocol = "TCPv4";
        state->remoteAddress = "10.0.0.5";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 2.5 (ODS 11.2): prepares MON$ATTACHMENTS without FB 3/4 columns") && ok;
        ok = check(state->lastSecurityTxMode == fr::TransactionAccessMode::Read
            && state->securityTransactionsCommitted == 1,
            "FB 2.5 (ODS 11.2): uses committed read-only transaction") && ok;
        ok = check(sec.remoteProtocol == "TCPv4" && sec.remoteAddress == "10.0.0.5"
            && sec.wireEncryption == "N/A" && sec.authPlugin == "Legacy",
            "FB 2.5 (ODS 11.2): reports protocol/address and Legacy/N/A security") && ok;
    }

    // 4. Firebird 3.0.3 (ODS 12.0, pre-3.0.4): no MON$WIRE_ENCRYPTED and no WIRE_ENCRYPTED context call
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 12;
        state->odsMinor = 0;
        state->engineVersion = "3.0.3";
        state->engineVersionSupportsWireEncryptedContext = false;
        state->authMethod = "Srp";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 3.0.3 (ODS 12.0): does not query MON$WIRE_ENCRYPTED or WIRE_ENCRYPTED context") && ok;
        ok = check(state->preparedStatements.size() == 2,
            "FB 3.0.3 (ODS 12.0): executes only the context and auth method queries") && ok;
        ok = check(sec.wireEncryption == "N/A" && sec.authPlugin == "Srp",
            "FB 3.0.3 (ODS 12.0): reports wireEncryption='N/A' and authPlugin='Srp'") && ok;
    }

    // 5. Firebird 3.0.12 (ODS 12.0, PR #812 exact server) - Encrypted TCPv4 connection
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 12;
        state->odsMinor = 0;
        state->engineVersion = "3.0.12";
        state->engineVersionSupportsWireEncryptedContext = true;
        state->remoteProtocol = "TCPv4";
        state->remoteAddress = "192.168.1.20/51234";
        state->authMethod = "Srp";
        state->contextWireEncrypted = "TRUE";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 3.0.12 encrypted: zero exceptions in prepare/execute") && ok;
        ok = check(state->lastSecurityTxMode == fr::TransactionAccessMode::Read
            && state->securityTransactionsCommitted == 1,
            "FB 3.0.12 encrypted: uses committed read-only transaction") && ok;
        ok = check(sec.wireEncryption == "Enabled"
            && sec.authPlugin == "Srp"
            && sec.remoteProtocol == "TCPv4"
            && sec.remoteAddress == "192.168.1.20/51234",
            "FB 3.0.12 encrypted: reports wireEncryption='Enabled' via RDB$GET_CONTEXT") && ok;
    }

    // 6. Firebird 3.0.12 (ODS 12.0) - Unencrypted TCPv4 connection
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 12;
        state->odsMinor = 0;
        state->engineVersion = "3.0.12";
        state->engineVersionSupportsWireEncryptedContext = true;
        state->authMethod = "Legacy_Auth";
        state->contextWireEncrypted = "FALSE";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 3.0.12 unencrypted: zero exceptions in prepare/execute") && ok;
        ok = check(sec.wireEncryption == "Disabled" && sec.authPlugin == "Legacy_Auth",
            "FB 3.0.12 unencrypted: reports wireEncryption='Disabled'") && ok;
    }

    // 7. Firebird 3.0.12 (ODS 12.0) - Embedded connection
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 12;
        state->odsMinor = 0;
        state->engineVersion = "3.0.12";
        state->embedded = true;
        state->authMethod = "User name in DPB";
        state->contextWireEncryptedIsNull = true;

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew,
            "FB 3.0.12 embedded: zero exceptions in prepare/execute") && ok;
        ok = check(state->preparedStatements.size() == 2,
            "FB 3.0.12 embedded: skips WIRE_ENCRYPTED query when protocol is NULL") && ok;
        ok = check(sec.remoteProtocol == "Embedded"
            && sec.remoteAddress == "Local"
            && sec.wireEncryption == "N/A"
            && sec.authPlugin == "User name in DPB",
            "FB 3.0.12 embedded: reports Embedded/Local and wireEncryption='N/A'") && ok;
    }

    // 8. Firebird 4.0 / 5.0 (ODS 13.1) - Encrypted, Unencrypted, and Embedded
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 13;
        state->odsMinor = 1;
        state->engineVersion = "5.0.4";
        state->contextWireEncrypted = "TRUE";
        state->authMethod = "Srp256";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();

        ok = check(!state->prepareOrExecuteThrew && state->preparedStatements.size() == 2,
            "FB 5.0 encrypted: one context query and one auth method query, zero exceptions") && ok;
        ok = check(sec.wireEncryption == "Enabled" && sec.authPlugin == "Srp256",
            "FB 5.0 encrypted: reports wireEncryption='Enabled' and authPlugin='Srp256'") && ok;

        // Unencrypted on FB 5.0
        state->preparedStatements.clear();
        state->contextWireEncrypted = "FALSE";
        sec = db->getSecurityProtocolStatus();
        ok = check(sec.wireEncryption == "Disabled",
            "FB 5.0 unencrypted: reports wireEncryption='Disabled'") && ok;

        // Embedded on FB 5.0
        state->preparedStatements.clear();
        state->embedded = true;
        sec = db->getSecurityProtocolStatus();
        ok = check(sec.remoteProtocol == "Embedded"
            && sec.remoteAddress == "Local"
            && sec.wireEncryption == "N/A",
            "FB 5.0 embedded: reports Embedded/Local and wireEncryption='N/A'") && ok;
    }

    // 9. Cached status: one MON$ATTACHMENTS query per connection (issue #822)
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 13;
        state->odsMinor = 1;
        state->engineVersion = "5.0.4";
        state->authMethod = "Srp256";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus first = db->getCachedSecurityProtocolStatus();
        DatabaseSecurityStatus second = db->getCachedSecurityProtocolStatus();
        ok = check(state->preparedStatements.size() == 2
            && first.authPlugin == "Srp256" && second.authPlugin == "Srp256",
            "Cached status: queries the server only once per connection") && ok;

        // a new connection must query again
        state->strictSecurityPhase = false;
        db->disconnect();
        db->connect("");
        state->strictSecurityPhase = true;
        state->preparedStatements.clear();
        state->authMethod = "Legacy_Auth";
        DatabaseSecurityStatus afterReconnect =
            db->getCachedSecurityProtocolStatus();
        ok = check(state->preparedStatements.size() == 2
            && afterReconnect.authPlugin == "Legacy_Auth",
            "Cached status: is refreshed after reconnecting") && ok;
    }

    // 10. Without the auth method, MON$ATTACHMENTS is never queried (issue #822)
    {
        auto state = std::make_shared<MockSecurityState>();
        state->odsMajor = 13;
        state->odsMinor = 1;
        state->engineVersion = "5.0.4";
        state->contextWireEncrypted = "TRUE";

        DatabasePtr db = createConnectedMockDatabase(state);
        DatabaseSecurityStatus sec = db->getCachedSecurityProtocolStatus(false);
        bool queriedMon = false;
        for (const std::string& sql : state->preparedStatements)
            queriedMon = queriedMon || toUpperAscii(sql).find("MON$") != std::string::npos;
        ok = check(!queriedMon && state->preparedStatements.size() == 1
            && sec.wireEncryption == "Enabled" && sec.remoteProtocol == "TCPv4"
            && sec.authPlugin.IsEmpty(),
            "No auth method: single RDB$GET_CONTEXT query, no MON$ATTACHMENTS") && ok;

        // asking for the auth method later queries it, the rest stays cached
        state->preparedStatements.clear();
        sec = db->getCachedSecurityProtocolStatus(true);
        ok = check(sec.authPlugin == "Srp" && !state->preparedStatements.empty(),
            "No auth method: auth method is loaded when asked for later") && ok;
        state->preparedStatements.clear();
        db->getCachedSecurityProtocolStatus(false);
        db->getCachedSecurityProtocolStatus(true);
        ok = check(state->preparedStatements.empty(),
            "No auth method: full status is cached afterwards") && ok;
    }

    return ok;
}

bool runLiveFirebirdTests(const char* serverEnv)
{
    bool ok = true;
    std::cout << "Running live Firebird Database::getSecurityProtocolStatus() test on '"
              << serverEnv << "'...\n";

    g_useRealFbCppDatabase = true;

    const char* envPath = std::getenv("FR_TEST_DB_PATH");
    wxString baseDir = wxString::FromUTF8(envPath ? envPath : "/tmp");
    wxString dbFile = wxString::Format("%s/fr_pr812_%lu_%lld.fdb",
        baseDir.c_str(),
        static_cast<unsigned long>(wxGetProcessId()),
        static_cast<long long>(std::time(nullptr)));
    if (wxFileExists(dbFile))
        wxRemoveFile(dbFile);

    ServerPtr server = std::make_shared<Server>();
    server->setName_(wxString::FromUTF8(serverEnv));
    server->setHostname(wxString::FromUTF8(serverEnv));

    DatabasePtr db = std::make_shared<Database>();
    db->setServer(server);
    db->setPath(dbFile);
    const char* iscUser = std::getenv("ISC_USER");
    db->setUsername(wxString::FromUTF8(iscUser ? iscUser : "SYSDBA"));
    const char* iscPassword = std::getenv("ISC_PASSWORD");
    wxString password = wxString::FromUTF8(iscPassword ? iscPassword : "masterkey");
    db->setRawPassword(password);
    db->setConnectionCharset("UTF8");

    try
    {
        db->create(8192, 3);
        db->connect(password);

        DatabaseSecurityStatus sec = db->getSecurityProtocolStatus();
        std::cout << "  ODS: " << db->getODSVersion().Major() << "."
                  << db->getODSVersion().Minor()
                  << " | Protocol: " << sec.remoteProtocol
                  << " | Address: " << sec.remoteAddress
                  << " | WireCrypt: " << sec.wireEncryption
                  << " | Auth: " << sec.authPlugin << "\n";

        // Verify the query did not throw and fall back to the dummy initializers
        ok = check(sec.wireEncryption != "Disabled / Standard",
            "Live Firebird: wireEncryption did not fall back to 'Disabled / Standard'") && ok;
        ok = check(sec.authPlugin != "SRP / Legacy" && !sec.authPlugin.IsEmpty(),
            "Live Firebird: authPlugin populated from MON$ATTACHMENTS") && ok;
        ok = check(sec.remoteAddress != "Local / Connected" && !sec.remoteAddress.IsEmpty(),
            "Live Firebird: remoteAddress populated from RDB$GET_CONTEXT") && ok;

        // Cross-check against RDB$GET_CONTEXT('SYSTEM', 'WIRE_ENCRYPTED') on FB 3.0.4+ / 4+ / 5+ / 6+
        {
            auto dalDb = db->getDALDatabase();
            auto tr = dalDb->createTransaction();
            tr->setAccessMode(fr::TransactionAccessMode::Read);
            tr->start();
            auto st = dalDb->createStatement(tr);
            st->prepare("SELECT RDB$GET_CONTEXT('SYSTEM', 'WIRE_ENCRYPTED') FROM RDB$DATABASE");
            st->execute();
            if (st->fetch())
            {
                wxString expected = "N/A";
                if (!st->isNull(0))
                {
                    const std::string raw = st->getString(0);
                    if (raw == "TRUE")
                        expected = "Enabled";
                    else if (raw == "FALSE")
                        expected = "Disabled";
                }
                ok = check(sec.wireEncryption == expected,
                    "Live Firebird: wireEncryption matches RDB$GET_CONTEXT('SYSTEM', 'WIRE_ENCRYPTED')") && ok;
            }
            tr->commit();
        }

        db->drop();
    }
    catch (const std::exception& e)
    {
        std::cerr << "[FAIL] Live Firebird exception: " << e.what() << "\n";
        ok = false;
        try { db->drop(); } catch (...) {}
    }

    if (wxFileExists(dbFile))
        wxRemoveFile(dbFile);
    return ok;
}

} // namespace

namespace fr
{
IDatabasePtr DatabaseFactory::createDatabase(DatabaseBackend)
{
    if (g_useRealFbCppDatabase)
        return std::make_shared<FbCppDatabase>();
    return std::make_shared<MockSecurityDatabase>(g_activeMockState);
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

    wxString tmpHome = wxFileName::GetTempDir() + wxString::Format("/fr_pr812_home_%lu",
        static_cast<unsigned long>(wxGetProcessId()));
    wxFileName::Mkdir(tmpHome, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    config().setUserHomePath(tmpHome);
    wxFileName tmpCfg(tmpHome, "fr_settings.conf");
    config().setConfigFileName(tmpCfg);

    bool ok = runOfflineTests();

    const char* serverEnv = std::getenv("IBPP_TEST_SERVER");
    if (serverEnv && *serverEnv)
        ok = runLiveFirebirdTests(serverEnv) && ok;
    else
        std::cout << "Skipping live Firebird test (set IBPP_TEST_SERVER=localhost to run).\n";

    if (wxFileExists(tmpCfg.GetFullPath()))
        wxRemoveFile(tmpCfg.GetFullPath());
    wxFileName::Rmdir(tmpHome, wxPATH_RMDIR_RECURSIVE);

    return ok ? 0 : 1;
}
