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

// Regression tests for GitHub issue #799:
// "No automatic RDB$DB_KEY if table has no PK."

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/fileconf.h>
#include <wx/filename.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "config/Config.h"
#include "core/CodeTemplateProcessor.h"
#include "core/FRError.h"
#include "core/StringUtils.h"
#include "engine/db/DatabaseFactory.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "frutils.h"
#include "gui/AdvancedMessageDialog.h"
#include "gui/controls/DataGridRows.h"
#include "gui/controls/DataGridTable.h"
#include "metadata/column.h"
#include "metadata/database.h"
#include "metadata/Index.h"
#include "metadata/server.h"
#include "metadata/table.h"
#include "metadata/trigger.h"
#include "metadata/view.h"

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

std::string toLowerAscii(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

wxString normalizeWhitespace(const wxString& s)
{
    wxString out;
    bool inSpace = false;
    for (wxUniChar ch : s)
    {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
        {
            if (!inSpace && !out.empty())
            {
                out += ' ';
                inSpace = true;
            }
        }
        else
        {
            out += ch;
            inSpace = false;
        }
    }
    return out.Trim(true).Trim(false);
}

struct MockTableSpec
{
    std::string name;
    bool isSys = false;
    bool isGtt = false;
    bool isView = false;
    std::string externalPath;
    std::vector<std::string> columns;
    std::vector<std::string> pkColumns;
    std::vector<std::string> uniqueColumns;
};

struct ExecutedDmlCall
{
    std::string sql;
    std::vector<std::vector<uint8_t>> byteParams;
};

struct MockCatalogState
{
    std::map<std::string, MockTableSpec> relations;
    int constraintQueriesForSystemTables = 0;
    int domainLookupQueries = 0;
    int foreignKeyQueries = 0;
    int triggerPropertiesQueries = 0;
    int indexCollectionQueries = 0;
    int activeTransactionQueries = 0;
    std::vector<ExecutedDmlCall> dmlCalls;
};

class MockTransaction : public fr::ITransaction
{
public:
    bool activeM = false;
    void start() override { activeM = true; }
    void commit() override { activeM = false; }
    void rollback() override { activeM = false; }
    void commitRetain() override {}
    void rollbackRetain() override {}
    bool isActive() override { return activeM; }
    void setAccessMode(fr::TransactionAccessMode) override {}
    void setIsolationLevel(fr::TransactionIsolationLevel) override {}
    void setLockResolution(fr::TransactionLockResolution) override {}
};

class MockCatalogDatabase;

class MockCatalogStatement : public fr::IStatement,
    public std::enable_shared_from_this<MockCatalogStatement>
{
public:
    MockCatalogStatement(std::shared_ptr<MockCatalogDatabase> db,
        fr::ITransactionPtr tr, std::shared_ptr<MockCatalogState> state)
        : dbM(std::move(db)), trM(std::move(tr)), stateM(std::move(state))
    {
    }

    struct RowCell
    {
        bool isNull = true;
        std::string strVal;
        int32_t intVal = 0;
        bool boolVal = false;
        std::vector<uint8_t> bytesVal;
    };

    struct ColMeta
    {
        std::string name;
        std::string alias;
        std::string table;
        fr::ColumnType type = fr::ColumnType::Varchar;
        int subtype = 0;
        int size = 32;
    };

    std::shared_ptr<MockCatalogDatabase> dbM;
    fr::ITransactionPtr trM;
    std::shared_ptr<MockCatalogState> stateM;
    std::string sqlM;
    std::map<int, std::string> stringParamsM;
    std::vector<std::vector<uint8_t>> byteParamsM;
    std::vector<ColMeta> colsM;
    std::vector<std::vector<RowCell>> rowsM;
    int rowIdxM = -1;
    int paramCountM = 0;
    fr::StatementType stmtTypeM = fr::StatementType::Select;

    void prepare(const std::string& sql) override
    {
        sqlM = sql;
        stringParamsM.clear();
        byteParamsM.clear();
        colsM.clear();
        rowsM.clear();
        rowIdxM = -1;
        paramCountM = static_cast<int>(std::count(sql.begin(), sql.end(), '?'));
        if (paramCountM > 0)
            byteParamsM.resize(static_cast<size_t>(paramCountM));
        std::string low = toLowerAscii(sql);
        if (low.rfind("delete", 0) == 0)
            stmtTypeM = fr::StatementType::Delete;
        else if (low.rfind("update", 0) == 0)
            stmtTypeM = fr::StatementType::Update;
        else
            stmtTypeM = fr::StatementType::Select;
    }

    std::string getSql() const override { return sqlM; }

    void execute() override
    {
        rowIdxM = -1;
        rowsM.clear();

        if (stmtTypeM == fr::StatementType::Delete || stmtTypeM == fr::StatementType::Update)
        {
            stateM->dmlCalls.push_back({ sqlM, byteParamsM });
            return;
        }

        // Custom result-set statement pre-populated by unit test
        if (!colsM.empty())
            return;

        std::string low = toLowerAscii(sqlM);
        std::string p0 = stringParamsM[0];

        auto isSysRelationName = [&](const std::string& relName) {
            auto it = stateM->relations.find(relName);
            if (it != stateM->relations.end() && it->second.isSys)
                return true;
            return relName.rfind("RDB$", 0) == 0
                || relName.rfind("MON$", 0) == 0
                || relName.rfind("SEC$", 0) == 0;
        };

        // 1a. Database::loadRelationCollections() combined query
        if (low.find("rdb$view_source, rdb$system_flag from rdb$relations") != std::string::npos)
        {
            for (const auto& [name, spec] : stateM->relations)
            {
                std::vector<RowCell> r(4);
                r[0].isNull = false;
                r[0].strVal = name;
                r[1].isNull = false;
                r[1].intVal = spec.isView ? 1 : (spec.isGtt ? 4 : (!spec.externalPath.empty() ? 2 : 0));
                if (spec.isView)
                {
                    r[2].isNull = false;
                    r[2].strVal = "AS SELECT 1 AS ID FROM RDB$DATABASE";
                }
                r[3].isNull = false;
                r[3].intVal = spec.isSys ? 1 : 0;
                rowsM.push_back(r);
            }
            return;
        }

        // 1b. Collection loaders in Tables / SysTables / GTTables / Views
        if (low.find("select rdb$relation_name from rdb$relations") != std::string::npos)
        {
            bool wantSys = low.find("rdb$system_flag = 1") != std::string::npos;
            bool wantGtt = low.find("rdb$relation_type in (4,5)") != std::string::npos;
            bool wantView = low.find("rdb$view_source is not null") != std::string::npos;
            for (const auto& [name, spec] : stateM->relations)
            {
                bool match = false;
                if (wantSys)
                    match = spec.isSys && !spec.isView;
                else if (wantGtt)
                    match = spec.isGtt;
                else if (wantView)
                    match = spec.isView;
                else
                    match = !spec.isSys && !spec.isGtt && !spec.isView;

                if (match)
                {
                    RowCell c;
                    c.isNull = false;
                    c.strVal = name;
                    rowsM.push_back({ c });
                }
            }
            return;
        }

        // 2. Relation::loadProperties()
        if (low.find("from rdb$relations where rdb$relation_name = ?") != std::string::npos)
        {
            auto it = stateM->relations.find(p0);
            if (it != stateM->relations.end())
            {
                const auto& spec = it->second;
                std::vector<RowCell> r(6);
                r[0].isNull = false;
                r[0].strVal = "SYSDBA";
                r[1].isNull = false;
                r[1].intVal = spec.isGtt ? 4 : (!spec.externalPath.empty() ? 2 : 0);
                if (!spec.externalPath.empty())
                {
                    r[2].isNull = false;
                    r[2].strVal = spec.externalPath;
                }
                if (spec.isView)
                {
                    r[3].isNull = false;
                    r[3].strVal = "AS SELECT 1 AS ID FROM RDB$DATABASE";
                }
                r[5].isNull = false;
                r[5].intVal = 0;
                rowsM.push_back(r);
            }
            return;
        }

        // 3. Relation::loadChildren() (columns + joined rdb$fields domain columns)
        if (low.find("join rdb$relation_fields r") != std::string::npos)
        {
            auto it = stateM->relations.find(p0);
            if (it != stateM->relations.end())
            {
                int domIdx = 1;
                for (const auto& colName : it->second.columns)
                {
                    std::vector<RowCell> r(24);
                    r[0].isNull = false;
                    r[0].strVal = colName;
                    r[1].isNull = false;
                    r[1].boolVal = false; // nullable = true
                    r[2].isNull = false;
                    r[2].strVal = "RDB$" + std::to_string(domIdx++);
                    r[4].isNull = false;
                    r[4].strVal = ""; // not computed
                    // Joined Domain::getFieldsSelectColumns() at indices 11..23
                    r[11].isNull = false;
                    r[11].intVal = 37; // VARCHAR
                    r[12].isNull = false;
                    r[12].intVal = 0;  // subtype
                    r[13].isNull = false;
                    r[13].intVal = 128; // byte length
                    r[14].isNull = false;
                    r[14].intVal = 0;  // precision
                    r[15].isNull = false;
                    r[15].intVal = 0;  // scale
                    r[16].isNull = false;
                    r[16].strVal = "UTF8";
                    r[17].isNull = false;
                    r[17].intVal = 32; // character length
                    r[18].isNull = false;
                    r[18].boolVal = false; // nullable
                    r[23].isNull = false;
                    r[23].intVal = 4;  // bytes per char
                    rowsM.push_back(r);
                }
            }
            return;
        }

        // 4. Domain::loadProperties() (should NOT be called for columns primed by Relation::loadChildren)
        if (low.find("from rdb$fields f") != std::string::npos
            && low.find("where f.rdb$field_name") != std::string::npos)
        {
            ++stateM->domainLookupQueries;
            if (!p0.empty())
            {
                std::vector<RowCell> r(14);
                r[0].isNull = false;
                r[0].strVal = p0;
                r[1].isNull = false;
                r[1].intVal = 37; // blr_varying (VARCHAR)
                r[3].isNull = false;
                r[3].intVal = 128;
                r[6].isNull = false;
                r[6].strVal = "UTF8";
                r[7].isNull = false;
                r[7].intVal = 32;
                r[13].isNull = false;
                r[13].intVal = 4;
                rowsM.push_back(r);
            }
            return;
        }

        // 4b. Table::loadForeignKeys() single joined query
        if (low.find("join rdb$ref_constraints c") != std::string::npos
            && low.find("where r.rdb$relation_name = ?") != std::string::npos)
        {
            ++stateM->foreignKeyQueries;
            if (p0 == "NO_PK_TBL")
            {
                // Composite 2-column FK referencing PK_TBL(ID, VAL)
                auto makeFkRow = [](const std::string& col, const std::string& refCol) {
                    std::vector<RowCell> r(7);
                    r[0].isNull = false; r[0].strVal = "FK_COMPOSITE";
                    r[1].isNull = false; r[1].strVal = col;
                    r[2].isNull = false; r[2].strVal = "RESTRICT";
                    r[3].isNull = false; r[3].strVal = "CASCADE";
                    r[4].isNull = false; r[4].strVal = "PK_TBL";
                    r[5].isNull = false; r[5].strVal = refCol;
                    r[6].isNull = false; r[6].strVal = "FK_COMPOSITE_IDX";
                    return r;
                };
                rowsM.push_back(makeFkRow("ID", "ID"));
                rowsM.push_back(makeFkRow("VAL", "VAL"));
            }
            return;
        }

        // 4c. Database::loadTriggerCollections() & Trigger::loadProperties()
        if (low.find("from rdb$triggers") != std::string::npos)
        {
            if (low.find("where rdb$trigger_name = ?") != std::string::npos)
            {
                ++stateM->triggerPropertiesQueries;
                return;
            }
            std::vector<RowCell> r(4);
            r[0].isNull = false; r[0].strVal = "TRG_NO_PK_BI";
            r[1].isNull = false; r[1].intVal = 0; // active
            r[2].isNull = false; r[2].intVal = 1; // BEFORE INSERT (DML)
            r[3].isNull = false; r[3].strVal = "NO_PK_TBL";
            rowsM.push_back(r);
            return;
        }

        // 4d. Database::loadIndexCollections()
        if (low.find("from rdb$indices") != std::string::npos)
        {
            ++stateM->indexCollectionQueries;
            std::vector<RowCell> r1(3);
            r1[0].isNull = false; r1[0].strVal = "IDX_USER_ONLY";
            r1[1].isNull = false; r1[1].intVal = 0;
            r1[2].isNull = false; r1[2].intVal = 0;
            rowsM.push_back(r1);

            std::vector<RowCell> r2(3);
            r2[0].isNull = false; r2[0].strVal = "PK_TBL_IDX";
            r2[1].isNull = false; r2[1].intVal = 0;
            r2[2].isNull = false; r2[2].intVal = 1;
            rowsM.push_back(r2);
            return;
        }

        // 5. Table::loadPrimaryKey() / loadUniqueConstraints()
        if (low.find("from rdb$relation_constraints r, rdb$index_segments i") != std::string::npos)
        {
            if (isSysRelationName(p0))
                ++stateM->constraintQueriesForSystemTables;

            auto it = stateM->relations.find(p0);
            if (it != stateM->relations.end())
            {
                bool wantPk = low.find("primary key") != std::string::npos;
                const auto& cols = wantPk ? it->second.pkColumns : it->second.uniqueColumns;
                std::string cname = wantPk ? ("PK_" + p0) : ("UQ_" + p0);
                std::string ixname = cname + "_IDX";
                for (const auto& col : cols)
                {
                    std::vector<RowCell> r(3);
                    r[0].isNull = false;
                    r[0].strVal = cname;
                    r[1].isNull = false;
                    r[1].strVal = col;
                    r[2].isNull = false;
                    r[2].strVal = ixname;
                    rowsM.push_back(r);
                }
            }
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
    void setString(int index, const std::string& value) override { stringParamsM[index] = value; }
    void setInt32(int, int32_t) override {}
    void setInt64(int, int64_t) override {}
    void setDouble(int, double) override {}
    void setBool(int, bool) override {}
    void setDate(int, int, int, int) override {}
    void setTime(int, int, int, int, int) override {}
    void setTimestamp(int, int, int, int, int, int, int, int) override {}
    void setBytes(int index, const void* data, int size) override
    {
        if (index >= 0)
        {
            if (static_cast<size_t>(index) >= byteParamsM.size())
                byteParamsM.resize(static_cast<size_t>(index) + 1);
            const auto* p = static_cast<const uint8_t*>(data);
            byteParamsM[static_cast<size_t>(index)].assign(p, p + size);
        }
    }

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
        if (isNull(index))
            return "";
        return rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].strVal;
    }

    int32_t getInt32(int index) override
    {
        if (isNull(index))
            return 0;
        return rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].intVal;
    }

    int64_t getInt64(int index) override { return getInt32(index); }
    double getDouble(int) override { return 0.0; }

    bool getBool(int index) override
    {
        if (isNull(index))
            return false;
        return rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].boolVal;
    }

    void getBytes(int index, void* data, int size) override
    {
        if (isNull(index) || size <= 0)
            return;
        const auto& bytes = rowsM[static_cast<size_t>(rowIdxM)][static_cast<size_t>(index)].bytesVal;
        int toCopy = std::min(size, static_cast<int>(bytes.size()));
        std::memcpy(data, bytes.data(), static_cast<size_t>(toCopy));
    }

    fr::IBlobPtr getBlob(int) override { return nullptr; }
    void setBlob(int, fr::IBlobPtr) override {}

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

    int getColumnCount() override
    {
        if (!colsM.empty())
            return static_cast<int>(colsM.size());
        return rowsM.empty() ? 0 : static_cast<int>(rowsM[0].size());
    }
    std::string getColumnName(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].name : "";
    }
    fr::ColumnType getColumnType(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].type : fr::ColumnType::Unknown;
    }
    int getColumnSubtype(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].subtype : 0;
    }
    int getColumnScale(int) override { return 0; }
    int getColumnSize(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].size : 0;
    }
    std::string getColumnAlias(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].alias : "";
    }
    std::string getColumnTable(int index) override
    {
        return (index >= 0 && index < static_cast<int>(colsM.size()))
            ? colsM[static_cast<size_t>(index)].table : "";
    }

    std::string getPlan() override { return ""; }
    fr::StatementType getType() override { return stmtTypeM; }
    int getParameterCount() override { return paramCountM; }
    std::string getParameterName(int) override { return ""; }
    std::vector<int> findParameterIndicesByName(const std::string&) override { return {}; }
    fr::ColumnType getParameterType(int) override { return fr::ColumnType::Char; }
    int getParameterSubtype(int) override { return 1; }
    int getParameterScale(int) override { return 0; }
    int getParameterSize(int) override { return 8; }
    int getAffectedRows() override { return 1; }

    fr::IDatabasePtr getDatabase() override;
    fr::ITransactionPtr getTransaction() override { return trM; }
};

class MockCatalogDatabase : public fr::IDatabase
{
public:
    explicit MockCatalogDatabase(std::shared_ptr<MockCatalogState> state)
        : stateM(std::move(state))
    {
    }

    std::shared_ptr<MockCatalogState> stateM;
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
        return std::make_shared<MockTransaction>();
    }
    fr::IStatementPtr createStatement(fr::ITransactionPtr tr) override
    {
        return std::make_shared<MockCatalogStatement>(
            std::static_pointer_cast<MockCatalogDatabase>(shared_from_this()), tr, stateM);
    }
    fr::IBlobPtr createBlob(fr::ITransactionPtr) override { return nullptr; }

    int getDialect() override { return 3; }
    std::string getUserPassword() override { return ""; }
    std::string getUsername() override { return "SYSDBA"; }
    std::string getRole() override { return ""; }
    void getConnectedUsers(std::vector<std::string>&) override {}
    std::string getEngineVersion() override { return "5.0.0"; }
    std::string getTimezoneName(int) override { return "UTC"; }
    void getInfo(fr::DatabaseInfoData* data) override
    {
        if (data)
        {
            data->ods = 13;
            data->odsMinor = 1;
            data->pageSize = 8192;
            data->pages = 100;
        }
    }
    void getActiveTransactions(std::vector<fr::TransactionInfo>& transactions) override
    {
        ++stateM->activeTransactionQueries;
        transactions.clear();
        fr::TransactionInfo tx;
        tx.id = 42;
        tx.readOnly = true;
        tx.wait = true;
        transactions.push_back(tx);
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

fr::IDatabasePtr MockCatalogStatement::getDatabase()
{
    return dbM;
}

bool g_useRealFbCppDatabase = false;
std::shared_ptr<MockCatalogState> g_activeMockState;

wxString loadBrowseDataTemplate()
{
#ifdef FR_SOURCE_DIR
    wxFileName fn(wxString::FromUTF8(FR_SOURCE_DIR) + "/sys-templates/browse_data.template");
    if (fn.FileExists())
        return loadEntireFile(fn);
#endif
    wxFileName localFn("sys-templates/browse_data.template");
    if (!localFn.FileExists())
        localFn = wxFileName("../sys-templates/browse_data.template");
    return loadEntireFile(localFn);
}

bool runOfflineTests(const wxString& browseTemplate)
{
    bool ok = true;
    std::cout << "Running offline Browse Data & RDB$DB_KEY tests (Issue #799)...\n";

    auto state = std::make_shared<MockCatalogState>();
    state->relations["NO_PK_TBL"] = { "NO_PK_TBL", false, false, false, "", { "COL1", "COL2" }, {}, {} };
    state->relations["T_SECOND"] = { "T_SECOND", false, false, false, "", { "VAL2" }, {}, {} };
    state->relations["PK_TBL"] = { "PK_TBL", false, false, false, "", { "ID", "NAME" }, { "ID" }, {} };
    state->relations["UQ_TBL"] = { "UQ_TBL", false, false, false, "", { "CODE", "LABEL" }, {}, { "CODE" } };
    state->relations["GTT_NOPK"] = { "GTT_NOPK", false, true, false, "", { "TMP_A", "TMP_B" }, {}, {} };
    state->relations["EXT_TBL"] = { "EXT_TBL", false, false, false, "/tmp/ext.dat", { "EXT_COL" }, {}, {} };
    state->relations["V_SAMPLE"] = { "V_SAMPLE", false, false, true, "", { "VID" }, {}, {} };
    state->relations["MON$ATTACHMENTS"] = { "MON$ATTACHMENTS", true, false, false, "", { "MON$ATTACHMENT_ID" }, {}, {} };
    state->relations["SEC$USERS"] = { "SEC$USERS", true, false, false, "", { "SEC$USER_NAME" }, {}, {} };
    state->relations["PLG$PROF_SESSIONS"] = { "PLG$PROF_SESSIONS", true, false, false, "", { "PROFILE_ID" }, {}, {} };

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

    // 1. Template expansion checks on browse_data.template
    auto expandBrowseSql = [&](MetadataItem* item) {
        CodeTemplateProcessor tp(item, nullptr);
        wxString sql;
        tp.processTemplateText(sql, browseTemplate, item, nullptr);
        return normalizeWhitespace(sql);
    };

    Relation* noPkTbl = db->findRelation(Identifier("NO_PK_TBL"));
    ok = check(noPkTbl != nullptr, "Found NO_PK_TBL in Database") && ok;
    if (noPkTbl)
    {
        wxString sql = expandBrowseSql(noPkTbl);
        ok = check(sql == "SELECT r.RDB$DB_KEY, r.COL1, r.COL2 FROM NO_PK_TBL r",
            "User table without PK or UNIQUE includes r.RDB$DB_KEY in Browse data") && ok;
    }

    Relation* pkTbl = db->findRelation(Identifier("PK_TBL"));
    ok = check(pkTbl != nullptr, "Found PK_TBL in Database") && ok;
    if (pkTbl)
    {
        wxString sql = expandBrowseSql(pkTbl);
        ok = check(sql == "SELECT r.ID, r.NAME FROM PK_TBL r",
            "User table with Primary Key omits RDB$DB_KEY in Browse data") && ok;
    }

    Relation* uqTbl = db->findRelation(Identifier("UQ_TBL"));
    ok = check(uqTbl != nullptr, "Found UQ_TBL in Database") && ok;
    if (uqTbl)
    {
        wxString sql = expandBrowseSql(uqTbl);
        ok = check(sql == "SELECT r.CODE, r.LABEL FROM UQ_TBL r",
            "User table with UNIQUE constraint omits RDB$DB_KEY in Browse data") && ok;
    }

    Relation* gttTbl = db->findRelation(Identifier("GTT_NOPK"));
    ok = check(gttTbl != nullptr, "Found GTT_NOPK in Database") && ok;
    if (gttTbl)
    {
        wxString sql = expandBrowseSql(gttTbl);
        ok = check(sql == "SELECT r.RDB$DB_KEY, r.TMP_A, r.TMP_B FROM GTT_NOPK r",
            "Global Temporary Table without PK/UNIQUE includes r.RDB$DB_KEY in Browse data") && ok;
    }

    Relation* extTbl = db->findRelation(Identifier("EXT_TBL"));
    ok = check(extTbl != nullptr, "Found EXT_TBL in Database") && ok;
    if (extTbl)
    {
        wxString sql = expandBrowseSql(extTbl);
        ok = check(sql == "SELECT r.EXT_COL FROM EXT_TBL r",
            "External table omits RDB$DB_KEY in Browse data") && ok;
    }

    Relation* viewRel = db->findRelation(Identifier("V_SAMPLE"));
    ok = check(viewRel != nullptr, "Found V_SAMPLE in Database") && ok;
    if (viewRel)
    {
        wxString sql = expandBrowseSql(viewRel);
        ok = check(sql == "SELECT r.VID FROM V_SAMPLE r",
            "View omits RDB$DB_KEY in Browse data") && ok;
    }

    for (const char* sysName : { "MON$ATTACHMENTS", "SEC$USERS", "PLG$PROF_SESSIONS" })
    {
        Relation* sysRel = db->findRelation(Identifier(sysName));
        ok = check(sysRel != nullptr && sysRel->isSystem(),
            (std::string(sysName) + " is found and classified as system table").c_str()) && ok;
        if (sysRel)
        {
            wxString sql = expandBrowseSql(sysRel);
            ok = check(sql.Find("DB_KEY") == wxNOT_FOUND,
                (std::string(sysName) + " omits RDB$DB_KEY in Browse data").c_str()) && ok;
        }
    }
    ok = check(state->constraintQueriesForSystemTables == 0,
        "No PK/UNIQUE metadata queries executed for system/monitoring tables") && ok;

    // Tier 2 #6 metadata N+1 elimination checks
    {
        // 1. Relation::loadChildren() primed domains -> zero separate Domain::loadProperties() queries
        state->domainLookupQueries = 0;
        Table* noPk = dynamic_cast<Table*>(db->findRelation(Identifier("NO_PK_TBL")));
        if (noPk)
        {
            noPk->ensureChildrenLoaded();
            wxString firstType;
            for (auto it = noPk->begin(); it != noPk->end(); ++it)
                firstType = (*it)->getDatatype(false);
            ok = check(state->domainLookupQueries == 0 && firstType.Upper() == "VARCHAR(32)",
                "Relation::loadChildren primes column domains with zero N+1 RDB$FIELDS queries") && ok;

            // 2. Single-query Table::loadForeignKeys()
            state->foreignKeyQueries = 0;
            std::vector<ForeignKey>* fks = noPk->getForeignKeys();
            ok = check(state->foreignKeyQueries == 1 && fks && fks->size() == 1
                && (*fks)[0].getName_() == "FK_COMPOSITE"
                && (*fks)[0].getReferencedTable() == "PK_TBL"
                && (*fks)[0].getColumns().size() == 2
                && (*fks)[0].getReferencedColumns().size() == 2
                && (*fks)[0].getReferencedColumns()[1] == "VAL",
                "Table::loadForeignKeys collapses composite FK into a single joined query") && ok;
        }

        // 3. Database::loadTriggerCollections() pre-populated relationName -> zero Trigger::loadProperties() queries
        state->triggerPropertiesQueries = 0;
        DMLTriggerPtr trg = db->getDMLTriggers()->findByName("TRG_NO_PK_BI");
        ok = check(trg != nullptr && trg->getRelationName() == "NO_PK_TBL"
            && state->triggerPropertiesQueries == 0,
            "Database::loadTriggerCollections primes trigger relationName with zero per-trigger queries") && ok;

        // 4. Single-pass Database::loadIndexCollections()
        ok = check(state->indexCollectionQueries == 1
            && db->getIndices()->findByName("IDX_USER_ONLY") != nullptr
            && db->getIndices()->findByName("PK_TBL_IDX") != nullptr
            && db->getSysIndices()->findByName("PK_TBL_IDX") != nullptr
            && db->getSysIndices()->findByName("IDX_USER_ONLY") == nullptr
            && db->getUsrIndices()->findByName("IDX_USER_ONLY") != nullptr,
            "Database::loadIndexCollections loads all index collections in one SQL query") && ok;

        // 5. Decoupled MON$TRANSACTIONS in Database::getInfo()
        state->activeTransactionQueries = 0;
        (void)db->getInfo();
        ok = check(state->activeTransactionQueries == 0,
            "Database::getInfo() does not query MON$TRANSACTIONS") && ok;
        const auto& txs = db->getInfo(true).getActiveTransactions();
        ok = check(state->activeTransactionQueries == 1
            && txs.size() == 1 && txs[0].id == 42,
            "Database::getInfo(true) loads active transactions on demand") && ok;
    }

    // 2. DataGridRows behavior without vs. with RDB$DB_KEY
    auto mockDalDb = std::dynamic_pointer_cast<MockCatalogDatabase>(db->getDALDatabase());
    auto mockTr = mockDalDb->createTransaction();
    mockTr->start();

    // 2a. Without RDB$DB_KEY -> cannot delete or edit
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "COL1", "COL1", "NO_PK_TBL", fr::ColumnType::Varchar, 0, 32 }
        };
        MockCatalogStatement::RowCell c0;
        c0.isNull = false;
        c0.strVal = "alpha";
        st->rowsM.push_back({ c0 });

        DataGridRows rows(db.get());
        rows.initialize(st);
        st->fetch();
        rows.addRow(st);

        ok = check(!rows.canRemoveRow(0),
            "DataGridRows::canRemoveRow is false on PK-less table without RDB$DB_KEY") && ok;
        ok = check(rows.isColumnReadonly(0),
            "DataGridRows column is read-only on PK-less table without RDB$DB_KEY") && ok;
    }

    // 2b. With RDB$DB_KEY (including SQL aliases) -> can edit and delete via WHERE RDB$DB_KEY = ?
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "DB_KEY", "MY_KEY", "NO_PK_TBL", fr::ColumnType::Char, 1, 8 },
            { "COL1", "MY_COL1", "NO_PK_TBL", fr::ColumnType::Varchar, 0, 32 }
        };
        std::vector<uint8_t> key0 = { 0x80, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x20 };
        MockCatalogStatement::RowCell kCell, vCell;
        kCell.isNull = false;
        kCell.bytesVal = key0;
        vCell.isNull = false;
        vCell.strVal = "before";
        st->rowsM.push_back({ kCell, vCell });

        DataGridRows rows(db.get());
        rows.initialize(st);
        st->fetch();
        rows.addRow(st);

        ok = check(rows.canRemoveRow(0),
            "DataGridRows::canRemoveRow is true on PK-less table with RDB$DB_KEY") && ok;
        ok = check(rows.isColumnReadonly(0),
            "DB_KEY column itself remains read-only") && ok;
        ok = check(!rows.isColumnReadonly(1),
            "Data column is editable when RDB$DB_KEY is present") && ok;

        state->dmlCalls.clear();
        wxString updSql = rows.setFieldValue(0, 1, "after", false);
        ok = check(updSql.Find("UPDATE NO_PK_TBL SET COL1 = 'after' WHERE  RDB$DB_KEY = ?") != wxNOT_FOUND,
            "setFieldValue uses underlying column name and WHERE RDB$DB_KEY = ?") && ok;
        ok = check(state->dmlCalls.size() == 1
            && state->dmlCalls[0].byteParams.size() == 1
            && state->dmlCalls[0].byteParams[0] == key0,
            "setFieldValue binds exact 8-byte RDB$DB_KEY (preserving 0x20 byte)") && ok;

        state->dmlCalls.clear();
        wxString delSql;
        bool removed = rows.removeRows(0, 1, delSql);
        ok = check(removed && delSql.Find("DELETE FROM NO_PK_TBL WHERE  RDB$DB_KEY = ?;") != wxNOT_FOUND,
            "removeRows executes DELETE FROM ... WHERE RDB$DB_KEY = ?") && ok;
        ok = check(state->dmlCalls.size() == 1
            && state->dmlCalls[0].byteParams.size() == 1
            && state->dmlCalls[0].byteParams[0] == key0,
            "removeRows binds exact 8-byte RDB$DB_KEY") && ok;
    }

    // 2b-2. Deleting from a sorted/filtered grid removes the records shown in
    // the selected rows, not the ones at the same unsorted position (issue #836)
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "DB_KEY", "DB_KEY", "NO_PK_TBL", fr::ColumnType::Char, 1, 8 },
            { "COL1", "COL1", "NO_PK_TBL", fr::ColumnType::Varchar, 0, 32 }
        };
        auto keyOf = [](uint8_t n) {
            return std::vector<uint8_t>{ 0x80, 0, 0, 0, 1, 0, 0, n };
        };
        const char* values[] = { "delta", "alpha", "charlie", "bravo" };
        for (uint8_t i = 0; i < 4; ++i)
        {
            MockCatalogStatement::RowCell k, v;
            k.isNull = false;
            k.bytesVal = keyOf(i);
            v.isNull = false;
            v.strVal = values[i];
            st->rowsM.push_back({ k, v });
        }

        DataGridTable table(st, db.get());
        table.initialFetch(false);
        table.fetchAllSynchronous();
        ok = check(table.GetNumberRows() == 4, "DataGridTable fetched 4 rows") && ok;

        table.sortColumn(1, true);
        state->dmlCalls.clear();
        wxArrayInt viewRows;
        viewRows.Add(0);    // alpha, stored in row 1
        viewRows.Add(1);    // bravo, stored in row 3
        ok = check(table.removeViewRows(viewRows) == 2
            && state->dmlCalls.size() == 2
            && state->dmlCalls[0].byteParams[0] == keyOf(1)
            && state->dmlCalls[1].byteParams[0] == keyOf(3),
            "Deleting rows of a sorted grid deletes the displayed records") && ok;

        table.clearFilterAndSort();
        table.filterRows("charlie");
        state->dmlCalls.clear();
        ok = check(table.DeleteRows(0, 1)
            && state->dmlCalls.size() == 1
            && state->dmlCalls[0].byteParams[0] == keyOf(2),
            "Deleting a row of a filtered grid deletes the displayed record") && ok;

        state->dmlCalls.clear();
        ok = check(!table.DeleteRows(5, 1) && state->dmlCalls.empty(),
            "Deleting a row outside of the filtered grid does nothing") && ok;
    }

    // 2c. External table remains read-only and non-deletable even if DB_KEY is selected
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "DB_KEY", "DB_KEY", "EXT_TBL", fr::ColumnType::Char, 1, 8 },
            { "EXT_COL", "EXT_COL", "EXT_TBL", fr::ColumnType::Varchar, 0, 32 }
        };
        MockCatalogStatement::RowCell kCell, vCell;
        kCell.isNull = false;
        kCell.bytesVal = { 1, 2, 3, 4, 5, 6, 7, 8 };
        vCell.isNull = false;
        vCell.strVal = "ext";
        st->rowsM.push_back({ kCell, vCell });

        DataGridRows rows(db.get());
        rows.initialize(st);
        st->fetch();
        rows.addRow(st);

        ok = check(!rows.canRemoveRow(0) && rows.isColumnReadonly(1),
            "External table remains read-only and non-deletable even with DB_KEY") && ok;
    }

    // 2d. Multi-table query with two RDB$DB_KEY columns binds the matching table's DB_KEY
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "DB_KEY", "DB_KEY", "NO_PK_TBL", fr::ColumnType::Char, 1, 8 },
            { "COL1", "COL1", "NO_PK_TBL", fr::ColumnType::Varchar, 0, 32 },
            { "DB_KEY", "DB_KEY", "T_SECOND", fr::ColumnType::Char, 1, 8 },
            { "VAL2", "VAL2", "T_SECOND", fr::ColumnType::Varchar, 0, 32 }
        };
        std::vector<uint8_t> keyFirst = { 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18 };
        std::vector<uint8_t> keySecond = { 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8 };

        MockCatalogStatement::RowCell k1, v1, k2, v2;
        k1.isNull = false; k1.bytesVal = keyFirst;
        v1.isNull = false; v1.strVal = "t1_old";
        k2.isNull = false; k2.bytesVal = keySecond;
        v2.isNull = false; v2.strVal = "t2_old";
        st->rowsM.push_back({ k1, v1, k2, v2 });

        DataGridRows rows(db.get());
        rows.initialize(st);
        st->fetch();
        rows.addRow(st);

        state->dmlCalls.clear();
        rows.setFieldValue(0, 1, "t1_new", false);
        ok = check(state->dmlCalls.size() == 1
            && state->dmlCalls[0].byteParams.size() == 1
            && state->dmlCalls[0].byteParams[0] == keyFirst,
            "Multi-table query binds first table's DB_KEY (not overwritten by second table's DB_KEY)") && ok;

        state->dmlCalls.clear();
        rows.setFieldValue(0, 3, "t2_new", false);
        ok = check(state->dmlCalls.size() == 1
            && state->dmlCalls[0].byteParams.size() == 1
            && state->dmlCalls[0].byteParams[0] == keySecond,
            "Multi-table query binds second table's DB_KEY when updating second table") && ok;
    }

    // 2e. 16-byte composite view DB_KEY formats all 16 bytes cleanly without out-of-bounds read
    {
        auto st = std::dynamic_pointer_cast<MockCatalogStatement>(mockDalDb->createStatement(mockTr));
        st->colsM = {
            { "VID", "VID", "V_SAMPLE", fr::ColumnType::Varchar, 0, 32 },
            { "DB_KEY", "DB_KEY", "V_SAMPLE", fr::ColumnType::Char, 1, 16 }
        };
        MockCatalogStatement::RowCell vCell, kCell;
        vCell.isNull = false;
        vCell.strVal = "row";
        kCell.isNull = false;
        kCell.bytesVal = {
            0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
            0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18
        };
        st->rowsM.push_back({ vCell, kCell });

        DataGridRows rows(db.get());
        rows.initialize(st);
        st->fetch();
        rows.addRow(st);

        wxString formatted = rows.getFieldValue(0, 1);
        ok = check(formatted.length() == 35 && formatted.Find("-") == 17,
            "16-byte view DB_KEY stores and formats both 8-byte components cleanly") && ok;
    }

    db->disconnect();
    return ok;
}

bool runLiveFirebirdTests(const wxString& browseTemplate, const char* serverEnv)
{
    bool ok = true;
    std::cout << "Running live Firebird Browse Data & RDB$DB_KEY tests on '" << serverEnv << "'...\n";

    g_useRealFbCppDatabase = true;

    const char* envPath = std::getenv("FR_TEST_DB_PATH");
    const wxString baseDir = wxString::FromUTF8(envPath ? envPath : "/tmp");
    wxString dbFile = baseDir + wxString::Format("/fr_issue799_%lu.fdb",
        static_cast<unsigned long>(wxGetProcessId()));
    if (wxFileExists(dbFile))
        wxRemoveFile(dbFile);

    ServerPtr server = std::make_shared<Server>();
    server->setName_(wxString::FromUTF8(serverEnv));
    server->setHostname(wxString::FromUTF8(serverEnv));

    DatabasePtr db = std::make_shared<Database>();
    db->setServer(server);
    db->setPath(dbFile);
    char* iscUser = std::getenv("ISC_USER");
    db->setUsername(wxString::FromUTF8(iscUser ? iscUser : "SYSDBA"));
    char* iscPassword = std::getenv("ISC_PASSWORD");
    wxString password = wxString(iscPassword ? iscPassword : "masterkey");
    db->setRawPassword(password);
    db->setConnectionCharset("UTF8");

    try
    {
        db->create(8192, 3);
        db->connect(password);

        // Create a PK-less table with two identical duplicate rows
        {
            auto tr = db->getDALDatabase()->createTransaction();
            tr->start();
            auto st = db->getDALDatabase()->createStatement(tr);
            st->prepare("CREATE TABLE T_NOPK (NAME VARCHAR(30), AMOUNT INTEGER)");
            st->execute();
            tr->commit();
        }
        {
            auto tr = db->getDALDatabase()->createTransaction();
            tr->start();
            auto st = db->getDALDatabase()->createStatement(tr);
            st->prepare("INSERT INTO T_NOPK (NAME, AMOUNT) VALUES ('dup', 10)");
            st->execute();
            st->execute();
            tr->commit();
        }

        // Reload tables collection and expand browse_data.template on T_NOPK
        db->getTables()->invalidate();
        db->getTables()->ensureChildrenLoaded();
        Relation* tNoPk = db->findRelation(Identifier("T_NOPK"));
        ok = check(tNoPk != nullptr, "Live Firebird: found T_NOPK") && ok;

        CodeTemplateProcessor tp(tNoPk, nullptr);
        wxString browseSql;
        tp.processTemplateText(browseSql, browseTemplate, tNoPk, nullptr);
        wxString normSql = normalizeWhitespace(browseSql);
        ok = check(normSql == "SELECT r.RDB$DB_KEY, r.NAME, r.AMOUNT FROM T_NOPK r",
            "Live Firebird: browse_data.template expands with r.RDB$DB_KEY for T_NOPK") && ok;

        // Execute generated SQL, update row 0 and delete row 1 via DataGridRows + RDB$DB_KEY
        {
            auto tr = db->getDALDatabase()->createTransaction();
            tr->start();
            auto st = db->getDALDatabase()->createStatement(tr);
            st->prepare(wx2std(browseSql, db->getCharsetConverter()));
            st->execute();

            DataGridRows rows(db.get());
            rows.initialize(st);
            while (st->fetch())
                rows.addRow(st);

            ok = check(rows.getRowCount() == 2, "Live Firebird: fetched 2 duplicate rows") && ok;
            ok = check(rows.canRemoveRow(0) && rows.canRemoveRow(1),
                "Live Firebird: canRemoveRow enabled on both rows via RDB$DB_KEY") && ok;

            rows.setFieldValue(0, 1, "updated_first", false);
            wxString delSql;
            bool deleted = rows.removeRows(1, 1, delSql);
            ok = check(deleted, "Live Firebird: deleted second duplicate row via RDB$DB_KEY") && ok;
            tr->commit();
        }

        // Verify in Firebird that exactly 1 row remains and its NAME is 'updated_first',
        // also testing aliased RDB$DB_KEY and column alias handling
        {
            auto tr = db->getDALDatabase()->createTransaction();
            tr->start();
            auto st = db->getDALDatabase()->createStatement(tr);
            st->prepare("SELECT r.RDB$DB_KEY AS K, r.NAME AS N, r.AMOUNT FROM T_NOPK r");
            st->execute();

            DataGridRows rows(db.get());
            rows.initialize(st);
            while (st->fetch())
                rows.addRow(st);

            ok = check(rows.getRowCount() == 1,
                "Live Firebird: exactly 1 row remains after RDB$DB_KEY delete") && ok;
            ok = check(rows.getFieldValue(0, 1) == "updated_first",
                "Live Firebird: remaining row has updated value from RDB$DB_KEY update") && ok;
            ok = check(rows.canRemoveRow(0) && !rows.isColumnReadonly(1),
                "Live Firebird: aliased RDB$DB_KEY (AS K) and aliased column (AS N) remain editable/deletable") && ok;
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
    return std::make_shared<MockCatalogDatabase>(g_activeMockState);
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

    wxString tmpHome = wxFileName::GetTempDir() + wxString::Format("/fr_issue799_home_%lu",
        static_cast<unsigned long>(wxGetProcessId()));
    wxFileName::Mkdir(tmpHome, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    config().setUserHomePath(tmpHome);
    wxFileName tmpCfg(tmpHome, "fr_settings.conf");
    config().setConfigFileName(tmpCfg);

    wxString browseTemplate = loadBrowseDataTemplate();
    bool ok = check(!browseTemplate.IsEmpty(), "Loaded sys-templates/browse_data.template");
    if (ok)
        ok = runOfflineTests(browseTemplate) && ok;

    const char* serverEnv = std::getenv("IBPP_TEST_SERVER");
    if (serverEnv && *serverEnv)
        ok = runLiveFirebirdTests(browseTemplate, serverEnv) && ok;
    else
        std::cout << "Skipping live Firebird test (set IBPP_TEST_SERVER=localhost to run).\n";

    if (wxFileExists(tmpCfg.GetFullPath()))
        wxRemoveFile(tmpCfg.GetFullPath());
    wxFileName::Rmdir(tmpHome, wxPATH_RMDIR_RECURSIVE);

    return ok ? 0 : 1;
}
