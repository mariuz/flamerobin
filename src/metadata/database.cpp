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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/encconv.h>
#include <wx/fontmap.h>

#include <algorithm>
#include <exception>
#include <functional>
#include <limits>

#include <thread>
#include <future>
#include <chrono>

#include "config/Config.h"
#include "config/DatabaseConfig.h"
#include "firebird_ods.h"
#include "engine/db/DatabaseFactory.h"
#include "core/FRError.h"
#include "core/ProgressIndicator.h"
#include "core/StringUtils.h"
#include "engine/MetadataLoader.h"
#include "MasterPassword.h"
#include "SecretStore.h"
#include "metadata/CharacterSet.h"
#include "metadata/column.h"
#include "metadata/database.h"
#include "metadata/domain.h"
#include "metadata/exception.h"
#include "metadata/function.h"
#include "metadata/generator.h"
#include "metadata/Index.h"
#include "metadata/MetadataItemVisitor.h"
#include "metadata/parameter.h"
#include "metadata/package.h"
#include "metadata/procedure.h"
#include "metadata/publication.h"
#include "metadata/role.h"
#include "metadata/root.h"
#include "metadata/schema.h"
#include "metadata/server.h"
#include "metadata/table.h"
#include "metadata/trigger.h"
#include "metadata/view.h"
#include "sql/SqlStatement.h"
#include "sql/SqlTokenizer.h"
#include "firebird/constants.h"


// Credentials class
void Credentials::setCharset(const wxString& value)
{
    charsetM = value;
}

void Credentials::setUsername(const wxString& value)
{
    usernameM = value;
}

void Credentials::setPassword(const wxString& value)
{
    passwordM = value;
}

void Credentials::setRole(const wxString& value)
{
    roleM = value;
}

void Credentials::setCryptKeyData(const wxString& value)
{
    cryptKeyDataM = value;
}

wxString Credentials::getCharset() const
{
    return charsetM;
}

wxString Credentials::getUsername() const
{
    return usernameM;
}

wxString Credentials::getPassword() const
{
    return passwordM;
}

wxString Credentials::getRole() const
{
    return roleM;
}

wxString Credentials::getCryptKeyData() const
{
    return cryptKeyDataM;
}

int DatabaseInfo::getBuffers() const
{
    return buffersM;
}

bool DatabaseInfo::getForcedWrites() const
{
    return forcedWritesM;
}

bool DatabaseInfo::getReserve() const
{
    return reserveM;
}

int DatabaseInfo::getNextTransaction() const
{
    return nextTransactionM;
}

int DatabaseInfo::getOldestActiveTransaction() const
{
    return oldestActiveTransactionM;
}

int DatabaseInfo::getOldestSnapshot() const
{
    return oldestSnapshotM;
}

int DatabaseInfo::getOldestTransaction() const
{
    return oldestTransactionM;
}

int DatabaseInfo::getPageSize() const
{
    return pageSizeM;
}

int DatabaseInfo::getPages() const
{
    return pagesM;
}

bool DatabaseInfo::getReadOnly() const
{
    return readOnlyM;
}

int64_t DatabaseInfo::getSizeInBytes() const
{
    return static_cast<int64_t>(getPages()) * getPageSize();
}

int DatabaseInfo::getSweep() const
{
    return sweepM;
}

void DatabaseInfo::load(const fr::DatabaseInfoData& infoData)
{
    pageSizeM = infoData.pageSize;
    pagesM = infoData.pages;
    buffersM = infoData.buffers;
    sweepM = infoData.sweep;
    forcedWritesM = infoData.forcedWrites;
    reserveM = infoData.reserve;
    readOnlyM = infoData.readOnly;

    oldestTransactionM = infoData.oldestTransaction;
    oldestActiveTransactionM = infoData.oldestActiveTransaction;
    oldestSnapshotM = infoData.oldestSnapshot;
    nextTransactionM = infoData.nextTransaction;
    cryptStateM = infoData.cryptState;
    activeTransactionsM = infoData.activeTransactions;
}

void DatabaseInfo::setActiveTransactions(
    const std::vector<fr::TransactionInfo>& transactions)
{
    activeTransactionsM = transactions;
}

int DatabaseInfo::getCryptState() const
{
    return cryptStateM;
}

const std::vector<fr::TransactionInfo>& DatabaseInfo::getActiveTransactions() const
{
    return activeTransactionsM;
}

// DatabaseODSVersion class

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

// DatabaseAuthenticationMode class
DatabaseAuthenticationMode::DatabaseAuthenticationMode()
    : modeM(UseSavedPassword)
{
}

int DatabaseAuthenticationMode::getMode() const
{
    return int(modeM);
}

void DatabaseAuthenticationMode::setMode(int mode)
{
    switch (mode)
    {
        case UseSavedPassword:
        case UseSavedEncryptedPwd:
        case AlwaysEnterPassword:
        case TrustedUser:
        case UseSecretStore:
            modeM = Mode(mode);
            break;
        default:
            wxASSERT(false);
    }
}

wxString DatabaseAuthenticationMode::getConfigValue() const
{
    switch (modeM)
    {
        case UseSavedEncryptedPwd:
            return "encpwd";
        case AlwaysEnterPassword:
            return "askpwd";
        case TrustedUser:
            return "trusted";
        case UseSecretStore:
            return "vault";
        default:
            return "pwd";
    }
}

void DatabaseAuthenticationMode::setConfigValue(const wxString& value)
{
    if (value == "pwd")
        modeM = UseSavedPassword;
    else if (value == "encpwd")
        modeM = UseSavedEncryptedPwd;
    else if (value == "askpwd")
        modeM = AlwaysEnterPassword;
    else if (value == "trusted")
        modeM = TrustedUser;
    else if (value == "vault")
        modeM = UseSecretStore;
    else
        wxASSERT(false);
}

void DatabaseAuthenticationMode::setStoreEncryptedPassword()
{
    // ignore if old setting found after new mode has been set already
    if (modeM == UseSavedPassword)
        modeM = UseSavedEncryptedPwd;
}

bool DatabaseAuthenticationMode::getAlwaysAskForPassword() const
{
    return modeM == AlwaysEnterPassword;
}

bool DatabaseAuthenticationMode::getIgnoreUsernamePassword() const
{
    return modeM == TrustedUser;
}

bool DatabaseAuthenticationMode::getUseEncryptedPassword() const
{
    return modeM == UseSavedEncryptedPwd;
}

bool DatabaseAuthenticationMode::getUseSecretStore() const
{
    return modeM == UseSecretStore;
}

// Database class
Database::Database()
    : MetadataItem(ntDatabase), metadataLoaderM(0), connectedM(false),
        connectionCredentialsM(0), dialectM(3), idM(0),
        lingerM(false), timezonesLoadedM(false), defaultTimezonesLoadedM(false)
{
    databaseDAL_M = fr::DatabaseFactory::createDatabase();
    defaultTimezoneM.name = "";
    defaultTimezoneM.id = 0;
}

Database::~Database()
{
    clearTimezones(true);
    resetCredentials();
}

void Database::prepareTemporaryCredentials()
{
    resetCredentials();
    connectionCredentialsM = new Credentials;
    connectionCredentialsM->setCharset(credentialsM.getCharset()); // default to database charset
    connectionCredentialsM->setCryptKeyData(credentialsM.getCryptKeyData());
}

void Database::resetCredentials()
{
    if (connectionCredentialsM)  // i.e. there is some other
    {
        delete connectionCredentialsM;
        connectionCredentialsM = 0;
    }
}

void Database::getIdentifiers(std::vector<Identifier>& temp)
{
    checkConnected(_("getIdentifiers"));
    std::transform(characterSetsM->begin(), characterSetsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(collationsM->begin(), collationsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(tablesM->begin(), tablesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(sysTablesM->begin(), sysTablesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(GTTablesM->begin(), GTTablesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(viewsM->begin(), viewsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(packagesM->begin(), packagesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(sysPackagesM->begin(), sysPackagesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(proceduresM->begin(), proceduresM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(DMLtriggersM->begin(), DMLtriggersM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(DBTriggersM->begin(), DBTriggersM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(DDLTriggersM->begin(), DDLTriggersM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(rolesM->begin(), rolesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(generatorsM->begin(), generatorsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(functionSQLsM->begin(), functionSQLsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(UDFsM->begin(), UDFsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(userDomainsM->begin(), userDomainsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(exceptionsM->begin(), exceptionsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(sysDomainsM->begin(), sysDomainsM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(indicesM->begin(), indicesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(sysIndicesM->begin(), sysIndicesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
    std::transform(usrIndicesM->begin(), usrIndicesM->end(),
        std::back_inserter(temp), std::mem_fn(&MetadataItem::getIdentifier));
}

// This could be moved to Column class
wxString Database::loadDomainNameForColumn(const wxString& table,
    const wxString& field)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        "select rdb$field_source from rdb$relation_fields"
        " where rdb$relation_name = ? and rdb$field_name = ?"
    );
    st1->setString(0, wx2std(table, converter));
    st1->setString(1, wx2std(field, converter));
    st1->execute();
    st1->fetch();
    std::string domain = st1->getString(0);
    return std2wxIdentifier(domain, converter);
}

void Database::getDatabaseTriggers(std::vector<Trigger *>& list)
{
    std::transform(DBTriggersM->begin(), DBTriggersM->end(),
        std::back_inserter(list), std::mem_fn(&DBTriggerPtr::get));
}

CharacterSetPtr Database::getCharsetById(int id)
{
    // if it contains both charset and collation as 2 bytes
    id %= 256;
    //CharacterSetPtr cs = getCharacterSets()->findByMetadataId(id);

    return  getCharacterSets()->findByMetadataId(id);
}

wxArrayString Database::getCharacterSet()
{
    wxArrayString temp;
    std::vector<CharacterSet*> list;

    std::transform(characterSetsM->begin(), characterSetsM->end(),
        std::back_inserter(list), std::mem_fn(&CharacterSetPtr::get));

    for (MetadataItem* c : list)
        temp.push_back(c->getName_());
    
    return temp;
}


//! returns all collations for a given charset
wxArrayString Database::getCollations(const wxString& charset)
{
    CharacterSetPtr  characterSet = characterSetsM->findByName(charset);
    if (!characterSet)
        return wxArrayString();
    characterSet->ensureChildrenLoaded();

    return characterSet->getCollations();
}

DomainPtr Database::getDomain(const wxString& name)
{
    if (MetadataItem::hasSystemPrefix(name))
        return sysDomainsM->getDomain(name);
    else
        return userDomainsM->getDomain(name);
}

DomainPtr Database::primeDomain(const wxString& name,
    fr::IStatementPtr& statement, wxMBConv* converter, int firstColIndex)
{
    if (name.empty())
        return DomainPtr();
    if (MetadataItem::hasSystemPrefix(name))
        return sysDomainsM->primeDomain(name, statement, converter, firstColIndex);
    else
        return userDomainsM->primeDomain(name, statement, converter, firstColIndex);
}

bool Database::isDefaultCollation(const wxString& charset,
    const wxString& collate)
{
    CharacterSetPtr  characterSet =  characterSetsM->findByName(charset);
    if (!characterSet)
        return false;

    characterSet->ensureChildrenLoaded();

    return characterSet->getCollationDefault() == collate;
}

//! load charset-collation pairs if needed
void Database::loadCollations()
{
    //if (!collationsM.empty())
    //    return;

    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        "select c.rdb$character_set_name, k.rdb$collation_name, "
        " c.RDB$CHARACTER_SET_ID, c.RDB$BYTES_PER_CHARACTER "
        " from rdb$character_sets c"
        " left outer join rdb$collations k "
        "   on c.rdb$character_set_id = k.rdb$character_set_id "
        " order by c.rdb$character_set_name, k.rdb$collation_id");
    st1->execute();
    while (st1->fetch())
    {
        std::string s = st1->getString(0);
        wxString charset(std2wxIdentifier(s, converter));
        s = st1->getString(1);
        wxString collation(std2wxIdentifier(s, converter));
        int charsetId = st1->getInt32(2);
        int bytesPerChar = st1->getInt32(3);
        //CharacterSet cs(charset, charsetId, bytesPerChar);
        //collationsM.insert(std::multimap<CharacterSet, wxString>::value_type(
        //    cs, collation));
    }
}

wxString Database::getTableForIndex(const wxString& indexName)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);

    fr::IStatementPtr& st1 = loader->getStatement(
        "SELECT rdb$relation_name from rdb$indices where rdb$index_name = ?");
    st1->setString(0, wx2std(indexName, getCharsetConverter()));
    st1->execute();

    wxString tableName;
    if (st1->fetch())
    {
        std::string s = st1->getString(0);
        tableName = std2wxIdentifier(s, getCharsetConverter());
    }
    return tableName;
}

void Database::loadGeneratorValues()
{
    MetadataLoader* loader = getMetadataLoader();
    // first start a transaction for metadata loading, then lock the database
    // when objects go out of scope and are destroyed, database will be
    // unlocked before the transaction is committed - any update() calls on
    // observers can possibly use the same transaction
    MetadataLoaderTransaction tr(loader);
    SubjectLocker lock(this);

    for (Generators::iterator it = generatorsM->begin();
        it != generatorsM->end(); ++it)
    {
        // make sure generator value is reloaded from database
        (*it)->loadValue();
    }
}

DatabasePtr Database::getDatabase() const
{
    return (const_cast<Database*>(this))->shared_from_this();
}

MetadataItem* Database::findByName(const wxString& name)
{
    if (!isConnected())
        return 0;

    for (int n = (int)ntTable; n < (int)ntLastType; n++)
    {
        MetadataItem* m = findByNameAndType((NodeType)n, name);
        if (m)
            return m;
    }

    // Resolve qualified PACKAGE.PROCEDURE or PACKAGE.FUNCTION names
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
    return 0;
}

MetadataItem* Database::findByIdAndType(NodeType nt, const int id)
{
    if (!isConnected())
        return 0;
    switch (nt)
    {
        case ntCharacterSet:
            return characterSetsM->findByMetadataId(id).get();
            break;
        default:
            return 0;
    }
}

MetadataItem* Database::findByNameAndType(NodeType nt, const wxString& name)
{
    if (!isConnected())
        return 0;
    MetadataItem* item;

    switch (nt)
    {
        case ntDatabase:
            return this;
            break;
        case ntCharacterSet:
            return characterSetsM->findByName(name).get();
            break;
        case ntCollation:
            return collationsM->findByName(name).get();
            break;
        case ntTable:
            return tablesM->findByName(name).get();
            break;
        case ntSysTable:
            return sysTablesM->findByName(name).get();
            break;
        case ntGTT:
            return GTTablesM->findByName(name).get();
            break;
        case ntView:
            return viewsM->findByName(name).get();
            break;
        case ntTrigger:
            if ((item = DMLtriggersM->findByName(name).get()))
                return item;
            if ((item = DBTriggersM->findByName(name).get()))
                return item;
            return DDLTriggersM->findByName(name).get();
            break;
        case ntDMLTrigger:
            return DMLtriggersM->findByName(name).get();
            break;
        case ntDBTrigger:
            return DBTriggersM->findByName(name).get();
            break;
        case ntDDLTrigger:
            return DDLTriggersM->findByName(name).get();
            break;
        case ntProcedure:
            return proceduresM->findByName(name).get();
            break;
        //case ntFunction:
        case ntFunctionSQL:
            return functionSQLsM->findByName(name).get();
            break;
        case ntUDF:
            return UDFsM->findByName(name).get();
            break;
        case ntGenerator:
            return generatorsM->findByName(name).get();
            break;
        case ntRole:
            return rolesM->findByName(name).get();
            break;
        case ntSysRole:
            return sysRolesM->findByName(name).get();
            break;
        case ntDomain:
            return userDomainsM->findByName(name).get();
            break;
        case ntSysDomain:
            return sysDomainsM->findByName(name).get();
            break;
        case ntException:
            return exceptionsM->findByName(name).get();
            break;
        case ntPackage:
            return packagesM->findByName(name).get();
            break;
        case ntSysPackage:
            return sysPackagesM->findByName(name).get();
            break;
        case ntIndex:
            if (indicesM)
            {
                if (IndexPtr i = indicesM->findByName(name))
                    return i.get();
            }
            if (sysIndicesM)
            {
                if (IndexPtr i = sysIndicesM->findByName(name))
                    return i.get();
            }
            if (usrIndicesM)
            {
                if (IndexPtr i = usrIndicesM->findByName(name))
                    return i.get();
            }
            return 0;
            break;
        case ntSysIndices:
            return sysIndicesM ? sysIndicesM->findByName(name).get() : 0;
            break;
        case ntUsrIndices:
            return usrIndicesM ? usrIndicesM->findByName(name).get() : 0;
            break;
        default:
            return 0;
    };
}

Relation* Database::findRelation(const Identifier& name)
{
    wxString s(name.get());
    if (MetadataItem::hasSystemPrefix(s))
    {
        if (TablePtr t = sysTablesM->findByName(s))
            return t.get();
    }

    if (TablePtr t = tablesM->findByName(s))
        return t.get();
    if (ViewPtr v = viewsM->findByName(s))
        return v.get();
    if (TablePtr t = sysTablesM->findByName(s))
        return t.get();
    if (TablePtr t = GTTablesM->findByName(s))
        return t.get();
    return 0;
}

Relation* Database::getRelationForTrigger(DMLTrigger* trigger)
{
    if (!trigger)
        return 0;
    wxString relName = trigger->getRelationName();
    if (relName.empty())
        return 0;
    return findRelation(Identifier(relName));
}

void Database::dropObject(MetadataItem* object)
{
    // find the collection that contains it, and remove it
    NodeType nt = object->getType();
    switch (nt)
    {
        case ntCharacterSet:
            characterSetsM->remove((CharacterSet*)object);
            break;
        case ntCollation:
            collationsM->remove((Collation*)object);
            break;
        case ntTable:
            tablesM->remove((Table*)object);
            break;
        case ntSysTable:
            sysTablesM->remove((Table*)object);
            break;
        case ntGTT:
            GTTablesM->remove((Table*)object);
            break;
        case ntView:
            viewsM->remove((View*)object);
            break;
        case ntDMLTrigger:
            DMLtriggersM->remove((DMLTrigger*)object);
            break;
        case ntProcedure:
            proceduresM->remove((Procedure*)object);
            break;
        case ntFunctionSQL:
            functionSQLsM->remove((FunctionSQL*)object);
            break;
        case ntUDF:
            UDFsM->remove((UDF*)object);
            break;
        case ntGenerator:
            generatorsM->remove((Generator*)object);
            break;
        case ntRole:
            rolesM->remove((Role*)object);
            break;
        case ntSysRole:
            sysRolesM->remove((Role*)object);
            break;
        case ntDomain:
            userDomainsM->remove((Domain*)object);
            break;
        case ntSysDomain:
            sysDomainsM->remove((Domain*)object);
            break;
        case ntException:
            exceptionsM->remove((Exception*)object);
            break;
        case ntPackage:
            packagesM->remove((Package*)object);
            break;
        case ntSysPackage:
            sysPackagesM->remove((Package*)object);
            break;
        case ntDBTrigger:
            DBTriggersM->remove((DBTrigger*)object);
            break;
        case ntDDLTrigger:
            DDLTriggersM->remove((DDLTrigger*)object);
            break;
        case ntIndex:
            if (indicesM)
                indicesM->remove((Index*)object);
            if (usrIndicesM)
                usrIndicesM->remove((Index*)object);
            if (sysIndicesM)
                sysIndicesM->remove((Index*)object);
            break;
        default:
            return;
    };
}

void Database::addObject(NodeType type, const wxString& name)
{
    switch (type)
    {
        case ntCharacterSet:
            characterSetsM->insert(name);
            break;
        case ntCollation:
            collationsM->insert(name);
            break;
        case ntTable:
            tablesM->insert(name);
            break;
        case ntSysTable:
            sysTablesM->insert(name);
            break;
        case ntGTT:
            GTTablesM->insert(name);
            break;
        case ntView:
            viewsM->insert(name);
            break;
        case ntProcedure:
            proceduresM->insert(name);
            break;
        case ntDMLTrigger:
            DMLtriggersM->insert(name);
            break;
        case ntRole:
            rolesM->insert(name);
            break;
        case ntSysRole:
            sysRolesM->insert(name);
            break;
        case ntGenerator:
            generatorsM->insert(name);
            break;
        case ntFunctionSQL:
            functionSQLsM->insert(name);
            break;
        case ntUDF:
            UDFsM->insert(name);
            break;
        case ntDomain:
            userDomainsM->insert(name);
            break;
        case ntSysDomain:
            sysDomainsM->insert(name);
            break;
        case ntException:
            exceptionsM->insert(name);
            break;
        case ntPackage:
            packagesM->insert(name);
            break;
        case ntSysPackage:
            sysPackagesM->insert(name);
            break;
        case ntDBTrigger:
            DBTriggersM->insert(name);
            break;
        case ntDDLTrigger:
            DDLTriggersM->insert(name);
            break;
        case ntIndex:
            if (indicesM)
                indicesM->insert(name);
            if (usrIndicesM)
                usrIndicesM->insert(name);
            break;
        default:
            break;
    }
}

//! reads a DDL statement and acts accordingly
//
// drop [object_type] [name]
// alter [object_type] [name]
// create [object_type] [name]
// alter table [name] alter [column] type [domain or datatype]
// declare external function [name]
// set null flag via system tables update
void Database::parseCommitedSql(const SqlStatement& stm)
{
    if (!stm.isDDL())
        return;    // return false only on IBPP exception

    if (stm.actionIs(actGRANT))
    {
        MetadataItem *obj = stm.getObject();
        if (obj)
            obj->notifyObservers();
        return;
    }

    if (stm.actionIs(actDROP, ntIndex))
    {
        // the affected table will recognize its index (if loaded)
        for (Tables::iterator it = tablesM->begin(); it != tablesM->end(); ++it)
            (*it)->invalidateIndices(stm.getName());
        if (GTTablesM)
        {
            for (GTTables::iterator it = GTTablesM->begin(); it != GTTablesM->end(); ++it)
                (*it)->invalidateIndices(stm.getName());
        }
        if (sysTablesM)
        {
            for (SysTables::iterator it = sysTablesM->begin(); it != sysTablesM->end(); ++it)
                (*it)->invalidateIndices(stm.getName());
        }

        MetadataItem* object = stm.getObject();
        if (!object)
            object = findByNameAndType(ntIndex, stm.getName());
        if (object)
            dropObject(object);
        else
        {
            if (indicesM)
            {
                if (IndexPtr i = indicesM->findByName(stm.getName()))
                    indicesM->remove(i.get());
            }
            if (usrIndicesM)
            {
                if (IndexPtr i = usrIndicesM->findByName(stm.getName()))
                    usrIndicesM->remove(i.get());
            }
            if (sysIndicesM)
            {
                if (IndexPtr i = sysIndicesM->findByName(stm.getName()))
                    sysIndicesM->remove(i.get());
            }
        }
        notifyObservers();
        return;
    }

    // handle "CREATE INDEX", "ALTER INDEX" and "SET STATISTICS INDEX"
    if (stm.getObjectType() == ntIndex && ( stm.actionIs(actCREATE)
        || stm.actionIs(actALTER) || stm.actionIs(actSET)))
    {
        wxString tableName = getTableForIndex(stm.getName());
        Relation* r = findRelation(Identifier(tableName));
        if (Table* t = dynamic_cast<Table*>(r))
            t->invalidateIndices();

        if (stm.actionIs(actCREATE))
            addObject(ntIndex, stm.getName());

        if (Index* i = dynamic_cast<Index*>(stm.getObject())) {
            i->invalidate();
            i->ensurePropertiesLoaded();
            i->notifyObservers();
        }
        notifyObservers();

        return;
    }

    // update all TABLEs, VIEWs and DATABASE on "DROP TRIGGER"
    if (stm.actionIs(actDROP, ntDMLTrigger))
    {
        Tables::iterator itt;
        for (itt = tablesM->begin(); itt != tablesM->end(); itt++)
            (*itt)->notifyObservers();
        Views::iterator itv;
        for (itv = viewsM->begin(); itv != viewsM->end(); itv++)
            (*itv)->notifyObservers();
        notifyObservers();
    }

    if (stm.actionIs(actCREATE) || stm.actionIs(actDECLARE))
    {
        addObject(stm.getObjectType(), stm.getName());
        // when trigger created: force relations to update their property pages
        Relation *r = stm.getCreateTriggerRelation();
        if (r)
            r->notifyObservers();
        else if (stm.getObjectType() == ntDMLTrigger) // database trigger probably
            notifyObservers();
        return;
    }

    MetadataItem *object = stm.getObject();
    if (!object)
        return;

    if (stm.actionIs(actSET, ntGenerator) ||
        stm.actionIs(actALTER, ntGenerator))
    {
        if (Generator* g = dynamic_cast<Generator*>(object))
        {
            // make sure value is reloaded from database
            g->invalidate();
            g->ensurePropertiesLoaded();
        }
        return;
    }

    if (stm.actionIs(actDROP))
    {
        dropObject(object);
        if (stm.getObjectType() == ntTable || stm.getObjectType() == ntView)
        {
            DMLTriggers::iterator it = DMLtriggersM->begin();
            while (it != DMLtriggersM->end())
            {
                Relation* r = getRelationForTrigger((*it).get());
                if (!r || r->getIdentifier().equals(stm.getIdentifier()))
                {
                    dropObject((*it).get());
                    it = DMLtriggersM->begin();
                }
                else
                    it++;
            }
        }
        return;
    }

    if (stm.isAlterColumn())
    {
        if (stm.isDatatype())
        {
            wxString domainName(loadDomainNameForColumn(stm.getName(),
                stm.getFieldName()));
            if (MetadataItem::hasSystemPrefix(domainName))
            {
                DomainPtr d = sysDomainsM->findByName(domainName);
                if (!d)     // domain does not exist in DBH
                    d = sysDomainsM->insert(domainName);
                d->invalidate();
            }
            else
            {
                DomainPtr d = userDomainsM->findByName(domainName);
                if (!d)     // domain does not exist in DBH
                    d = userDomainsM->insert(domainName);
                d->invalidate();
            }
        }
        else
        {
            // there is (maybe) an extra RDB$domain in domainsM, but we can leave it there
            // as it is not going to hurt anyone
            // Besides, it appears that domain is left in database too (not cleared)
            // so we won't call this: loadObjects(ntDomain);
        }
    }

    if (stm.actionIs(actCOMMENT))
    {
        object->invalidateDescription();
        return;
    }

    if (stm.actionIs(actALTER))
    {
        // TODO: this is a place where we would simply call virtual invalidate() function
        // and object would do whatever it needs to
        switch (stm.getObjectType())
        {
            case ntProcedure:
                object->invalidate();
                dynamic_cast<Procedure*>(object)->checkDependentProcedures();
                break;
            case ntDDLTrigger:
            {
                DDLTrigger* tr = dynamic_cast<DDLTrigger*>(object);
                tr->invalidate();
                tr->ensurePropertiesLoaded();
                tr->notifyObservers();
                notifyObservers();
                break;
            }
            case ntDBTrigger:
            {
                DBTrigger* tr = dynamic_cast<DBTrigger*>(object);
                tr->invalidate();
                tr->ensurePropertiesLoaded();
                tr->notifyObservers();
                notifyObservers();
                break;
            }
            case ntDMLTrigger:
            {
                DMLTrigger* tr = dynamic_cast<DMLTrigger*>(object);
                if (tr)
                {
                    tr->invalidate();
                    Relation* r = getRelationForTrigger(tr);
                    if (r)
                        r->notifyObservers();
                    else  // database trigger
                        notifyObservers();
                }
                break;
            }
            case ntDomain:
            {
                if (stm.isRename())
                {
                    DomainPtr dom = userDomainsM->findByName(stm.getName());
                    if (dom)
                    {
                        userDomainsM->remove(dom.get());
                        dom->setName_(stm.getNewName());
                        userDomainsM->insertItem(dom);
                    }
                    else
                    {
                        dom = sysDomainsM->findByName(stm.getName());
                        if (dom)
                        {
                            sysDomainsM->remove(dom.get());
                            dom->setName_(stm.getNewName());
                            sysDomainsM->insertItem(dom);
                        }
                    }
                    notifyObservers();
                }
                else
                {
                    object->invalidate();
                    // notify all table columns with that domain
                    for (Tables::iterator it = tablesM->begin();
                        it != tablesM->end(); ++it)
                    {
                        for (ColumnPtrs::iterator itColumn = (*it)->begin();
                            itColumn != (*it)->end(); ++itColumn)
                        {
                            if ((*itColumn)->getSource() == stm.getName())
                                (*itColumn)->invalidate();
                        }
                    }
                    if (GTTablesM)
                    {
                        for (GTTables::iterator it = GTTablesM->begin();
                            it != GTTablesM->end(); ++it)
                        {
                            for (ColumnPtrs::iterator itColumn = (*it)->begin();
                                itColumn != (*it)->end(); ++itColumn)
                            {
                                if ((*itColumn)->getSource() == stm.getName())
                                    (*itColumn)->invalidate();
                            }
                        }
                    }
                    if (sysTablesM)
                    {
                        for (SysTables::iterator it = sysTablesM->begin();
                            it != sysTablesM->end(); ++it)
                        {
                            for (ColumnPtrs::iterator itColumn = (*it)->begin();
                                itColumn != (*it)->end(); ++itColumn)
                            {
                                if ((*itColumn)->getSource() == stm.getName())
                                    (*itColumn)->invalidate();
                            }
                        }
                    }
                }
                break;
            }
            default:
                // calls notifyObservers() only in the base class
                // descendent classes are free to put there whatever it takes...
                object->invalidate();
                object->notifyObservers();
                //object->ensurePropertiesLoaded();
                notifyObservers();
                break;
        }
    }
}

void Database::create(int pagesize, int dialect, const wxString& owner,
    const wxString& initialUser)
{
    bool useUserNamePwd = !authenticationModeM.getIgnoreUsernamePassword();

    databaseDAL_M->setConnectionString(wx2std(getConnectionString()));
    databaseDAL_M->setCredentials(
        (useUserNamePwd ? wx2std(getUsername()) : ""),
        (useUserNamePwd ? wx2std(getDecryptedPassword()) : "")
    );
    databaseDAL_M->setRole(wx2std(getRole()));
    databaseDAL_M->setCharset(wx2std(getConnectionCharset()));
    databaseDAL_M->setClientLibrary(wx2std(getClientLibrary()));
    databaseDAL_M->setCryptKeyData(wx2std(getCryptKeyData()));

    databaseDAL_M->create(pagesize, dialect, wx2std(owner),
        wx2std(initialUser));
}

void Database::drop()
{
    if (metadataLoaderM)
        metadataLoaderM->releaseStatements();
    databaseDAL_M->drop();
    setDisconnected();
}

bool Database::establishDALConnection(const wxString& password,
    ProgressIndicator* indicator)
{
    if (indicator)
    {
        indicator->doShow();
        indicator->initProgressIndeterminate(_("Establishing connection..."));
    }

    const bool useUserNamePwd = !authenticationModeM.getIgnoreUsernamePassword();
    const std::string connStr = wx2std(getConnectionString());
    const std::string user = useUserNamePwd ? wx2std(getUsername()) : "";
    const std::string pass = useUserNamePwd ? wx2std(password) : "";
    const std::string role = wx2std(getRole());
    const std::string charset = wx2std(getConnectionCharset());
    const std::string clientLib = wx2std(getClientLibrary());
    const std::string cryptKey = wx2std(getCryptKeyData());
    fr::IDatabasePtr dal = databaseDAL_M;

    auto doConnect = [dal, connStr, user, pass, role, charset, clientLib, cryptKey]() {
        dal->setConnectionString(connStr);
        dal->setCredentials(user, pass);
        dal->setRole(role);
        dal->setCharset(charset);
        dal->setClientLibrary(clientLib);
        dal->setCryptKeyData(cryptKey);
        dal->connect();
    };

    if (indicator)
    {
        // Detach the worker thread so the UI can remain responsive and cancel a
        // blocked TCP connect; all inputs in doConnect are captured by value.
        std::promise<void> promise;
        auto future = promise.get_future();
        std::thread thread([doConnect](std::promise<void> p) {
            try
            {
                doConnect();
                p.set_value();
            }
            catch (...)
            {
                try
                {
                    p.set_exception(std::current_exception());
                }
                catch (...)
                {
                }
            }
        }, std::move(promise));
        thread.detach();

        while (future.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout)
        {
            indicator->stepProgress();
            if (indicator->isCanceled())
                return false;
        }
        // Rethrows in this thread if doConnect() failed.
        future.get();
    }
    else
    {
        doConnect();
    }

    return dal->isConnected();
}

void Database::reconnect()
{
    wxString pass = getDecryptedPassword();
    if (authenticationModeM.getUseEncryptedPassword()
        && !getRawPassword().IsEmpty() && pass.IsEmpty())
    {
        return;
    }
    reconnect(pass, 0);
}

void Database::reconnect(const wxString& password, ProgressIndicator* indicator)
{
    if (!connectedM)
    {
        connect(password, indicator);
        return;
    }

    // Re-establish only the underlying attachment without calling
    // setDisconnected() or reloading all metadata collections: open SQL editors
    // (and any unsaved SQL) and property windows stay open, and Reconnect stays
    // distinct from Refresh (issue #862).
    delete metadataLoaderM;
    metadataLoaderM = 0;

    try { databaseDAL_M->disconnect(); } catch (...) {}

    try
    {
        if (!establishDALConnection(password, indicator))
            return;

        securityStatusCachedM = false;
        securityStatusHasAuthMethodM = false;
        if (authenticationModeM.getUseEncryptedPassword()
            && !connectionCredentialsM && !credentialsM.getPassword().IsEmpty())
        {
            MasterPassword::setVerified(true);
        }

        createCharsetConverter();
        dialectM = databaseDAL_M->getDialect();
        try
        {
            loadDatabaseInfoFromEngine();
        }
        catch (...)
        {
        }

        if (indicator)
            indicator->initProgress(_("Complete"), 1, 1);

        notifyObservers();
    }
    catch (const CancelProgressException&)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        if (authenticationModeM.getUseEncryptedPassword()
            && !connectionCredentialsM && !MasterPassword::isVerified())
        {
            MasterPassword::reset();
        }
        explainEmbeddedFallback(e);
        throw;
    }
    catch (...)
    {
        if (authenticationModeM.getUseEncryptedPassword()
            && !connectionCredentialsM && !MasterPassword::isVerified())
        {
            MasterPassword::reset();
        }
        throw;
    }
}

// the caller of this function should check whether the database object has the
// password set, and if it does not, it should provide the password
//               and if it does, just provide that password
void Database::connect(const wxString& password, ProgressIndicator* indicator)
{
    if (connectedM)
        return;

    //SubjectLocker lock(this);
    try
    {
        if (establishDALConnection(password, indicator))
        {
            connectedM = true;
            securityStatusCachedM = false;
            securityStatusHasAuthMethodM = false;
            if (authenticationModeM.getUseEncryptedPassword()
                && !connectionCredentialsM && !credentialsM.getPassword().IsEmpty())
            {
                MasterPassword::setVerified(true);
            }

            createCharsetConverter();

            DatabasePtr me(shared_from_this());
            unsigned lockCount = getLockCount();

            characterSetsM.reset(new CharacterSets(me));
            initializeLockCount(characterSetsM, lockCount);
            collationsM.reset(new Collations(me));
            initializeLockCount(collationsM, lockCount);
            userDomainsM.reset(new Domains(me));
            initializeLockCount(userDomainsM, lockCount);
            sysDomainsM.reset(new SysDomains(me));
            initializeLockCount(sysDomainsM, lockCount);
            exceptionsM.reset(new Exceptions(me));
            initializeLockCount(exceptionsM, lockCount);
            functionSQLsM.reset(new FunctionSQLs(me));
            initializeLockCount(functionSQLsM, lockCount);
            generatorsM.reset(new Generators(me));
            initializeLockCount(generatorsM, lockCount);
            proceduresM.reset(new Procedures(me));
            initializeLockCount(proceduresM, lockCount);
            rolesM.reset(new Roles(me));
            initializeLockCount(rolesM, lockCount);
            sysRolesM.reset(new SysRoles(me));
            initializeLockCount(sysRolesM, lockCount);
            DMLtriggersM.reset(new DMLTriggers(me));
            initializeLockCount(DMLtriggersM, lockCount);
            tablesM.reset(new Tables(me));
            initializeLockCount(tablesM, lockCount);
            sysTablesM.reset(new SysTables(me));
            GTTablesM.reset(new GTTables(me));
            initializeLockCount(sysTablesM, lockCount);
            UDFsM.reset(new UDFs(me));
            initializeLockCount(UDFsM, lockCount);
            viewsM.reset(new Views(me));
            initializeLockCount(viewsM, lockCount);
            packagesM.reset(new Packages(me));
            initializeLockCount(packagesM, lockCount);
            sysPackagesM.reset(new SysPackages(me));
            initializeLockCount(sysPackagesM, lockCount);
            DBTriggersM.reset(new DBTriggers(me));
            initializeLockCount(DBTriggersM, lockCount);
            DDLTriggersM.reset(new DDLTriggers(me));
            initializeLockCount(DDLTriggersM, lockCount);
            indicesM.reset(new Indices(me));
            initializeLockCount(indicesM, lockCount);
            replicationM.reset(new Replication(me));
            initializeLockCount(replicationM, lockCount);
            schemasM.reset(new Schemas(me));
            initializeLockCount(schemasM, lockCount);
            sysIndicesM.reset(new SysIndices(me));
            initializeLockCount(sysIndicesM, lockCount);
            usrIndicesM.reset(new UsrIndices(me));
            initializeLockCount(usrIndicesM, lockCount);
            usersM.reset(new Users(me));
            initializeLockCount(usersM, lockCount);

            // first start a transaction for metadata loading, then lock the
            // database
            // when objects go out of scope and are destroyed, database will be
            // unlocked before the transaction is committed - any update() calls
            // on observers can possibly use the same transaction
            MetadataLoader* loader = getMetadataLoader();
            MetadataLoaderTransaction tr(loader);
            SubjectLocker lock(this); 

            try
            {
                checkProgressIndicatorCanceled(indicator);
                // load database information
                setPropertiesLoaded(false);
                dialectM = databaseDAL_M->getDialect();
                loadDatabaseInfoFromEngine();
                setPropertiesLoaded(true);

                loadDatabaseInfoFromRDBDatabase();
                checkProgressIndicatorCanceled(indicator);

                // load default timezone
                loadDefaultTimezone();
                loadTimezones();

                // load collections of metadata objects
                setChildrenLoaded(false);
                loadCollections(indicator);
                setChildrenLoaded(true);
                if (indicator)
                    indicator->initProgress(_("Complete"), 1, 1);
            }
            catch (CancelProgressException&)
            {
                disconnect();
            }

            if (ServerPtr s = getServer())
                s->notifyObservers();
            notifyObservers();
        }
    }
    catch (...)
    {
        try
        {
            disconnect();
            // databaseM.clear(); removed
        }
        catch (...) // we don't care as we already have an error to report
        {
        }
        // Replace the error with a more helpful one when it is the embedded
        // fallback described below; anything else is rethrown untouched.
        try
        {
            throw;
        }
        catch (const CancelProgressException&)
        {
            throw;
        }
        catch (const std::exception& e)
        {
            if (authenticationModeM.getUseEncryptedPassword()
                && !connectionCredentialsM && !MasterPassword::isVerified())
            {
                MasterPassword::reset();
            }
            explainEmbeddedFallback(e);
            throw;
        }
        catch (...)
        {
            if (authenticationModeM.getUseEncryptedPassword()
                && !connectionCredentialsM && !MasterPassword::isVerified())
            {
                MasterPassword::reset();
            }
            throw;
        }
        throw;
    }
}

// A database registered without a server host name is an embedded connection.
// When the Firebird client library in use has no embedded engine - a client
// only build, which is what most packages ship - the provider chain falls
// through to the Loopback provider, which quietly turns the request into a
// network connection to "localhost".  The resulting error says nothing about
// the missing engine, so spell it out.  See GitHub issue #721.
void Database::explainEmbeddedFallback(const std::exception& e) const
{
    ServerPtr s = getServer();
    if (!s || !s->getHostname().IsEmpty())
        return;

    // isc_network_error and isc_net_connect_err, by text and by number: with no
    // firebird.msg at hand the client reports the bare error code instead.
    wxString msg(e.what(), wxConvUTF8);
    if (!msg.Contains("Unable to complete network request")
        && !msg.Contains("Failed to establish a connection")
        && !msg.Contains("335544721")
        && !msg.Contains("335544722"))
    {
        return;
    }

    wxString hint = _("This database is registered without a server host name, "
        "so FlameRobin asked Firebird for an embedded connection. The Firebird "
        "client library in use has no embedded engine, so Firebird fell back to "
        "a network connection to \"localhost\" instead.");
    hint += "\n\n";
#if defined(__WXMSW__)
    hint += _("Point the \"Client library\" of this database at the fbclient.dll "
        "of a full Firebird installation (the one next to the plugins directory "
        "holding Engine13.dll), or start a Firebird server and register the "
        "database with a host name.");
#else
    hint += _("Install the Firebird server package of your distribution, which "
        "provides the engine plugin, and point the \"Client library\" of this "
        "database at its client library (for example "
        "/usr/lib/x86_64-linux-gnu/libfbclient.so.2 or "
        "/opt/firebird/lib/libfbclient.so), or start a Firebird server and "
        "register the database with a host name.");
#endif

    throw std::runtime_error(wx2std(msg + "\n\n" + hint));
}

void Database::loadRelationCollections(ProgressIndicator* progressIndicator)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    bool hasRelationType = getODSVersion().isFB21OrHigher();

    // Combined query for tables, views, system tables and GTTs
    // rdb$relation_type: 0=table, 1=view, 2=external, 3=monitoring, 4=GTT preserve, 5=GTT delete
    // rdb$relation_type was introduced in Firebird 2.1 (ODS 11.1)
    std::string sql = "select rdb$relation_name, ";
    sql += hasRelationType ? "rdb$relation_type" : "0";
    sql += ", rdb$view_source, rdb$system_flag from rdb$relations order by 1";

    fr::IStatementPtr& st = loader->getStatement(sql);
    st->execute();

    wxArrayString tables, sysTables, gttTables, views;
    while (st->fetch())
    {
        checkProgressIndicatorCanceled(progressIndicator);
        wxString name = std2wxIdentifier(st->getString(0), converter);
        int type = st->isNull(1) ? 0 : st->getInt32(1);
        bool isView = !st->isNull(2);
        int sysFlag = st->isNull(3) ? 0 : st->getInt32(3);

        if (sysFlag == 1)
            sysTables.push_back(name);
        else if (isView)
            views.push_back(name);
        else if (type == 4 || type == 5)
            gttTables.push_back(name);
        else
            tables.push_back(name);
    }

    tablesM->setItems(tables);
    sysTablesM->setItems(sysTables);
    if (GTTablesM)
        GTTablesM->setItems(gttTables);
    viewsM->setItems(views);
}

void Database::loadTriggerCollections(ProgressIndicator* progressIndicator)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    bool hasBinAnd = getODSVersion().isFB21OrHigher();

    std::string sql =
        "select rdb$trigger_name, rdb$trigger_inactive, rdb$trigger_type, rdb$relation_name "
        "from rdb$triggers "
        "where (rdb$system_flag = 0 or rdb$system_flag is null) "
        "order by 1";

    fr::IStatementPtr& st = loader->getStatement(sql);
    st->execute();

    wxArrayString dmlNames, dmlInactive;
    std::vector<std::pair<wxString, wxString>> dmlRelations;
    wxArrayString dbNames, dbInactive;
    wxArrayString ddlNames, ddlInactive;

    while (st->fetch())
    {
        checkProgressIndicatorCanceled(progressIndicator);
        wxString name = std2wxIdentifier(st->getString(0), converter);
        bool inactive = (!st->isNull(1) && st->getInt32(1) == 1);
        int64_t type = st->getInt64(2);

        int triggerKind = -1; // 0=DML, 1=DB, 2=DDL
        if (hasBinAnd)
        {
            int kind = (int)(type & TRIGGER_TYPE_MASK);
            if (kind == TRIGGER_TYPE_DML) triggerKind = 0;
            else if (kind == TRIGGER_TYPE_DB) triggerKind = 1;
            else if (kind == TRIGGER_TYPE_DDL) triggerKind = 2;
        }
        else
        {
            // Old FB versions only had DML triggers (rdb$relation_name was always set)
            triggerKind = 0;
        }

        if (triggerKind == 0) {
            dmlNames.push_back(name);
            if (inactive) dmlInactive.push_back(name);
            wxString relName;
            if (st->getColumnCount() >= 4 && !st->isNull(3))
                relName = std2wxIdentifier(st->getString(3), converter);
            dmlRelations.emplace_back(name, relName);
        }
        else if (triggerKind == 1) {
            dbNames.push_back(name);
            if (inactive) dbInactive.push_back(name);
        }
        else if (triggerKind == 2) {
            ddlNames.push_back(name);
            if (inactive) ddlInactive.push_back(name);
        }
    }

    if (DMLtriggersM) {
        DMLtriggersM->setItems(dmlNames);
        DMLtriggersM->setInactiveItems(dmlInactive);
        for (const auto& entry : dmlRelations)
        {
            if (DMLTriggerPtr trig = DMLtriggersM->findByName(entry.first))
                trig->setRelationName(entry.second);
        }
    }
    if (DBTriggersM) {
        DBTriggersM->setItems(dbNames);
        DBTriggersM->setInactiveItems(dbInactive);
    }
    if (DDLTriggersM) {
        DDLTriggersM->setItems(ddlNames);
        DDLTriggersM->setInactiveItems(ddlInactive);
    }
}

void Database::loadIndexCollections(ProgressIndicator* progressIndicator)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    std::string sql =
        "select a.rdb$index_name, a.rdb$index_inactive, "
        " case when exists ("
        "   select 1 from rdb$relation_constraints b"
        "   where b.rdb$index_name = a.rdb$index_name"
        " ) then 1 else 0 end "
        "from rdb$indices a "
        "where (a.rdb$system_flag = 0 or a.rdb$system_flag is null) "
        "order by 1";

    fr::IStatementPtr& st = loader->getStatement(sql);
    st->execute();

    wxArrayString allNames, allInactive;
    wxArrayString sysNames, sysInactive;

    while (st->fetch())
    {
        checkProgressIndicatorCanceled(progressIndicator);
        wxString name(std2wxIdentifier(st->getString(0), converter));
        bool inactive = (!st->isNull(1) && st->getInt32(1) == 1);
        bool isConstraintIndex = (!st->isNull(2) && st->getInt32(2) == 1);

        allNames.push_back(name);
        if (inactive)
            allInactive.push_back(name);
        if (isConstraintIndex)
        {
            sysNames.push_back(name);
            if (inactive)
                sysInactive.push_back(name);
        }
    }

    if (indicesM)
    {
        indicesM->setItems(allNames);
        indicesM->setInactiveItems(allInactive);
    }
    if (sysIndicesM)
    {
        sysIndicesM->setItems(sysNames);
        sysIndicesM->setInactiveItems(sysInactive);
    }
    if (usrIndicesM)
    {
        usrIndicesM->setItems(allNames);
        usrIndicesM->setInactiveItems(allInactive);
    }
}

void Database::loadCollections(ProgressIndicator* progressIndicator)
{
    // use a small helper to cut down on the repetition...
    struct ProgressIndicatorHelper
    {
    private:
        ProgressIndicator* progressIndicatorM;
    public:
        ProgressIndicatorHelper(ProgressIndicator* progressIndicator)
            : progressIndicatorM(progressIndicator) {}
        void init(wxString collectionName, int stepsTotal, int currentStep)
        {
            if (progressIndicatorM)
            {
                wxString msg(wxString::Format(_("Loading %s..."),
                    collectionName.c_str()));
                progressIndicatorM->initProgress(msg, stepsTotal,currentStep, 1);
            }
        }
    };

    const int collectionCount = 18;
    std::string loadStmt;
    ProgressIndicatorHelper pih(progressIndicator);

    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    SubjectLocker lock(this);

    pih.init(_("Relations (Tables, Views, etc.)"), collectionCount, 0);
    loadRelationCollections(progressIndicator);

    pih.init(_("procedures"), collectionCount, 1);
    proceduresM->load(progressIndicator);

    pih.init(_("Triggers (DML, DB, DDL)"), collectionCount, 2);
    loadTriggerCollections(progressIndicator);

    pih.init(_("roles"), collectionCount, 3);
    rolesM->load(progressIndicator);

    pih.init(_("system roles"), collectionCount, 4);
    sysRolesM->load(progressIndicator);

    pih.init(_("domains"), collectionCount, 5);
    userDomainsM->load(progressIndicator);

    if (getODSVersion().isFB30OrHigher()) {
        pih.init(_("functions SQL"), collectionCount, 6);
        functionSQLsM->load(progressIndicator);
    }

    pih.init(_("functions UDF"), collectionCount, 7);
    UDFsM->load(progressIndicator);

    pih.init(_("generators"), collectionCount, 8);
    generatorsM->load(progressIndicator);

    pih.init(_("exceptions"), collectionCount, 9);
    exceptionsM->load(progressIndicator);

    if (getODSVersion().isFB30OrHigher()) {
        pih.init(_("packages"), collectionCount, 10);
        packagesM->load(progressIndicator);

        pih.init(_("system packages"), collectionCount, 11);
        sysPackagesM->load(progressIndicator);
    }

    pih.init(_("system domains"), collectionCount, 12);
    sysDomainsM->load(progressIndicator);

    pih.init(_("indexes"), collectionCount, 13);
    loadIndexCollections(progressIndicator);

    if (getODSVersion().isFB30OrHigher()) {
        pih.init(_("users"), collectionCount, 16);
        usersM->load(progressIndicator);
    }

    pih.init(_("CharacterSet"), collectionCount, 17);
    characterSetsM->load(progressIndicator);

    pih.init(_("User Collations"), collectionCount, 17);
    collationsM->load(progressIndicator);

    setChildrenLoaded(true);
}

void Database::loadDatabaseInfoFromEngine()
{
    fr::DatabaseInfoData data;
    databaseDAL_M->getInfo(&data);

    databaseInfoM.load(data);
    databaseODSVersionM.load(data);
}

void Database::loadDatabaseInfoFromRDBDatabase()
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);

    // load database charset
    std::string stmt = "select rdb$character_set_name, current_user, current_role, ";
    stmt += getODSVersion().isFB30OrHigher() ? " rdb$linger, " : " null, ";
    stmt += getODSVersion().isFB40OrHigher() ? " rdb$sql_security   " : " null  ";
    stmt += " from rdb$database ";
    fr::IStatementPtr& st1 = loader->getStatement(stmt);

    st1->execute();
    if (st1->fetch())
    {
        std::string s = st1->getString(0);
        databaseCharsetM = std2wxIdentifier(s, getCharsetConverter());
        s = st1->getString(1);
        connectionUserM = std2wxIdentifier(s, getCharsetConverter());
        s = st1->getString(2);
        connectionRoleM = std2wxIdentifier(s, getCharsetConverter());
        if (connectionRoleM == "NONE")
            connectionRoleM.clear();
        if (!st1->isNull(3))
            lingerM = st1->getInt32(3);
        else
            lingerM = 0;
        if (!st1->isNull(4))
        {
            bool b = st1->getBool(4);
            sqlSecurityM = wxString(b ? "SQL SECURITY DEFINER" : "SQL SECURITY INVOKER");
        }
        else
            sqlSecurityM.clear();
    }
}

wxArrayString Database::loadIdentifiers(const wxString& loadStatement,
    ProgressIndicator* progressIndicator)
{
    MetadataLoader* loader = getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        wx2std(loadStatement, getCharsetConverter()));
    st1->execute();

    wxArrayString names;
    while (st1->fetch())
    {
        checkProgressIndicatorCanceled(progressIndicator);
        if (!st1->isNull(0))
        {
            std::string s = st1->getString(0);
            names.push_back(std2wxIdentifier(s, converter));
        }
    }
    return names;
}

void Database::disconnect()
{
    if (connectedM)
    {
        if (metadataLoaderM)
            metadataLoaderM->releaseStatements();
        databaseDAL_M->disconnect();
        setDisconnected();
    }
}

void Database::setDisconnected()
{
    delete metadataLoaderM;
    metadataLoaderM = 0;
    resetCredentials();     // "forget" temporary username/password
    connectedM = false;
    securityStatusCachedM = false;
    securityStatusHasAuthMethodM = false;
    resetPendingLoadData();

    // remove entire DBH beneath
    userDomainsM.reset();
    sysDomainsM.reset();
    functionSQLsM.reset();
    generatorsM.reset();
    proceduresM.reset();
    rolesM.reset();
    tablesM.reset();
    sysTablesM.reset();
    GTTablesM.reset();
    DMLtriggersM.reset();
    UDFsM.reset();
    viewsM.reset();
    exceptionsM.reset();
    packagesM.reset();
    sysPackagesM.reset();
    DBTriggersM.reset();
    DDLTriggersM.reset();
    indicesM.reset();
    sysIndicesM.reset();
    usrIndicesM.reset();
    characterSetsM.reset();
    collationsM.reset();
    clearTimezones(true);

    if (ServerPtr s = getServer())
        s->notifyObservers();
    notifyObservers();
}

bool Database::isConnected() const
{
    return connectedM;
}

MetadataLoader* Database::getMetadataLoader()
{
    if (metadataLoaderM == 0)
        metadataLoaderM = new MetadataLoader(*this, 32);
    return metadataLoaderM;
}

bool Database::getChildren(std::vector<MetadataItem*>& temp)
{
    if (!connectedM)
        return false;

    getCollections(temp, true);
    return true;
}

DomainsPtr Database::getDomains()
{
    wxASSERT(userDomainsM);
    userDomainsM->ensureChildrenLoaded();
    return userDomainsM;
}

SysDomainsPtr Database::getSysDomains()
{
    wxASSERT(sysDomainsM);
    sysDomainsM->ensureChildrenLoaded();
    return sysDomainsM;
}

ExceptionsPtr Database::getExceptions()
{
    wxASSERT(exceptionsM);
    exceptionsM->ensureChildrenLoaded();
    return exceptionsM;
}

UDFsPtr Database::getUDFs()
{
    wxASSERT(UDFsM);
    UDFsM->ensureChildrenLoaded();
    return UDFsM;
}

UsersPtr Database::getUsers()
{
    wxASSERT(usersM);
    usersM->ensureChildrenLoaded();
    return usersM;
}

UsrIndicesPtr Database::getUsrIndices()
{
    wxASSERT(usrIndicesM);
    usrIndicesM->ensureChildrenLoaded();
    return usrIndicesM;
}

FunctionSQLsPtr Database::getFunctionSQLs()
{
    wxASSERT(functionSQLsM);
    functionSQLsM->ensureChildrenLoaded();
    return functionSQLsM;
}

GeneratorsPtr Database::getGenerators()
{
    wxASSERT(generatorsM);
    generatorsM->ensureChildrenLoaded();
    return generatorsM;
}

IndicesPtr Database::getIndices()
{
    wxASSERT(indicesM);
    indicesM->ensureChildrenLoaded();
    return indicesM;
}

PackagesPtr Database::getPackages()
{
    wxASSERT(packagesM);
    packagesM->ensureChildrenLoaded();
    return packagesM;
}

SysPackagesPtr Database::getSysPackages()
{
    wxASSERT(sysPackagesM);
    sysPackagesM->ensureChildrenLoaded();
    return sysPackagesM;
}

ProceduresPtr Database::getProcedures()
{
    wxASSERT(proceduresM);
    proceduresM->ensureChildrenLoaded();
    return proceduresM;
}

RolesPtr Database::getRoles()
{
    wxASSERT(rolesM);
    rolesM->ensureChildrenLoaded();
    return rolesM;
}

SysIndicesPtr Database::getSysIndices()
{
    wxASSERT(sysIndicesM);
    sysIndicesM->ensureChildrenLoaded();
    return sysIndicesM;
}

SysRolesPtr Database::getSysRoles()
{
    wxASSERT(sysRolesM);
    sysRolesM->ensureChildrenLoaded();
    return sysRolesM;
}

SysTablesPtr Database::getSysTables()
{
    wxASSERT(sysTablesM);
    sysTablesM->ensureChildrenLoaded();
    return sysTablesM;
}

GTTablesPtr Database::getGTTables()
{
    wxASSERT(GTTablesM);
    GTTablesM->ensureChildrenLoaded();
    return GTTablesM;
}

TablesPtr Database::getTables()
{
    wxASSERT(tablesM);
    tablesM->ensureChildrenLoaded();
    return tablesM;
}

ReplicationPtr Database::getReplication()
{
    wxASSERT(replicationM);
    replicationM->ensureChildrenLoaded();
    return replicationM;
}

SchemasPtr Database::getSchemas()
{
    wxASSERT(schemasM);
    schemasM->ensureChildrenLoaded();
    return schemasM;
}

DMLTriggersPtr Database::getDMLTriggers()
{
    wxASSERT(DMLtriggersM);
    DMLtriggersM->ensureChildrenLoaded();
    return DMLtriggersM;
}

CharacterSetsPtr Database::getCharacterSets()
{
    wxASSERT(characterSetsM);
    characterSetsM->ensureChildrenLoaded();
    return characterSetsM;
}

CollationsPtr Database::getCollations()
{
    wxASSERT(collationsM);
    collationsM->ensureChildrenLoaded();
    return collationsM;
}

DBTriggersPtr Database::getDBTriggers()
{
    wxASSERT(DBTriggersM);
    DBTriggersM->ensureChildrenLoaded();
    return DBTriggersM;
}
DDLTriggersPtr Database::getDDLTriggers()
{
    wxASSERT(DDLTriggersM);
    DDLTriggersM->ensureChildrenLoaded();
    return DDLTriggersM;
}
ViewsPtr Database::getViews()
{
    wxASSERT(viewsM);
    viewsM->ensureChildrenLoaded();
    return viewsM;
}

// returns vector of all subitems
void Database::getCollections(std::vector<MetadataItem*>& temp, bool system)
{
    if (!isConnected())
        return;

    ensureChildrenLoaded();

    if (getTreeObjectOrder() == 1)
    {
        // Firebird DDL / logical order
        if (getODSVersion().isFB60OrHigher())
            temp.push_back(schemasM.get());
        temp.push_back(userDomainsM.get());
        temp.push_back(tablesM.get());
        if (getODSVersion().isFB21OrHigher())
            temp.push_back(GTTablesM.get());

        if (showOneNodeIndices() && showSystemIndices())
            temp.push_back(indicesM.get());
        else
            temp.push_back(usrIndicesM.get());

        temp.push_back(viewsM.get());
        temp.push_back(DMLtriggersM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(DDLTriggersM.get());
        if (getODSVersion().isFB21OrHigher())
            temp.push_back(DBTriggersM.get());
        temp.push_back(proceduresM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(functionSQLsM.get());
        temp.push_back(UDFsM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(packagesM.get());
        temp.push_back(generatorsM.get());
        temp.push_back(exceptionsM.get());
        temp.push_back(collationsM.get());
        if (getODSVersion().isFB40OrHigher())
            temp.push_back(replicationM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(usersM.get());
        temp.push_back(rolesM.get());

        // Only push back system objects when they should be shown
        if (system && showSystemDomains())
            temp.push_back(sysDomainsM.get());
        if (system && showSystemTables())
            temp.push_back(sysTablesM.get());
        if (system && showSystemIndices() && !showOneNodeIndices())
            temp.push_back(sysIndicesM.get());
        if (getODSVersion().isFB30OrHigher())
        {
            if (system && showSystemPackages())
                temp.push_back(sysPackagesM.get());
        }
        if (system && showSystemRoles())
            temp.push_back(sysRolesM.get());
    }
    else
    {
        // Context-grouped alphabetical order
        temp.push_back(collationsM.get());
        temp.push_back(userDomainsM.get());
        temp.push_back(exceptionsM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(functionSQLsM.get());

        if (showOneNodeIndices() && showSystemIndices())
            temp.push_back(indicesM.get());
        else
            temp.push_back(usrIndicesM.get());

        if (getODSVersion().isFB30OrHigher())
            temp.push_back(packagesM.get());
        temp.push_back(proceduresM.get());
        if (getODSVersion().isFB40OrHigher())
            temp.push_back(replicationM.get());
        temp.push_back(rolesM.get());
        if (getODSVersion().isFB60OrHigher())
            temp.push_back(schemasM.get());
        temp.push_back(generatorsM.get());

        // Only push back system objects when they should be shown
        if (system && showSystemDomains())
            temp.push_back(sysDomainsM.get());
        if (system && showSystemIndices() && !showOneNodeIndices())
            temp.push_back(sysIndicesM.get());
        if (getODSVersion().isFB30OrHigher())
        {
            if (system && showSystemPackages())
                temp.push_back(sysPackagesM.get());
        }
        if (system && showSystemRoles())
            temp.push_back(sysRolesM.get());
        if (system && showSystemTables())
            temp.push_back(sysTablesM.get());

        temp.push_back(tablesM.get());
        if (getODSVersion().isFB21OrHigher())
            temp.push_back(GTTablesM.get());
        if (getODSVersion().isFB21OrHigher())
            temp.push_back(DBTriggersM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(DDLTriggersM.get());
        temp.push_back(DMLtriggersM.get());
        temp.push_back(UDFsM.get());
        if (getODSVersion().isFB30OrHigher())
            temp.push_back(usersM.get());
        temp.push_back(viewsM.get());
    }
}

void Database::loadChildren()
{
    // TODO: show progress dialog while reloading child object collections?
    loadCollections(0);
}

void Database::lockChildren()
{
    if (isConnected())
    {
        userDomainsM->lockSubject();
        sysDomainsM->lockSubject();
        exceptionsM->lockSubject();
        functionSQLsM->lockSubject();
        generatorsM->lockSubject();
        packagesM->lockSubject();
        sysPackagesM->lockSubject();
        proceduresM->lockSubject();
        rolesM->lockSubject();
        tablesM->lockSubject();
        sysTablesM->lockSubject();
        GTTablesM->lockSubject();
        DMLtriggersM->lockSubject();
        DBTriggersM->lockSubject();
        DDLTriggersM->lockSubject();
        UDFsM->lockSubject();
        viewsM->lockSubject();
        indicesM->lockSubject();
        sysIndicesM->lockSubject();
        usrIndicesM->lockSubject();
        characterSetsM->lockSubject();
        collationsM->lockSubject();
    }
}

void Database::unlockChildren()
{
    // unlock in reverse order of locking - that way domains will still
    // be locked when relation and procedure updates happen - that way not
    // every added domain will cause all collection observers to update
    if (isConnected())
    {
        usrIndicesM->unlockSubject();
        sysIndicesM->unlockSubject();
        indicesM->unlockSubject();
        viewsM->unlockSubject();
        UDFsM->unlockSubject();
        DDLTriggersM->unlockSubject();
        DBTriggersM->unlockSubject();
        DMLtriggersM->unlockSubject();
        GTTablesM->unlockSubject();
        sysTablesM->unlockSubject();
        tablesM->unlockSubject();
        rolesM->unlockSubject();
        proceduresM->unlockSubject();
        sysPackagesM->unlockSubject();
        packagesM->unlockSubject();
        generatorsM->unlockSubject();
        functionSQLsM->unlockSubject();
        exceptionsM->unlockSubject();
        sysDomainsM->unlockSubject();
        userDomainsM->unlockSubject();
        characterSetsM->unlockSubject();
        collationsM->unlockSubject();
    }
}

wxString Database::getPath() const
{
    return pathM;
}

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

int Database::getSqlDialect() const
{
    return dialectM;
}

wxString Database::getDatabaseCharset() const
{
    return databaseCharsetM;
}

wxString Database::getConnectionCharset() const
{
    if (connectionCredentialsM)
        return connectionCredentialsM->getCharset();
    else
        return credentialsM.getCharset();
}

wxString Database::getConnectionInfoString() const
{
    wxString username(getUsername());
    if (authenticationModeM.getIgnoreUsernamePassword())
    {
        if (connectedM)
        {
            username = "[" + connectionUserM;
            if (!connectionRoleM.empty())
                username += " (" + connectionRoleM + ")";
            username += "]";
        }
        else
            username = _("[Trusted user]");
    }
    return wxString(username + "@" + getConnectionString() + " (")
        + getConnectionCharset() + ")";
}

bool Database::usesDifferentConnectionCharset() const
{
    wxString charset(getConnectionCharset().Upper());
    if (databaseCharsetM.empty() && charset == "NONE")
        return false;
    return (charset.compare(databaseCharsetM.Upper()) != 0);
}

wxString Database::getUsername() const
{
    if (connectionCredentialsM)
        return connectionCredentialsM->getUsername();
    else
        return credentialsM.getUsername();
}

wxString Database::getRawPassword() const
{
    if (connectionCredentialsM)
        return connectionCredentialsM->getPassword();
    else
        return credentialsM.getPassword();
}

wxString Database::getDecryptedPassword() const
{
    // if we already have an established connection return that password
    if (databaseDAL_M->isConnected())
        return wxString::FromUTF8(databaseDAL_M->getUserPassword().c_str());

    // temporary connection
    if (connectionCredentialsM)
        return connectionCredentialsM->getPassword();
    wxString raw = credentialsM.getPassword();
    if (raw.IsEmpty())
        return wxEmptyString;

    if (authenticationModeM.getUseEncryptedPassword())
        return decryptPassword(raw, getUsername() + getConnectionString());
    else if (authenticationModeM.getUseSecretStore())
    {
        wxString password;
        if (loadPasswordFromSecretStore(getConnectionString(), getUsername(), password))
            return password;
        return wxEmptyString;
    }
    else
        return raw;
}

DatabaseAuthenticationMode& Database::getAuthenticationMode()
{
    return authenticationModeM;
}

wxString Database::getRole() const
{
    if (connectionCredentialsM)
        return connectionCredentialsM->getRole();
    else
        return credentialsM.getRole();
}

wxString Database::getCryptKeyData() const
{
    if (connectionCredentialsM)
        return connectionCredentialsM->getCryptKeyData();
    else
        return credentialsM.getCryptKeyData();
}


fr::IDatabasePtr Database::getDALDatabase() const
{
    return databaseDAL_M;
}

void Database::setPath(const wxString& value)
{
    pathM = value;
}

void Database::setClientLibrary(const wxString& value)
{
    clientLibraryM = value;
}

void Database::setConnectionCharset(const wxString& value)
{
    if (connectionCredentialsM)
        connectionCredentialsM->setCharset(value);
    else
        credentialsM.setCharset(value);
}

void Database::setUsername(const wxString& value)
{
    if (connectionCredentialsM)
        connectionCredentialsM->setUsername(value);
    else
        credentialsM.setUsername(value);
}

void Database::setRawPassword(const wxString& value)
{
    if (connectionCredentialsM)
        connectionCredentialsM->setPassword(value);
    else
        credentialsM.setPassword(value);
}

void Database::setEncryptedPassword(const wxString& value)
{
    // temporary credentials -> use password as entered
    if (connectionCredentialsM)
    {
        connectionCredentialsM->setPassword(value);
        return;
    }

    // password must not be empty to be encrypted

    if (authenticationModeM.getUseEncryptedPassword() && !value.empty())
    {
        credentialsM.setPassword(
            encryptPassword(value, getUsername() + getConnectionString()));
    }
    else if (authenticationModeM.getUseSecretStore() && !value.empty())
    {
        savePasswordInSecretStore(getConnectionString(), getUsername(), value);
        credentialsM.setPassword(wxEmptyString);
    }
    else
    {
        credentialsM.setPassword(value);
    }
}

void Database::setRole(const wxString& value)
{
    if (connectionCredentialsM)
        connectionCredentialsM->setRole(value);
    else
        credentialsM.setRole(value);
}

void Database::setCryptKeyData(const wxString& value)
{
    if (connectionCredentialsM)
        connectionCredentialsM->setCryptKeyData(value);
    else
        credentialsM.setCryptKeyData(value);
}

const wxString Database::getTypeName() const
{
    return "DATABASE";
}

void Database::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitDatabase(*this);
}

ServerPtr Database::getServer() const
{
    return serverM.lock();
}

void Database::setServer(ServerPtr server)
{
    wxASSERT(server);
    serverM = server;
    setParent(server.get());
}

wxString Database::getConnectionString() const
{
    ServerPtr s = getServer();
    if (s)
    {
        wxString serverConnStr = s->getConnectionString();
        if (!serverConnStr.empty())
            return serverConnStr + ":" + pathM;
    }
    return pathM;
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

/* static */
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

const wxString Database::getId() const
{
    if (idM == 0)
        idM = getUniqueId();
    wxString result = wxString::Format("%d", idM);
    return result;
}

unsigned uniqueDatabaseId = 1;

void Database::setId(unsigned id)
{
    idM = id;
    // generator to be higher than ids of existing databases
    if (id >= uniqueDatabaseId)
        uniqueDatabaseId = id + 1;
}

/*static*/
unsigned Database::getUniqueId()
{
    return uniqueDatabaseId++;
}

/*static*/
unsigned Database::getUIDGeneratorValue()
{
    return uniqueDatabaseId;
}

/*static*/
void Database::setUIDGeneratorValue(unsigned value)
{
    uniqueDatabaseId = value;
}

const DatabaseInfo& Database::getInfo(bool includeActiveTransactions)
{
    try
    {
        wxLongLong millisNow = ::wxGetLocalTimeMillis();
        // reload database information when it is older than 1000 milliseconds
        // value may jump or even actually decrease, for instance on timezone
        // change or when daylight saving time ends...
        wxLongLong millisDelta = millisNow - databaseInfoLoadedM;
        bool stale = (millisDelta >= 1000 || millisDelta <= -1000);
        if (stale)
        {
            databaseInfoLoadedM = millisNow;
            databaseInfoHasActiveTransactionsM = false;
            loadDatabaseInfoFromEngine();
        }
        if (includeActiveTransactions
            && (stale || !databaseInfoHasActiveTransactionsM)
            && databaseDAL_M)
        {
            std::vector<fr::TransactionInfo> activeTxs;
            databaseDAL_M->getActiveTransactions(activeTxs);
            databaseInfoM.setActiveTransactions(activeTxs);
            databaseInfoHasActiveTransactionsM = true;
        }
    }
    catch (...)
    {
        // Suppress errors (e.g. silent connection loss).
        // Returning the cached databaseInfoM allows UI menu updates and checks
        // (like ODS version checks) to complete successfully so the Reconnect menu
        // item can be displayed and selected.
    }
    return databaseInfoM;
}

const DatabaseODSVersion& Database::getODSVersion() const
{
    return databaseODSVersionM;
}

void Database::loadProperties()
{
    MetadataItem::loadProperties();
    if (isConnected() && databaseDAL_M)
    {
        try
        {
            loadDatabaseInfoFromEngine();
            loadDatabaseInfoFromRDBDatabase();
        }
        catch (...)
        {
        }
    }
    setPropertiesLoaded(true);
}

void Database::reloadInfo()
{
    loadDatabaseInfoFromEngine();
    loadDatabaseInfoFromRDBDatabase();
    notifyObservers();
}

bool Database::showSystemCharacterSet()
{
    const wxString SHOW_SYSCHARACTERSET = "ShowSystemCharacterSet";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSCHARACTERSET, b))
        b = config().get(SHOW_SYSCHARACTERSET, false);
    
    return b;
}

bool Database::showSystemIndices()
{
    const wxString SHOW_SYSINDICES = "ShowSystemIndices";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSINDICES, b))
        b = config().get(SHOW_SYSINDICES, false);

    return b;
}

bool Database::showSystemDomains()
{
    const wxString SHOW_SYSDOMAINS = "ShowSystemDomains";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSDOMAINS, b))
        b = config().get(SHOW_SYSDOMAINS, false);

    return b;
}

bool Database::showSystemPackages()
{
    if (!getODSVersion().isFB30OrHigher())
        return false;

    const wxString SHOW_SYSPACKAGES = "ShowSystemPackages";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSPACKAGES, b))
        b = config().get(SHOW_SYSPACKAGES, false);

    return b;
}

bool Database::showSystemRoles()
{
    if (!getODSVersion().isFB21OrHigher())
        return false;

    const wxString SHOW_SYSROLES = "ShowSystemRoles";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSROLES, b))
        b = config().get(SHOW_SYSROLES, false);

    return b;
}

bool Database::showSystemTables()
{
    const wxString SHOW_SYSTABLES = "ShowSystemTables";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_SYSTABLES, b))
        b = config().get(SHOW_SYSTABLES, false);

    return b;
}

bool Database::showOneNodeIndices()
{
    const wxString SHOW_ONENODEINDICES = "ShowOneNodeIndices";

    bool b;
    if (!DatabaseConfig(this, config()).getValue(SHOW_ONENODEINDICES, b))
        b = config().get(SHOW_ONENODEINDICES, true);

    return b;
}

int Database::getTreeObjectOrder()
{
    const wxString TREE_OBJECT_ORDER = "TreeObjectOrder";

    int order = 0;
    if (!DatabaseConfig(this, config()).getValue(TREE_OBJECT_ORDER, order))
        order = config().get(TREE_OBJECT_ORDER, 0);

    return order;
}

wxString mapConnectionCharsetToSystemCharset(const wxString& connectionCharset)
{
    wxString charset(connectionCharset.Upper().Trim(true).Trim(false));

    // fixes hang when character set name empty (invalid encoding is returned)
    if (charset.empty())
        charset = "NONE";

    // Firebird charsets WIN125X need to be replaced with either
    // WINDOWS125X or CP125X - we take the latter
    if (charset.Mid(0, 5) == "WIN12")
        return "CP12" + charset.Mid(5);

    // Firebird charsets ISO8859_X
    if (charset.Mid(0, 8) == "ISO8859_")
        return "ISO-8859-" + charset.Mid(8);

    // all other mappings need to be added here...
    struct CharsetMapping { wxString connCS; wxString convCS; };
    static const CharsetMapping mappings[] = {
        { "UTF8", "UTF-8" }, { "UNICODE_FSS", "UTF-8" }
    };
    int mappingCount = sizeof(mappings) / sizeof(CharsetMapping);
    for (int i = 0; i < mappingCount; i++)
    {
        if (mappings[i].connCS == charset)
            return mappings[i].convCS;
    }

    return charset;
}

void Database::createCharsetConverter()
{
    charsetConverterM.reset();

    wxString cs(mapConnectionCharsetToSystemCharset(getConnectionCharset()));
    wxFontEncoding fe = wxFontMapperBase::Get()->CharsetToEncoding(cs, false);
    if (fe != wxFONTENCODING_SYSTEM)
        charsetConverterM.reset(new wxCSConv(fe));
}

wxMBConv* Database::getCharsetConverter() const
{
    if (wxMBConv* conv = charsetConverterM.get())
        return conv;
    return wxConvCurrent;
}

void Database::getConnectedUsers(wxArrayString& users) const
{
    if (databaseDAL_M->isConnected())
    {
        std::vector<std::string> userNames;
        databaseDAL_M->getConnectedUsers(userNames);

        // replace multiple occurences of same user name by "username (N)"
        std::map<std::string, size_t> counts;
        for (std::vector<std::string>::const_iterator it = userNames.begin();
            it != userNames.end(); ++it)
        {
            if (!it->empty() && *it != "Cache Writer" && *it != "Garbage Collector")
                counts[*it] += 1;
        }

        for (std::map<std::string, size_t>::iterator it = counts.begin();
            it != counts.end(); ++it)
        {
            wxString name((*it).first);
            if ((*it).second > 1)
                name += wxString::Format(" (%zu)", (*it).second);
            users.Add(name);
        }
    }
}

void Database::getCompiledStatementInfo(std::vector<fr::CompiledStatementInfo>& statements) const
{
    statements.clear();
    if (databaseDAL_M && databaseDAL_M->isConnected())
    {
        databaseDAL_M->getCompiledStatementInfo(statements);
    }
}

int Database::getLinger() const
{
    return lingerM;
}

wxString Database::getSqlSecurity()
{
    return sqlSecurityM;
}

void Database::checkConnected(const wxString& operation) const
{
    if (!connectedM)
    {
        throw FRError(wxString::Format(_("Operation \"%s\" not allowed on a disconnected database."),
            operation.c_str()));
    }
}

void Database::loadDefaultTimezone()
{
    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        if (defaultTimezonesLoadedM)
            return;
    }

    MetadataLoader* loader = getMetadataLoader();
    wxMBConv* converter = getCharsetConverter();
    std::string tzName;
    int tzId;

    // RDB$TIME_ZONES is available on Firebird 4 (ODS Ver 13) or higher
    if (!getODSVersion().isFB40OrHigher())
    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        defaultTimezoneM.name.clear();
        defaultTimezoneM.id = 0;
        defaultTimezonesLoadedM = true;
        return;
    }

    // Session Timezone
    try
    {
        fr::IStatementPtr& st1 = loader->getStatement(
            "select z.RDB$TIME_ZONE_ID, "
            "       z.RDB$TIME_ZONE_NAME "
            "from RDB$TIME_ZONES z "
            "where z.RDB$TIME_ZONE_NAME = RDB$GET_CONTEXT('SYSTEM', 'SESSION_TIMEZONE');");

        st1->execute();
        if (st1->fetch())
        {
            tzId = st1->getInt32(0);
            tzName = st1->getString(1);

            std::lock_guard<std::mutex> lock(timezoneDataMutexM);
            defaultTimezoneM.id = tzId;
            defaultTimezoneM.name = std2wxIdentifier(tzName, converter);
        }
    }
    catch (...)
    {
    }

    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        defaultTimezonesLoadedM = true;
    }
}

void Database::clearTimezones(bool clearDefaultTimezone)
{
    std::lock_guard<std::mutex> lock(timezoneDataMutexM);
    for (auto* tz : timezonesM)
    {
        delete tz;
    }
    timezonesM.clear();
    timezonesCacheM.clear();
    timezonesLoadedM = false;
    if (clearDefaultTimezone)
    {
        defaultTimezoneM.name.clear();
        defaultTimezoneM.id = 0;
        defaultTimezonesLoadedM = false;
    }
}

void Database::loadTimezones()
{
    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        if (timezonesLoadedM)
            return;
    }

    MetadataLoader* loader = getMetadataLoader();
    wxMBConv* converter = getCharsetConverter();
    std::string tzName;
    int tzId;
    TimezoneInfo* tzItm;

    // RDB$TIME_ZONES is available on Firebird 4 (ODS Ver 13) or higher
    if (!getODSVersion().isFB40OrHigher())
    {
        clearTimezones(false);
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        timezonesLoadedM = true;
        return;
    }

    fr::IStatementPtr& st1 = loader->getStatement(
        "select z.RDB$TIME_ZONE_ID, "
        "       z.RDB$TIME_ZONE_NAME "
        "from RDB$TIME_ZONES z");

    st1->execute();
    std::vector<TimezoneInfo*> loadedTimezones;

    try
    {
        while (st1->fetch())
        {
            tzId = st1->getInt32(0);
            tzName = st1->getString(1);

            tzItm = new TimezoneInfo;
            tzItm->id = tzId;
            tzItm->name = std2wxIdentifier(tzName, converter);
            loadedTimezones.push_back(tzItm);
        }
    }
    catch (...)
    {
        for (auto* tz : loadedTimezones)
        {
            delete tz;
        }
        throw;
    }

    std::vector<TimezoneInfo*> oldTimezones;
    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        oldTimezones.swap(timezonesM);
        timezonesM.swap(loadedTimezones);
        timezonesCacheM.clear();
        timezonesLoadedM = true;
    }
    for (auto* tz : oldTimezones)
    {
        delete tz;
    }
}

TimezoneInfo Database::getDefaultTimezone()
{
    loadDefaultTimezone();
    std::lock_guard<std::mutex> lock(timezoneDataMutexM);
    return defaultTimezoneM;
}

wxString Database::getTimezoneName(int timezone)
{
    // Check the decoded-name cache first (avoids both vector scan and API call
    // on repeated lookups of the same ID, e.g. during grid rendering).
    {
        std::lock_guard<std::mutex> lock(timezoneDataMutexM);
        auto cacheIt = timezonesCacheM.find(timezone);
        if (cacheIt != timezonesCacheM.end())
            return cacheIt->second;

        // Look up in metadata loaded from RDB$TIME_ZONES.
        for (const auto* tz : timezonesM)
        {
            if (tz->id != timezone)
                continue;
            timezonesCacheM[timezone] = tz->name;
            return tz->name;
        }
    }

    // Fallback: ask the Firebird client to decode the ID (handles offset-based
    // timezone IDs that are not present in RDB$TIME_ZONES, e.g. "+02:00").
    try
    {
        std::string tzName;
        if (auto dalDb = getDALDatabase())
        {
            tzName = dalDb->getTimezoneName(timezone);
            if (!tzName.empty())
            {
                wxString result = wxString::FromUTF8(tzName.c_str());
                std::lock_guard<std::mutex> lock(timezoneDataMutexM);
                timezonesCacheM[timezone] = result;
                return result;
            }
        }
    }
    catch (const std::exception& ex)
    {
        wxLogDebug("Could not decode time zone id %d: %s", timezone, ex.what());
    }
    catch (...)
    {
        wxLogDebug("Could not decode time zone id %d", timezone);
    }

    // not found
    return wxString::Format("TZ %d", timezone);
}

namespace
{
bool isEngineVersionAtLeast(const std::string& version,
    int reqMajor, int reqMinor, int reqPatch)
{
    int parts[3] = { 0, 0, 0 };
    size_t pos = 0;
    while (pos < version.size() && version[pos] == ' ')
        ++pos;

    for (int i = 0; i < 3; ++i)
    {
        if (pos >= version.size()
            || version[pos] < '0' || version[pos] > '9')
        {
            if (i == 0)
                return false;
            break;
        }

        int val = 0;
        while (pos < version.size()
            && version[pos] >= '0' && version[pos] <= '9')
        {
            const int digit = version[pos] - '0';
            if (val <= (std::numeric_limits<int>::max() - digit) / 10)
                val = val * 10 + digit;
            else
                val = std::numeric_limits<int>::max();
            ++pos;
        }
        parts[i] = val;

        if (pos < version.size() && version[pos] == '.')
            ++pos;
        else
            break;
    }

    if (parts[0] != reqMajor)
        return parts[0] > reqMajor;
    if (parts[1] != reqMinor)
        return parts[1] > reqMinor;
    return parts[2] >= reqPatch;
}
} // anonymous namespace

DatabaseSecurityStatus Database::getCachedSecurityProtocolStatus(
    bool includeAuthMethod)
{
    if (!isConnected())
        return getSecurityProtocolStatus(includeAuthMethod);
    if (!securityStatusCachedM
        || (includeAuthMethod && !securityStatusHasAuthMethodM))
    {
        securityStatusCacheM = getSecurityProtocolStatus(includeAuthMethod);
        securityStatusCachedM = true;
        securityStatusHasAuthMethodM = includeAuthMethod;
    }
    return securityStatusCacheM;
}

DatabaseSecurityStatus Database::getSecurityProtocolStatus(
    bool includeAuthMethod)
{
    DatabaseSecurityStatus status;
    status.wireEncryption = _("Disabled / Standard");
    status.authPlugin = _("SRP / Legacy");
    status.remoteProtocol = _("TCPv4");
    status.remoteAddress = _("Local / Connected");

    if (!isConnected())
        return status;

    try
    {
        auto dalDb = getDALDatabase();
        if (dalDb && dalDb->isConnected())
        {
            const bool isFB21 = getODSVersion().isFB21OrHigher();
            const bool isFB30 = getODSVersion().isFB30OrHigher();
            const bool isFB40 = getODSVersion().isFB40OrHigher();

            if (!isFB21)
            {
                status.wireEncryption = _("N/A");
                status.authPlugin = _("Legacy");
                return status;
            }

            auto tr = dalDb->createTransaction();
            tr->setAccessMode(fr::TransactionAccessMode::Read);
            tr->start();

            // Read the connection details from the SYSTEM context of the
            // current attachment. Unlike MON$ATTACHMENTS this does not make
            // the server build a monitoring snapshot of all attachments,
            // which can take a very long time on a busy server (issue #822).
            // WIRE_ENCRYPTED exists since Firebird 3.0.4, so it is read in
            // the same statement only for Firebird 4.0 and later.
            std::string stmt =
                "SELECT RDB$GET_CONTEXT('SYSTEM', 'NETWORK_PROTOCOL'), "
                "RDB$GET_CONTEXT('SYSTEM', 'CLIENT_ADDRESS'), "
                "RDB$GET_CONTEXT('SYSTEM', 'ENGINE_VERSION'), ";
            stmt += isFB40 ? "RDB$GET_CONTEXT('SYSTEM', 'WIRE_ENCRYPTED')"
                : "NULL";
            stmt += " FROM RDB$DATABASE;";

            auto st = dalDb->createStatement(tr);
            st->prepare(stmt);
            st->execute();
            if (st->fetch())
            {
                const bool hasRemoteProtocol = !st->isNull(0) && !st->getString(0).empty();
                status.remoteProtocol = hasRemoteProtocol
                    ? wxString::FromUTF8(st->getString(0).c_str())
                    : _("Embedded");
                status.remoteAddress = (!st->isNull(1) && !st->getString(1).empty())
                    ? wxString::FromUTF8(st->getString(1).c_str())
                    : _("Local");

                std::string wireEncrypted;
                bool wireEncryptedKnown = false;
                if (hasRemoteProtocol && isFB40)
                {
                    wireEncryptedKnown = !st->isNull(3);
                    if (wireEncryptedKnown)
                        wireEncrypted = st->getString(3);
                }
                else if (hasRemoteProtocol && isFB30 && !st->isNull(2)
                    && isEngineVersionAtLeast(st->getString(2), 3, 0, 4))
                {
                    auto wireSt = dalDb->createStatement(tr);
                    wireSt->prepare(
                        "SELECT RDB$GET_CONTEXT('SYSTEM', 'WIRE_ENCRYPTED') FROM RDB$DATABASE;");
                    wireSt->execute();
                    wireEncryptedKnown = wireSt->fetch() && !wireSt->isNull(0);
                    if (wireEncryptedKnown)
                        wireEncrypted = wireSt->getString(0);
                }

                status.wireEncryption = _("N/A");
                if (wireEncryptedKnown && wireEncrypted == "TRUE")
                    status.wireEncryption = _("Enabled");
                else if (wireEncryptedKnown && wireEncrypted == "FALSE")
                    status.wireEncryption = _("Disabled");
            }

            if (!isFB30)
                status.authPlugin = _("Legacy");
            else if (!includeAuthMethod)
                status.authPlugin = wxEmptyString;
            else
            {
                // The authentication method is only available from the
                // monitoring tables, so only query them when asked to.
                status.authPlugin = _("N/A");
                auto authSt = dalDb->createStatement(tr);
                authSt->prepare("SELECT TRIM(MON$AUTH_METHOD) FROM MON$ATTACHMENTS"
                    " WHERE MON$ATTACHMENT_ID = CURRENT_CONNECTION;");
                authSt->execute();
                if (authSt->fetch() && !authSt->isNull(0)
                    && !authSt->getString(0).empty())
                {
                    status.authPlugin = wxString::FromUTF8(authSt->getString(0).c_str());
                }
            }
            tr->commit();
        }
    }
    catch (...) {}

    return status;
}

