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

// Unit and regression tests for Generator and Generators collection (PR #794):
// - Unquoted parameter binding vs quoted GEN_ID() SQL for case-sensitive names
// - NULL handling for RDB$INITIAL_VALUE and RDB$GENERATOR_INCREMENT (no INCREMENT BY 0)
// - Independent START WITH and INCREMENT BY clauses in Generator::getSource()
// - Batch collection loading, selective value refresh, observer notifications,
//   and single-roundtrip Generator::loadValue()

#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "config/Config.h"
#include "core/Observer.h"
#include "core/ProgressIndicator.h"
#include "engine/MetadataLoader.h"
#include "engine/db/IStatement.h"
#include "metadata/collection.h"
#include "metadata/database.h"
#include "metadata/generator.h"
#include "metadata/MetadataItemVisitor.h"

namespace
{

struct GenRow
{
    std::string name;
    std::optional<int64_t> initialValue;
    std::optional<int64_t> incrementValue;
    int64_t currentValue = 0;
};

struct TestGenState
{
    int odsMajor = 13;
    int odsMinor = 1;
    std::vector<GenRow> rows;
    std::vector<std::string> createStatementSqls;
    std::vector<std::string> boundParam0Strings;
    int rdbGeneratorsExecutions = 0;
    int genIdExecutions = 0;
    std::map<std::string, fr::IStatementPtr> cachedStatements;
};

TestGenState gState;

class FakeGeneratorStatement : public fr::IStatement
{
private:
    std::string sqlM;
    std::string boundNameM;
    std::vector<GenRow> resultRowsM;
    int rowIndexM = -1;
    bool isGenIdQueryM = false;

public:
    explicit FakeGeneratorStatement(const std::string& sql) : sqlM(sql)
    {
        isGenIdQueryM = (sqlM.find("select gen_id(") == 0);
    }

    void prepare(const std::string& sql) override { sqlM = sql; }
    std::string getSql() const override { return sqlM; }

    void setString(int index, const std::string& value) override
    {
        if (index == 0)
        {
            boundNameM = value;
            gState.boundParam0Strings.push_back(value);
        }
    }

    void execute() override
    {
        resultRowsM.clear();
        rowIndexM = -1;

        if (isGenIdQueryM)
        {
            ++gState.genIdExecutions;
            // Extract identifier between "select gen_id(" and ", 0)"
            size_t p1 = std::string("select gen_id(").size();
            size_t p2 = sqlM.find(", 0)");
            std::string rawIdent = (p2 != std::string::npos)
                ? sqlM.substr(p1, p2 - p1) : "";
            if (rawIdent.size() >= 2 && rawIdent.front() == '"' && rawIdent.back() == '"')
                rawIdent = rawIdent.substr(1, rawIdent.size() - 2);

            for (const auto& r : gState.rows)
            {
                if (r.name == rawIdent)
                {
                    resultRowsM.push_back(r);
                    break;
                }
            }
            if (resultRowsM.empty())
                resultRowsM.push_back({rawIdent, std::nullopt, std::nullopt, 0});
        }
        else
        {
            ++gState.rdbGeneratorsExecutions;
            bool hasWhereParam = (sqlM.find("= ?") != std::string::npos);
            for (const auto& r : gState.rows)
            {
                if (!hasWhereParam || r.name == boundNameM)
                    resultRowsM.push_back(r);
            }
        }
    }

    bool fetch() override
    {
        ++rowIndexM;
        return rowIndexM >= 0 && static_cast<size_t>(rowIndexM) < resultRowsM.size();
    }

    void close() override {}

    void setNull(int) override {}
    void setInt32(int, int32_t) override {}
    void setInt64(int, int64_t) override {}
    void setDouble(int, double) override {}
    void setBool(int, bool) override {}
    void setDate(int, int, int, int) override {}
    void setTime(int, int, int, int, int) override {}
    void setTimestamp(int, int, int, int, int, int, int, int) override {}
    void setBytes(int, const void*, int) override {}

    bool isNull(int index) override
    {
        const auto& r = resultRowsM.at(static_cast<size_t>(rowIndexM));
        if (isGenIdQueryM)
            return false;
        if (index == 0)
            return false;
        if (index == 1)
            return !r.initialValue.has_value();
        if (index == 2)
            return !r.incrementValue.has_value();
        return true;
    }

    std::string getString(int index) override
    {
        const auto& r = resultRowsM.at(static_cast<size_t>(rowIndexM));
        return (index == 0) ? r.name : "";
    }

    int64_t getInt64(int index) override
    {
        if (isNull(index))
            return 0; // Matches FbCppStatement::getInt64() returning 0 on NULL
        const auto& r = resultRowsM.at(static_cast<size_t>(rowIndexM));
        if (isGenIdQueryM)
            return r.currentValue;
        if (index == 1)
            return r.initialValue.value();
        if (index == 2)
            return r.incrementValue.value();
        return 0;
    }

    int32_t getInt32(int) override { return 0; }
    double getDouble(int) override { return 0.0; }
    bool getBool(int) override { return false; }

    void getBytes(int, void*, int) override {}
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

    int getColumnCount() override { return isGenIdQueryM ? 1 : 3; }
    std::string getColumnName(int) override { return ""; }
    fr::ColumnType getColumnType(int) override { return fr::ColumnType::BigInt; }
    int getColumnSubtype(int) override { return 0; }
    int getColumnScale(int) override { return 0; }
    int getColumnSize(int) override { return 0; }
    std::string getColumnAlias(int) override { return ""; }
    std::string getColumnTable(int) override { return ""; }

    std::string getPlan() override { return ""; }
    fr::StatementType getType() override { return fr::StatementType::Select; }
    int getParameterCount() override { return 1; }
    std::string getParameterName(int) override { return ""; }
    std::vector<int> findParameterIndicesByName(const std::string&) override { return {}; }
    fr::ColumnType getParameterType(int) override { return fr::ColumnType::Varchar; }
    int getParameterSubtype(int) override { return 0; }
    int getParameterScale(int) override { return 0; }
    int getParameterSize(int) override { return 0; }

    int getAffectedRows() override { return 0; }

    fr::IDatabasePtr getDatabase() override { return nullptr; }
    fr::ITransactionPtr getTransaction() override { return nullptr; }
};

class CountingObserver : public Observer
{
public:
    int updates = 0;
    void update(Subject*) override { ++updates; }
};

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

} // namespace

// --- Minimal stubs required to link generator.cpp in isolation ---

MetadataItem::MetadataItem()
    : parentM(0), typeM(ntUnknown), propertiesLoadedM(lsNotLoaded),
      childrenLoadedM(lsNotLoaded), metadataIdM(-1)
{
}

MetadataItem::MetadataItem(NodeType type, MetadataItem* parent, const wxString& name, int id)
    : parentM(parent), typeM(type), identifierM(name),
      propertiesLoadedM(lsNotLoaded), childrenLoadedM(lsNotLoaded), metadataIdM(id)
{
}

MetadataItem::~MetadataItem() {}

wxString MetadataItem::getName_() const { return identifierM.get(); }
wxString MetadataItem::getQuotedName() const { return identifierM.getQuoted(); }
Identifier MetadataItem::getIdentifier() const { return identifierM; }
void MetadataItem::setName_(const wxString& name) { identifierM.setText(name); }
NodeType MetadataItem::getType() const { return typeM; }
void MetadataItem::setType(NodeType type) { typeM = type; }
int MetadataItem::getMetadataId() { return metadataIdM; }
void MetadataItem::setMetadataId(int id) { metadataIdM = id; }

const wxString MetadataItem::getTypeName() const { return ""; }
const wxString MetadataItem::getItemPath() const { return ""; }
const wxString MetadataItem::getPathId() const { return ""; }
const wxString MetadataItem::getId() const { return getName_(); }
wxString MetadataItem::getSqlSecurity() { return ""; }
wxString MetadataItem::getDropSqlStatement() const { return ""; }
MetadataItem* MetadataItem::getParent() const { return parentM; }
bool MetadataItem::isSystem() const { return false; }
void MetadataItem::acceptVisitor(MetadataItemVisitor*) {}

void MetadataItem::loadDescription() {}
void MetadataItem::saveDescription(const wxString&) {}
void MetadataItem::saveDescription(const wxString&, const wxString&) {}
wxString MetadataItem::getDescription() { return ""; }
bool MetadataItem::getDescription(wxString&) { return false; }

void MetadataItem::loadProperties() { propertiesLoadedM = lsLoaded; }
void MetadataItem::loadChildren() {}
void MetadataItem::lockChildren() {}
void MetadataItem::unlockChildren() {}
void MetadataItem::doSetChildrenLoaded(bool loaded) { childrenLoadedM = (loaded ? lsLoaded : lsNotLoaded); }
bool MetadataItem::childrenLoaded() const { return childrenLoadedM == lsLoaded; }
void MetadataItem::setChildrenLoaded(bool loaded) { childrenLoadedM = (loaded ? lsLoaded : lsNotLoaded); }
bool MetadataItem::propertiesLoaded() const { return propertiesLoadedM == lsLoaded; }
void MetadataItem::setPropertiesLoaded(bool loaded) { propertiesLoadedM = (loaded ? lsLoaded : lsNotLoaded); }
bool MetadataItem::getChildren(std::vector<MetadataItem*>&) { return false; }
void MetadataItem::ensurePropertiesLoaded()
{
    if (!propertiesLoaded())
        loadProperties();
}
void MetadataItem::ensureChildrenLoaded()
{
    if (!childrenLoaded())
        loadChildren();
}

void initializeLockCount(MetadataItem*, unsigned) {}
void initializeLockCount(MetadataItemPtr, unsigned) {}

void MetadataItem::lockSubject() { Subject::lockSubject(); }
void MetadataItem::unlockSubject() { Subject::unlockSubject(); }
void MetadataItem::invalidate()
{
    setChildrenLoaded(false);
    setPropertiesLoaded(false);
    notifyObservers();
}

DatabasePtr MetadataItem::getDatabase() const
{
    if (parentM)
        return parentM->getDatabase();
    return DatabasePtr();
}

fr::IDatabasePtr MetadataItem::getDALDatabase() const { return nullptr; }

Privilege::Privilege(MetadataItem* metadataItem, const wxString& grantee, int granteeType)
    : parentObjectM(metadataItem), granteeTypeM(granteeType), granteeM(grantee)
{
}

void Privilege::addPrivilege(char, const wxString&, bool, const wxString&) {}

void DatabaseODSVersion::load(const fr::DatabaseInfoData& infoData)
{
    odsMajorM = infoData.ods;
    odsMinorM = infoData.odsMinor;
    odsFB60OrHigher = checkVersionIsAtLeast(fr::ODSVersion::ODS_FB60_MAJOR, fr::ODSVersion::ODS_FB60_MINOR);
    odsFB50OrHigher = odsFB60OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB50_MAJOR, fr::ODSVersion::ODS_FB50_MINOR);
    odsFB40OrHigher = odsFB50OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB40_MAJOR, fr::ODSVersion::ODS_FB40_MINOR);
    odsFB30OrHigher = odsFB40OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB30_MAJOR, fr::ODSVersion::ODS_FB30_MINOR);
    odsFB25OrHigher = odsFB30OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB25_MAJOR, fr::ODSVersion::ODS_FB25_MINOR);
    odsFB21OrHigher = odsFB25OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB21_MAJOR, fr::ODSVersion::ODS_FB21_MINOR);
    odsFB20OrHigher = odsFB21OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB20_MAJOR, fr::ODSVersion::ODS_FB20_MINOR);
    odsFB15OrHigher = odsFB20OrHigher
        || checkVersionIsAtLeast(fr::ODSVersion::ODS_FB15_MAJOR, fr::ODSVersion::ODS_FB15_MINOR);
}

bool DatabaseODSVersion::checkVersionIsAtLeast(int major, int minor) const
{
    return odsMajorM > major || (odsMajorM == major && odsMinorM >= minor);
}

DatabaseAuthenticationMode::DatabaseAuthenticationMode() {}

Database::Database() : MetadataItem(ntDatabase, nullptr, "gen_test", 0)
{
    fr::DatabaseInfoData data;
    data.ods = gState.odsMajor;
    data.odsMinor = gState.odsMinor;
    databaseODSVersionM.load(data);
}

Database::~Database() {}
const DatabaseODSVersion& Database::getODSVersion() const { return databaseODSVersionM; }
MetadataLoader* Database::getMetadataLoader()
{
    static MetadataLoader* dummy = reinterpret_cast<MetadataLoader*>(0x1);
    return dummy;
}
wxMBConv* Database::getCharsetConverter() const { return &wxConvUTF8; }
wxArrayString Database::loadIdentifiers(const wxString&, ProgressIndicator*) { return wxArrayString(); }
ServerPtr Database::getServer() const { return ServerPtr(); }
DatabasePtr Database::getDatabase() const { return std::const_pointer_cast<Database>(shared_from_this()); }
const wxString Database::getTypeName() const { return "DATABASE"; }
const wxString Database::getId() const { return getName_(); }
wxString Database::getSqlSecurity() { return ""; }
void Database::acceptVisitor(MetadataItemVisitor*) {}
fr::IDatabasePtr Database::getDALDatabase() const { return nullptr; }
void Database::loadChildren() {}
void Database::lockChildren() {}
void Database::unlockChildren() {}
bool Database::getChildren(std::vector<MetadataItem*>&) { return false; }
void Database::loadProperties() { MetadataItem::loadProperties(); }

MetadataLoaderTransaction::MetadataLoaderTransaction(MetadataLoader*) {}
MetadataLoaderTransaction::~MetadataLoaderTransaction() {}

fr::IStatementPtr MetadataLoader::createStatement(const std::string& sql)
{
    gState.createStatementSqls.push_back(sql);
    return std::make_shared<FakeGeneratorStatement>(sql);
}

fr::IStatementPtr& MetadataLoader::getStatement(const std::string& sql)
{
    auto& slot = gState.cachedStatements[sql];
    if (!slot)
        slot = std::make_shared<FakeGeneratorStatement>(sql);
    return slot;
}

wxString std2wxIdentifier(const std::string& str, wxMBConv* conv)
{
    wxString s(str.c_str(), conv ? *conv : wxConvUTF8);
    return s.Strip(wxString::trailing);
}

std::string wx2std(const wxString& input, wxMBConv* conv)
{
    if (input.empty())
        return "";
    wxCharBuffer buf = input.mb_str(conv ? *conv : wxConvUTF8);
    return buf.data() ? std::string(buf.data()) : std::string();
}

bool Config::getValue(const wxString&, bool&) { return false; }
bool Config::getValue(const wxString&, int&) { return false; }
Config::Config() {}
Config::~Config() {}
wxFileName Config::getConfigFileName() const { return wxFileName(); }
bool Config::keyExists(const wxString&) const { return false; }
bool Config::getValue(const wxString&, wxString&) { return false; }
bool Config::setValue(const wxString&, const wxString&) { return false; }
void Config::lockedChanged(bool) {}
FRConfig& config()
{
    static FRConfig c;
    return c;
}
wxFileName FRConfig::getConfigFileName() const { return wxFileName(); }
ConfigCache::ConfigCache(Config&) {}
void ConfigCache::ensureCacheValid() {}
void ConfigCache::update(Subject*) {}
void ConfigCache::loadFromConfig() {}

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxBase.\n";
        return 1;
    }

    bool ok = true;
    std::cout << "Running Generator & Generators tests (PR #794)...\n";

    // Test 1: Case-sensitive / quoted generator name in Generator::loadProperties()
    // Must quote GEN_ID("my_seq", 0) while binding unquoted "my_seq" to RDB$GENERATOR_NAME = ?
    {
        gState = TestGenState{};
        gState.rows = {
            {"my_seq", 100, -2, 98}
        };

        DatabasePtr db(new Database());
        Generator gen(db, "my_seq");

        wxString ddl = gen.getSource();
        ok = check(gen.getValue() == 98,
            "Quoted generator current value loaded via GEN_ID(\"my_seq\", 0)") && ok;
        ok = check(!gState.createStatementSqls.empty()
            && gState.createStatementSqls[0] == "select gen_id(\"my_seq\", 0) from rdb$database",
            "GEN_ID dynamic SQL uses quoted identifier \"my_seq\"") && ok;
        ok = check(gState.boundParam0Strings.size() == 1
            && gState.boundParam0Strings[0] == "my_seq",
            "RDB$GENERATORS parameter binding uses unquoted identifier my_seq") && ok;
        ok = check(ddl == "SEQUENCE \"my_seq\" START WITH 100 INCREMENT BY -2",
            "Quoted generator DDL includes START WITH 100 and INCREMENT BY -2") && ok;
    }

    // Test 2: NULL handling in RDB$GENERATORS + independent START WITH / INCREMENT BY
    {
        gState = TestGenState{};
        gState.rows = {
            {"LEGACY_NULL_GEN", std::nullopt, std::nullopt, 5},
            {"DEFAULT_GEN", 0, 1, 0},
            {"INC_ONLY_GEN", 0, 5, 10},
            {"START_ONLY_GEN", 1000, 1, 1000}
        };

        DatabasePtr db(new Database());
        GeneratorsPtr gens(new Generators(db));
        gens->load(nullptr);

        ok = check(gState.rdbGeneratorsExecutions == 1 && gState.genIdExecutions == 0,
            "Generators::load() fetches all sequence metadata in 1 query without querying GEN_ID") && ok;

        GeneratorPtr gNull = gens->findByName("LEGACY_NULL_GEN");
        GeneratorPtr gDef = gens->findByName("DEFAULT_GEN");
        GeneratorPtr gInc = gens->findByName("INC_ONLY_GEN");
        GeneratorPtr gStart = gens->findByName("START_ONLY_GEN");

        ok = check(gNull != nullptr && gNull->getSource() == "SEQUENCE LEGACY_NULL_GEN",
            "NULL initial/increment columns do NOT emit INCREMENT BY 0") && ok;
        ok = check(gDef != nullptr && gDef->getSource() == "SEQUENCE DEFAULT_GEN",
            "Default (0, 1) sequence omits START WITH and INCREMENT BY") && ok;
        ok = check(gInc != nullptr && gInc->getSource() == "SEQUENCE INC_ONLY_GEN INCREMENT BY 5",
            "Sequence with START WITH 0 and INCREMENT BY 5 emits INCREMENT BY 5 independently") && ok;
        ok = check(gStart != nullptr && gStart->getSource() == "SEQUENCE START_ONLY_GEN START WITH 1000",
            "Sequence with START WITH 1000 and INCREMENT BY 1 omits INCREMENT BY") && ok;
        ok = check(gState.rdbGeneratorsExecutions == 1,
            "Calling getSource() after Generators::load() reuses batch-loaded metadata without re-querying RDB$GENERATORS") && ok;
    }

    // Test 3: Selective value refresh, observer notifications, loadValue(), and invalidate()
    {
        gState = TestGenState{};
        gState.rows = {
            {"SEQ_LOADED", 0, 1, 10},
            {"SEQ_LAZY", 0, 1, 20}
        };

        DatabasePtr db(new Database());
        GeneratorsPtr gens(new Generators(db));
        gens->load(nullptr);

        GeneratorPtr seqLoaded = gens->findByName("SEQ_LOADED");
        GeneratorPtr seqLazy = gens->findByName("SEQ_LAZY");

        // Load value only on SEQ_LOADED via single-roundtrip loadValue()
        seqLoaded->loadValue();
        ok = check(seqLoaded->propertiesLoaded() && seqLoaded->getValue() == 10,
            "seqLoaded->loadValue() loads value 10") && ok;
        ok = check(!seqLazy->propertiesLoaded(),
            "seqLazy remains unloaded") && ok;
        ok = check(gState.rdbGeneratorsExecutions == 1 && gState.genIdExecutions == 1,
            "loadValue() executes only GEN_ID without extra RDB$GENERATORS query") && ok;

        CountingObserver obsLoaded, obsLazy;
        seqLoaded->attachObserver(&obsLoaded, false);
        seqLazy->attachObserver(&obsLazy, false);

        // Advance values on server and refresh Generators collection
        gState.rows[0].currentValue = 42;
        gState.rows[1].currentValue = 99;
        gens->load(nullptr);

        ok = check(seqLoaded->getValue() == 42 && gState.genIdExecutions == 2,
            "Refreshing Generators reloads GEN_ID only for previously loaded sequence") && ok;
        ok = check(!seqLazy->propertiesLoaded(),
            "Refreshing Generators keeps unloaded sequence lazy") && ok;
        ok = check(obsLoaded.updates == 1 && obsLazy.updates == 0,
            "Refreshing Generators notifies observers of modified sequence") && ok;

        // Simulate ALTER SEQUENCE invalidating seqLoaded
        gState.rows[0].incrementValue = 10;
        seqLoaded->invalidate();
        ok = check(seqLoaded->getSource() == "SEQUENCE SEQ_LOADED INCREMENT BY 10"
            && gState.rdbGeneratorsExecutions == 3,
            "invalidate() forces reload of RDB$GENERATORS metadata on next access") && ok;
    }

    // Test 6: MetadataCollection<T> O(1) findByName, O(N) setItems, sorted insert/remove/clear (Tier 2 #8)
    {
        DatabasePtr db(new Database());
        GeneratorsPtr gens(new Generators(db));

        wxArrayString initialNames;
        constexpr int kItemCount = 3000;
        for (int i = 0; i < kItemCount; ++i)
            initialNames.Add(wxString::Format("GEN_%05d", i));
        gens->setItems(initialNames);

        GeneratorPtr firstPtr = gens->findByName("GEN_00000");
        GeneratorPtr midPtr = gens->findByName("GEN_01500");
        GeneratorPtr lastPtr = gens->findByName("GEN_02999");
        ok = check(firstPtr != nullptr && midPtr != nullptr && lastPtr != nullptr
            && gens->findByName("GEN_MISSING") == nullptr,
            "MetadataCollection O(1) findByName resolves present and missing items") && ok;

        // Trailing spaces in lookup match Identifier::equals() right-trim semantics
        ok = check(gens->findByName("GEN_01500   ") == midPtr,
            "MetadataCollection findByName matches trailing-space padded identifiers") && ok;

        // Refresh preserving existing shared_ptr instances
        wxArrayString refreshedNames;
        refreshedNames.Add("GEN_00000");
        refreshedNames.Add("GEN_01500");
        refreshedNames.Add("GEN_NEW");
        gens->setItems(refreshedNames);
        ok = check(gens->findByName("GEN_00000") == firstPtr
            && gens->findByName("GEN_01500") == midPtr
            && gens->findByName("GEN_02999") == nullptr
            && gens->findByName("GEN_NEW") != nullptr,
            "MetadataCollection setItems preserves existing items and drops removed ones") && ok;

        // Binary-search insert keeps items sorted and indexed
        GeneratorPtr inserted = gens->insert("GEN_00500");
        ok = check(gens->findByName("GEN_00500") == inserted,
            "MetadataCollection insert updates O(1) name index") && ok;
        std::vector<MetadataItem*> ordered;
        gens->getChildren(ordered);
        ok = check(ordered.size() == 4
            && ordered[0]->getName_() == "GEN_00000"
            && ordered[1]->getName_() == "GEN_00500"
            && ordered[2]->getName_() == "GEN_01500"
            && ordered[3]->getName_() == "GEN_NEW",
            "MetadataCollection insert maintains alphabetical order") && ok;

        // Remove and clear keep index consistent
        gens->remove(inserted.get());
        ok = check(gens->findByName("GEN_00500") == nullptr,
            "MetadataCollection remove evicts item from O(1) name index") && ok;
        gens->clear();
        ok = check(gens->empty() && gens->findByName("GEN_00000") == nullptr,
            "MetadataCollection clear empties O(1) name index") && ok;
    }

    std::cout << (ok ? "All Generator tests PASSED.\n"
                     : "Some Generator tests FAILED.\n");
    return ok ? 0 : 1;
}
