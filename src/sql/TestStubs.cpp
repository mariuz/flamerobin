/*
  Copyright (c) 2026 The FlameRobin Development Team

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

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "metadata/database.h"
#include "metadata/relation.h"
#include "metadata/procedure.h"
#include "metadata/table.h"
#include "metadata/view.h"
#include "metadata/trigger.h"
#include "metadata/MetadataItemDescriptionVisitor.h"
#include "metadata/constraints.h"
#include "metadata/package.h"
#include "metadata/column.h"
#include "metadata/parameter.h"
#include "metadata/generator.h"
#include "metadata/domain.h"
#include "metadata/exception.h"
#include "metadata/function.h"
#include "metadata/role.h"
#include "engine/MetadataLoader.h"
#include "config/Config.h"

// --- MetadataItem Stubs ---
MetadataItem::MetadataItem() : parentM(0), typeM(ntUnknown), propertiesLoadedM(lsNotLoaded), childrenLoadedM(lsNotLoaded), metadataIdM(-1) {}
MetadataItem::MetadataItem(NodeType type, MetadataItem* parent, const wxString& name, int id) 
    : parentM(parent), typeM(type), identifierM(name), propertiesLoadedM(lsNotLoaded), childrenLoadedM(lsNotLoaded), metadataIdM(id) {}
MetadataItem::~MetadataItem() {}

wxString MetadataItem::getName_() const { return identifierM.get(); }
wxString MetadataItem::getQuotedName() const { return identifierM.getQuoted(); }
Identifier MetadataItem::getIdentifier() const { return identifierM; }
void MetadataItem::setName_(const wxString& name)
{
    identifierM.setText(name);
    notifyObservers();
}
NodeType MetadataItem::getType() const { return typeM; }
void MetadataItem::setType(NodeType type) { typeM = type; }
int MetadataItem::getMetadataId() { return metadataIdM; }
void MetadataItem::setMetadataId(int id) { metadataIdM = id; }

const wxString MetadataItem::getTypeName() const { return ""; }
const wxString MetadataItem::getItemPath() const { return ""; }
const wxString MetadataItem::getPathId() const { return ""; }
const wxString MetadataItem::getId() const { return getName_(); }
wxString MetadataItem::getSqlSecurity() { return ""; }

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
bool MetadataItem::getChildren(std::vector<MetadataItem *>&) { return false; }
void MetadataItem::ensureChildrenLoaded() {}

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

DatabasePtr MetadataItem::getDatabase() const { return DatabasePtr(); }
fr::IDatabasePtr MetadataItem::getDALDatabase() const { return fr::IDatabasePtr(); }
wxString MetadataItem::getDropSqlStatement() const { return ""; }
MetadataItem* MetadataItem::getParent() const { return parentM; }
void MetadataItem::setParent(MetadataItem* parent) { parentM = parent; }

bool MetadataItem::isSystem() const { return false; }
void MetadataItem::acceptVisitor(MetadataItemVisitor*) {}

// --- MetadataItemVisitor Stubs ---
MetadataItemVisitor::MetadataItemVisitor() {}
MetadataItemVisitor::~MetadataItemVisitor() {}
void MetadataItemVisitor::visitCharacterSet(CharacterSet&) {}
void MetadataItemVisitor::visitCharacterSets(CharacterSets&) {}
void MetadataItemVisitor::visitCollation(Collation&) {}
void MetadataItemVisitor::visitSysCollations(SysCollations&) {}
void MetadataItemVisitor::visitCollations(Collations&) {}
void MetadataItemVisitor::visitColumn(Column&) {}
void MetadataItemVisitor::visitDatabase(Database&) {}
void MetadataItemVisitor::visitDBTrigger(DBTrigger&) {}
void MetadataItemVisitor::visitDBTriggers(DBTriggers&) {}
void MetadataItemVisitor::visitDDLTrigger(DDLTrigger&) {}
void MetadataItemVisitor::visitDDLTriggers(DDLTriggers&) {}
void MetadataItemVisitor::visitDMLTrigger(DMLTrigger&) {}
void MetadataItemVisitor::visitDMLTriggers(DMLTriggers&) {}
void MetadataItemVisitor::visitDomain(Domain&) {}
void MetadataItemVisitor::visitDomains(Domains&) {}
void MetadataItemVisitor::visitException(Exception&) {}
void MetadataItemVisitor::visitExceptions(Exceptions&) {}
void MetadataItemVisitor::visitForeignKey(ForeignKey&) {}
void MetadataItemVisitor::visitFunctionSQL(FunctionSQL&) {}
void MetadataItemVisitor::visitFunctionSQLs(FunctionSQLs&) {}
void MetadataItemVisitor::visitGenerator(Generator&) {}
void MetadataItemVisitor::visitGenerators(Generators&) {}
void MetadataItemVisitor::visitGTTable(GTTable&) {}
void MetadataItemVisitor::visitGTTables(GTTables&) {}
void MetadataItemVisitor::visitIndex(Index&) {}
void MetadataItemVisitor::visitIndices(Indices&) {}
void MetadataItemVisitor::visitMetadataItem(MetadataItem&) {}
void MetadataItemVisitor::visitMethod(Method&) {}
void MetadataItemVisitor::visitParameter(Parameter&) {}
void MetadataItemVisitor::visitPrimaryKeyConstraint(PrimaryKeyConstraint&) {}
void MetadataItemVisitor::visitPackage(Package&) {}
void MetadataItemVisitor::visitPackages(Packages&) {}
void MetadataItemVisitor::visitProcedure(Procedure&) {}
void MetadataItemVisitor::visitProcedures(Procedures&) {}
void MetadataItemVisitor::visitPublication(Publication&) {}
void MetadataItemVisitor::visitPublications(Publications&) {}
void MetadataItemVisitor::visitRelation(Relation&) {}
void MetadataItemVisitor::visitReplication(Replication&) {}
void MetadataItemVisitor::visitRole(Role&) {}
void MetadataItemVisitor::visitRoles(Roles&) {}
void MetadataItemVisitor::visitRoot(Root&) {}
void MetadataItemVisitor::visitServer(Server&) {}
void MetadataItemVisitor::visitSysIndices(SysIndices&) {}
void MetadataItemVisitor::visitUsrIndices(UsrIndices&) {}
void MetadataItemVisitor::visitSysDomains(SysDomains&) {}
void MetadataItemVisitor::visitSysPackages(SysPackages&) {}
void MetadataItemVisitor::visitSysRoles(SysRoles&) {}
void MetadataItemVisitor::visitSysTable(SysTable&) {}
void MetadataItemVisitor::visitSysTables(SysTables&) {}
void MetadataItemVisitor::visitTable(Table&) {}
void MetadataItemVisitor::visitTables(Tables&) {}
void MetadataItemVisitor::visitTrigger(Trigger&) {}
void MetadataItemVisitor::visitTriggers(Triggers&) {}
void MetadataItemVisitor::visitUDF(UDF&) {}
void MetadataItemVisitor::visitUDFs(UDFs&) {}
void MetadataItemVisitor::visitUser(User&) {}
void MetadataItemVisitor::visitUsers(Users&) {}
void MetadataItemVisitor::visitUniqueConstraint(UniqueConstraint&) {}
void MetadataItemVisitor::visitView(View&) {}
void MetadataItemVisitor::visitViews(Views&) {}
void MetadataItemVisitor::visitSchema(Schema&) {}
void MetadataItemVisitor::visitSchemas(Schemas&) {}

// --- Relation Stubs ---
Relation::Relation(NodeType type, DatabasePtr database, const wxString& name) 
    : MetadataItem(type, (MetadataItem*)database.get(), name, 0) {}
ColumnPtr Relation::findColumn(const wxString&) const { return ColumnPtr(); }
void Relation::loadProperties() {}
void Relation::loadChildren() {}
void Relation::lockChildren() {}
void Relation::unlockChildren() {}
void Relation::setExternalFilePath(const wxString&) {}
void Relation::setExternalFormat(int) {}
void Relation::setSource(const wxString&) {}
wxString Relation::getSqlSecurity() { return ""; }
int Relation::getExternalFormat() { return 0; }
bool Relation::getChildren(std::vector<MetadataItem *>&) { return false; }

// --- Table Stubs ---
Table::Table(DatabasePtr database, const wxString& name) 
    : Relation(ntTable, database, name) {}
std::vector<ForeignKey>* Table::getForeignKeys() { return nullptr; }
const wxString Table::getTypeName() const { return ""; }
void Table::acceptVisitor(MetadataItemVisitor*) {}
void Table::loadChildren() {}
void Table::setExternalFilePath(const wxString&) {}

// --- GTTable & SysTable Stubs ---
GTTable::GTTable(DatabasePtr database, const wxString& name)
    : Table(database, name) { setType(ntGTT); }
void GTTable::acceptVisitor(MetadataItemVisitor*) {}

SysTable::SysTable(DatabasePtr database, const wxString& name)
    : Table(database, name) { setType(ntSysTable); }
bool SysTable::isSystem() const { return true; }
void SysTable::acceptVisitor(MetadataItemVisitor*) {}

// --- View Stubs ---
View::View(DatabasePtr database, const wxString& name) 
    : Relation(ntView, database, name) {}
const wxString View::getTypeName() const { return ""; }
void View::acceptVisitor(MetadataItemVisitor*) {}
void View::setSource(const wxString&) {}

// --- Procedure Stubs ---
Procedure::Procedure(DatabasePtr database, const wxString& name) 
    : MetadataItem(ntProcedure, (MetadataItem*)database.get(), name, 0) {}
Procedure::Procedure(MetadataItem* parent, const wxString& name) 
    : MetadataItem(ntProcedure, parent, name, 0) {}
ParameterPtr Procedure::findParameter(const wxString& name) const
{
    for (ParameterPtrs::const_iterator it = parametersM.begin();
        it != parametersM.end(); ++it)
    {
        if ((*it)->getName_() == name)
            return *it;
    }
    return ParameterPtr();
}
void Procedure::setParameters(const ParameterPtrs& parameters)
{
    parametersM = parameters;
    setChildrenLoaded(true);
}
ParameterPtrs::iterator Procedure::begin() { return parametersM.begin(); }
ParameterPtrs::iterator Procedure::end() { return parametersM.end(); }
ParameterPtrs::const_iterator Procedure::begin() const { return parametersM.begin(); }
ParameterPtrs::const_iterator Procedure::end() const { return parametersM.end(); }
const wxString Procedure::getTypeName() const { return ""; }
void Procedure::acceptVisitor(MetadataItemVisitor*) {}
void Procedure::loadChildren() {}
void Procedure::lockChildren() {}
void Procedure::unlockChildren() {}
bool Procedure::getChildren(std::vector<MetadataItem *>&) { return false; }
wxString Procedure::getQuotedName() const
{
    if (!getParent() || getParent()->getType() == ntDatabase)
        return getIdentifier().getQuoted();
    return getParent()->getQuotedName() + '.' + getIdentifier().getQuoted();
}
wxString Procedure::getSqlSecurity() { return ""; }

Generator::Generator(DatabasePtr database, const wxString& name)
    : MetadataItem(ntGenerator, (MetadataItem*)database.get(), name, 0), initialValueM(0), incrementalValueM(0) {}
void Generator::invalidate() { MetadataItem::invalidate(); }
void Generator::loadValue() {}
void Generator::loadProperties() {}
const wxString Generator::getTypeName() const { return "SEQUENCE"; }
void Generator::acceptVisitor(MetadataItemVisitor*) {}

Domain::Domain(DatabasePtr database, const wxString& name)
    : MetadataItem(ntDomain, (MetadataItem*)database.get(), name, 0) {}
void Domain::loadProperties() {}
const wxString Domain::getTypeName() const { return "DOMAIN"; }
bool Domain::isSystem() const { return false; }
void Domain::acceptVisitor(MetadataItemVisitor*) {}

Exception::Exception(DatabasePtr database, const wxString& name)
    : MetadataItem(ntException, (MetadataItem*)database.get(), name, 0) {}
void Exception::loadProperties() {}
const wxString Exception::getTypeName() const { return "EXCEPTION"; }
void Exception::acceptVisitor(MetadataItemVisitor*) {}

Package::Package(DatabasePtr database, const wxString& name)
    : MetadataItem(ntPackage, (MetadataItem*)database.get(), name, 0) {}
void Package::loadChildren() {}
void Package::lockChildren() {}
void Package::unlockChildren() {}
bool Package::getChildren(std::vector<MetadataItem*>& temp)
{
    if (functionsM.empty() && proceduresM.empty())
        return false;
    std::transform(functionsM.begin(), functionsM.end(),
        std::back_inserter(temp), std::mem_fn(&FunctionSQLPtr::get));
    std::transform(proceduresM.begin(), proceduresM.end(),
        std::back_inserter(temp), std::mem_fn(&ProcedurePtr::get));
    return true;
}
FunctionSQLPtr Package::findFunctionSQL(const wxString& name) const
{
    for (FunctionSQLPtrs::const_iterator it = functionsM.begin();
        it != functionsM.end(); ++it)
    {
        if ((*it)->getName_() == name)
            return *it;
    }
    return FunctionSQLPtr();
}
ProcedurePtr Package::findProcedure(const wxString& name) const
{
    for (ProcedurePtrs::const_iterator it = proceduresM.begin();
        it != proceduresM.end(); ++it)
    {
        if ((*it)->getName_() == name)
            return *it;
    }
    return ProcedurePtr();
}
size_t Package::getMethodCount() const
{
    return functionsM.size() + proceduresM.size();
}
void Package::setMethods(const FunctionSQLPtrs& functions,
    const ProcedurePtrs& procedures)
{
    functionsM = functions;
    proceduresM = procedures;
    setChildrenLoaded(true);
}
wxString Package::getSqlSecurity() { return ""; }
const wxString Package::getTypeName() const { return "PACKAGE"; }
void Package::acceptVisitor(MetadataItemVisitor*) {}

Packages::Packages(DatabasePtr database)
    : MetadataCollection<Package>(ntPackages, database, _("Packages")) {}
void Packages::acceptVisitor(MetadataItemVisitor*) {}
void Packages::load(ProgressIndicator*) {}
void Packages::loadChildren() {}
const wxString Packages::getTypeName() const { return "PACKAGE_COLLECTION"; }

SysPackages::SysPackages(DatabasePtr database)
    : MetadataCollection<Package>(ntSysPackages, database, _("System Packages")) {}
void SysPackages::acceptVisitor(MetadataItemVisitor*) {}
void SysPackages::load(ProgressIndicator*) {}
void SysPackages::loadChildren() {}
const wxString SysPackages::getTypeName() const { return "SYSPACKAGE_COLLECTION"; }

Function::Function(DatabasePtr database, const wxString& name)
    : MetadataItem(ntFunctionSQL, (MetadataItem*)database.get(), name, 0) {}
Function::Function(MetadataItem* parent, const wxString& name)
    : MetadataItem(ntFunctionSQL, parent, name, 0) {}
void Function::loadChildren() {}
void Function::lockChildren() {}
void Function::unlockChildren() {}
bool Function::getChildren(std::vector<MetadataItem*>&) { return false; }
wxString Function::getSqlSecurity() { return ""; }
wxString Function::getDefinition() { return ""; }
void Function::checkDependentFunction() {}
const wxString Function::getTypeName() const { return "FUNCTION"; }
void Function::acceptVisitor(MetadataItemVisitor*) {}

FunctionSQL::FunctionSQL(DatabasePtr database, const wxString& name)
    : Function(database, name) {}
FunctionSQL::FunctionSQL(MetadataItem* parent, const wxString& name)
    : Function(parent, name) {}
void FunctionSQL::loadProperties() {}
void FunctionSQL::acceptVisitor(MetadataItemVisitor*) {}
wxString FunctionSQL::getQuotedName() const { return getIdentifier().getQuoted(); }
const wxString FunctionSQL::getTypeName() const { return "FUNCTION"; }
wxString FunctionSQL::getDefinition() { return ""; }
wxString FunctionSQL::getSource() { return ""; }

Role::Role(DatabasePtr database, const wxString& name)
    : MetadataItem(ntRole, (MetadataItem*)database.get(), name, 0) {}
const wxString Role::getTypeName() const { return "ROLE"; }
void Role::acceptVisitor(MetadataItemVisitor*) {}

// --- Trigger Stubs ---
Trigger::Trigger(NodeType type, DatabasePtr database, const wxString& name)
    : MetadataItem(type, database.get(), name) {}
const wxString Trigger::getTypeName() const { return ""; }
void Trigger::acceptVisitor(MetadataItemVisitor*) {}
void Trigger::loadProperties() {}
wxString Trigger::getSqlSecurity() { return ""; }
bool Trigger::isDMLTrigger() { return getType() == ntDMLTrigger; }
wxString Trigger::getRelationName() { return relationNameM; }

DMLTrigger::DMLTrigger(DatabasePtr database, const wxString& name) 
    : Trigger(ntDMLTrigger, database, name) {}
void DMLTrigger::acceptVisitor(MetadataItemVisitor*) {}

DDLTrigger::DDLTrigger(DatabasePtr database, const wxString& name) 
    : Trigger(ntDDLTrigger, database, name) {}
void DDLTrigger::acceptVisitor(MetadataItemVisitor*) {}

DBTrigger::DBTrigger(DatabasePtr database, const wxString& name) 
    : Trigger(ntDBTrigger, database, name) {}
void DBTrigger::acceptVisitor(MetadataItemVisitor*) {}

DMLTriggers::DMLTriggers(DatabasePtr database)
    : MetadataCollection<DMLTrigger>(ntDMLTriggers, database, _("Triggers")) {}
void DMLTriggers::acceptVisitor(MetadataItemVisitor*) {}
void DMLTriggers::load(ProgressIndicator*) {}
void DMLTriggers::loadChildren() {}
const wxString DMLTriggers::getTypeName() const { return "TRIGGER_COLLECTION"; }

DBTriggers::DBTriggers(DatabasePtr database)
    : MetadataCollection<DBTrigger>(ntDBTriggers, database, _("Database Triggers")) {}
void DBTriggers::acceptVisitor(MetadataItemVisitor*) {}
void DBTriggers::load(ProgressIndicator*) {}
void DBTriggers::loadChildren() {}
const wxString DBTriggers::getTypeName() const { return "TRIGGER_COLLECTION"; }

DDLTriggers::DDLTriggers(DatabasePtr database)
    : MetadataCollection<DDLTrigger>(ntDDLTriggers, database, _("DDL Triggers")) {}
void DDLTriggers::acceptVisitor(MetadataItemVisitor*) {}
void DDLTriggers::load(ProgressIndicator*) {}
void DDLTriggers::loadChildren() {}
const wxString DDLTriggers::getTypeName() const { return "TRIGGER_COLLECTION"; }

Tables::Tables(DatabasePtr database)
    : MetadataCollection<Table>(ntTables, database, _("Tables")) {}
void Tables::acceptVisitor(MetadataItemVisitor*) {}
void Tables::load(ProgressIndicator*) {}
void Tables::loadChildren() {}
const wxString Tables::getTypeName() const { return "TABLE_COLLECTION"; }

// --- Database Stubs ---
void DatabaseODSVersion::load(const fr::DatabaseInfoData& infoData)
{
    if (odsMajorM != infoData.ods || odsMinorM != infoData.odsMinor)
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
}

bool DatabaseODSVersion::checkVersionIsAtLeast(int major, int minor) const
{
    return odsMajorM > major || (odsMajorM == major && odsMinorM >= minor);
}

const DatabaseODSVersion& Database::getODSVersion() const
{
    return databaseODSVersionM;
}

DatabaseAuthenticationMode::DatabaseAuthenticationMode() {}
Database::Database() : MetadataItem(ntDatabase, nullptr, "", 0) {}
Database::~Database() {}
MetadataLoader* Database::getMetadataLoader() { return nullptr; }
wxMBConv* Database::getCharsetConverter() const { return nullptr; }
wxArrayString Database::loadIdentifiers(const wxString&, ProgressIndicator*) { return wxArrayString(); }
int Database::getSqlDialect() const { return 3; }
MetadataItem* Database::findByNameAndType(NodeType nt, const wxString& name)
{
    if (nt == ntPackage && packagesM)
        return packagesM->findByName(name).get();
    if (nt == ntSysPackage && sysPackagesM)
        return sysPackagesM->findByName(name).get();
    if (nt == ntProcedure && proceduresM)
        return proceduresM->findByName(name).get();
    if (nt == ntTable && tablesM)
        return tablesM->findByName(name).get();
    if (nt == ntTrigger)
    {
        if (DMLtriggersM)
        {
            if (MetadataItem* item = DMLtriggersM->findByName(name).get())
                return item;
        }
        if (DBTriggersM)
        {
            if (MetadataItem* item = DBTriggersM->findByName(name).get())
                return item;
        }
        if (DDLTriggersM)
            return DDLTriggersM->findByName(name).get();
    }
    if (nt == ntDMLTrigger && DMLtriggersM)
        return DMLtriggersM->findByName(name).get();
    if (nt == ntDBTrigger && DBTriggersM)
        return DBTriggersM->findByName(name).get();
    if (nt == ntDDLTrigger && DDLTriggersM)
        return DDLTriggersM->findByName(name).get();
    return nullptr;
}

MetadataItem* Database::findByName(const wxString& name)
{
    for (int n = (int)ntTable; n < (int)ntLastType; n++)
    {
        MetadataItem* m = findByNameAndType((NodeType)n, name);
        if (m)
            return m;
    }

    bool inQuotes = false;
    size_t dotPos = wxString::npos;
    for (size_t i = 0; i < name.length(); ++i)
    {
        if (name[i] == '"')
            inQuotes = !inQuotes;
        else if (name[i] == '.' && !inQuotes)
        {
            dotPos = i;
            break;
        }
    }
    if (dotPos != wxString::npos && dotPos > 0 && dotPos + 1 < name.length())
    {
        Identifier pkgId;
        pkgId.setFromSql(name.Left(dotPos).Strip(wxString::both));
        Identifier memberId;
        memberId.setFromSql(name.Mid(dotPos + 1).Strip(wxString::both));

        Package* pkg = dynamic_cast<Package*>(
            findByNameAndType(ntPackage, pkgId.get()));
        if (!pkg)
        {
            pkg = dynamic_cast<Package*>(
                findByNameAndType(ntSysPackage, pkgId.get()));
        }
        if (pkg)
        {
            if (pkg->getMethodCount() == 0)
                pkg->ensureChildrenLoaded();
            if (FunctionSQLPtr fn = pkg->findFunctionSQL(memberId.get()))
                return fn.get();
            if (ProcedurePtr pr = pkg->findProcedure(memberId.get()))
                return pr.get();
        }
    }
    return nullptr;
}

PackagesPtr Database::getPackages()
{
    if (!packagesM)
        packagesM.reset(new Packages(getDatabase()));
    return packagesM;
}

SysPackagesPtr Database::getSysPackages()
{
    if (!sysPackagesM)
        sysPackagesM.reset(new SysPackages(getDatabase()));
    return sysPackagesM;
}

DMLTriggersPtr Database::getDMLTriggers()
{
    if (!DMLtriggersM)
        DMLtriggersM.reset(new DMLTriggers(getDatabase()));
    return DMLtriggersM;
}

DBTriggersPtr Database::getDBTriggers()
{
    if (!DBTriggersM)
        DBTriggersM.reset(new DBTriggers(getDatabase()));
    return DBTriggersM;
}

DDLTriggersPtr Database::getDDLTriggers()
{
    if (!DDLTriggersM)
        DDLTriggersM.reset(new DDLTriggers(getDatabase()));
    return DDLTriggersM;
}

TablesPtr Database::getTables()
{
    if (!tablesM)
        tablesM.reset(new Tables(getDatabase()));
    return tablesM;
}
Relation* Database::findRelation(const Identifier& name)
{
    if (tablesM)
    {
        if (TablePtr t = tablesM->findByName(name.get()))
            return t.get();
    }
    return nullptr;
}
CharacterSetPtr Database::getCharsetById(int) { return CharacterSetPtr(); }
DatabasePtr Database::getDatabase() const { return std::const_pointer_cast<Database>(shared_from_this()); }
const wxString Database::getTypeName() const { return ""; }
const wxString Database::getId() const { return getName_(); }
wxString Database::getSqlSecurity() { return ""; }
void Database::acceptVisitor(MetadataItemVisitor*) {}
fr::IDatabasePtr Database::getDALDatabase() const { return fr::IDatabasePtr(); }
void Database::loadChildren() {}
void Database::lockChildren() {}
void Database::unlockChildren() {}
bool Database::getChildren(std::vector<MetadataItem *>&) { return false; }
void Database::loadProperties() { MetadataItem::loadProperties(); }

wxString Database::getClientLibrary() const
{
    if (!clientLibraryM.IsEmpty())
        return clientLibraryM;
#if defined(_WIN64)
    return config().get("x64LibraryFile", wxString(""));
#else
    return config().get("x86LibraryFile", wxString(""));
#endif
}

void Database::setClientLibrary(const wxString& value)
{
    clientLibraryM = value;
}

wxString Database::getEnvironmentProfile() const
{
    return environmentProfileM;
}

void Database::setEnvironmentProfile(const wxString& profile)
{
    environmentProfileM = profile.Lower();
    notifyObservers();
}

bool Database::isDevelopmentEnvironment() const
{
    return getEnvironmentProfile() == "development";
}

bool Database::isProductionEnvironment() const
{
    return getEnvironmentProfile() == "production";
}

bool Database::isStagingEnvironment() const
{
    return getEnvironmentProfile() == "staging";
}

wxString Database::getEnvironmentSuffix() const
{
    if (isProductionEnvironment())
        return wxString(" [PROD]");
    if (isStagingEnvironment())
        return wxString(" [STAGING]");
    return wxEmptyString;
}

wxString Database::extractNameFromConnectionString(const wxString& path)
{
    wxString name = path;
    wxString::size_type p = name.find_last_of("/\\:");
    if (p != wxString::npos)
        name.erase(0, p + 1);
    p = name.find_last_of(".");
    if (p != wxString::npos)
    {
        wxString ext = name.substr(p).Lower();
        if (ext == ".fdb" || ext == ".gdb" || ext == ".ib")
            name.erase(p);
    }
    return name;
}

// --- MetadataLoader Stubs ---
MetadataLoaderTransaction::MetadataLoaderTransaction(MetadataLoader*) {}
MetadataLoaderTransaction::~MetadataLoaderTransaction() {}
fr::IStatementPtr& MetadataLoader::getStatement(const std::string&) 
{ 
    static fr::IStatementPtr dummy;
    return dummy;
}

// --- Visitor Stubs ---
LoadDescriptionVisitor::LoadDescriptionVisitor() : MetadataItemVisitor() {}
bool LoadDescriptionVisitor::descriptionAvailable() const { return false; }
wxString LoadDescriptionVisitor::getDescription() const { return ""; }

void LoadDescriptionVisitor::visitCharcterSet(CharacterSet&) {}
void LoadDescriptionVisitor::visitCollation(Collation&) {}
void LoadDescriptionVisitor::visitColumn(Column&) {}
void LoadDescriptionVisitor::visitDomain(Domain&) {}
void LoadDescriptionVisitor::visitException(Exception&) {}
void LoadDescriptionVisitor::visitFunctionSQL(FunctionSQL&) {}
void LoadDescriptionVisitor::visitUDF(UDF&) {}
void LoadDescriptionVisitor::visitGenerator(Generator&) {}
void LoadDescriptionVisitor::visitIndex(Index&) {}
void LoadDescriptionVisitor::visitParameter(Parameter&) {}
void LoadDescriptionVisitor::visitPackage(Package&) {}
void LoadDescriptionVisitor::visitProcedure(Procedure&) {}
void LoadDescriptionVisitor::visitPublication(Publication&) {}
void LoadDescriptionVisitor::visitRelation(Relation&) {}
void LoadDescriptionVisitor::visitRole(Role&) {}
void LoadDescriptionVisitor::visitTrigger(Trigger&) {}

SaveDescriptionVisitor::SaveDescriptionVisitor(wxString) : MetadataItemVisitor() {}
void SaveDescriptionVisitor::visitCharacterSet(CharacterSet&) {}
void SaveDescriptionVisitor::visitCollation(Collation&) {}
void SaveDescriptionVisitor::visitColumn(Column&) {}
void SaveDescriptionVisitor::visitDomain(Domain&) {}
void SaveDescriptionVisitor::visitException(Exception&) {}
void SaveDescriptionVisitor::visitFunctionSQL(FunctionSQL&) {}
void SaveDescriptionVisitor::visitUDF(UDF&) {}
void SaveDescriptionVisitor::visitGenerator(Generator&) {}
void SaveDescriptionVisitor::visitIndex(Index&) {}
void SaveDescriptionVisitor::visitParameter(Parameter&) {}
void SaveDescriptionVisitor::visitProcedure(Procedure&) {}
void SaveDescriptionVisitor::visitPublication(Publication&) {}
void SaveDescriptionVisitor::visitRelation(Relation&) {}
void SaveDescriptionVisitor::visitRole(Role&) {}
void SaveDescriptionVisitor::visitTrigger(Trigger&) {}

// --- Constraint Stubs ---
const wxString Constraint::getTypeName() const { return ""; }
bool Constraint::isSystem() const { return false; }
Table* Constraint::getTable() const { return nullptr; }

void UniqueConstraint::acceptVisitor(MetadataItemVisitor*) {}
void PrimaryKeyConstraint::acceptVisitor(MetadataItemVisitor*) {}
void ForeignKey::acceptVisitor(MetadataItemVisitor*) {}

// --- Column Stubs ---
ColumnBase::ColumnBase(NodeType type, MetadataItem* parent, const wxString& name)
    : MetadataItem(type, parent, name) {}
wxString ColumnBase::getComputedSource() const { return ""; }
wxString ColumnBase::getDatatype(bool) { return ""; }
wxString ColumnBase::getSource(bool) { return ""; }
wxString ColumnBase::getTypeOf(bool) { return ""; }
bool ColumnBase::isTypeOf() { return false; }

Column::Column(Relation* relation, const wxString& name)
    : ColumnBase(ntColumn, relation, name) {}
const wxString Column::getTypeName() const { return ""; }
wxString Column::getDropSqlStatement() const { return ""; }
wxString Column::getComputedSource() const { return ""; }
wxString Column::getSource(bool) { return ""; }
void Column::acceptVisitor(MetadataItemVisitor*) {}

Parameter::Parameter(MetadataItem* parent, const wxString& name)
    : ColumnBase(ntParameter, parent, name), outputParameterM(false), parameterMechanismM(-1) {}
void Parameter::initialize(const wxString&, int parameterType, int mechanism,
    bool, const wxString&, bool, bool, wxString& relation, wxString& field)
{
    outputParameterM = (parameterType == 1);
    parameterMechanismM = mechanism;
    relationM = relation;
    fieldM = field;
}
bool Parameter::isOutputParameter() const { return outputParameterM; }
const wxString Parameter::getTypeName() const { return ""; }
wxString Parameter::getTypeOf(bool) { return ""; }
bool Parameter::isTypeOf() { return false; }
void Parameter::acceptVisitor(MetadataItemVisitor*) {}

// --- Config Stubs ---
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

bool Config::getValue(const wxString&, bool&) { return false; }

ColumnPtrs::iterator Relation::begin() { return columnsM.begin(); }
ColumnPtrs::iterator Relation::end() { return columnsM.end(); }
ColumnPtrs::const_iterator Relation::begin() const { return columnsM.begin(); }
ColumnPtrs::const_iterator Relation::end() const { return columnsM.end(); }

// --- DataGrid / DataGridTable Stubs for Tests ---
#include "gui/controls/DataGrid.h"
#include "gui/controls/DataGridTable.h"

DataGridTable* DataGrid::getDataGridTable() { return nullptr; }
std::vector<bool> DataGrid::getColumnsWithSelectedCells() { return {}; }
std::vector<bool> DataGrid::getRowsWithSelectedCells() { return {}; }

bool DataGridTable::isNullCell(int, int) { return false; }
bool DataGridTable::isBlobColumn(int, bool*) { return false; }
fr::IBlobPtr DataGridTable::getBlob(unsigned, unsigned, bool) { return nullptr; }
bool DataGridTable::isNumericColumn(int) { return false; }

