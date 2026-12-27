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

#ifndef FR_DATABASE_H
#define FR_DATABASE_H

#include <wx/strconv.h>
#include <wx/colour.h>

#include <exception>
#include <map>
#include "metadata/ODSVersion.h"
#include <mutex>
#include <unordered_map>



#include "engine/db/IDatabase.h"
#include "metadata/MetadataClasses.h"
#include "metadata/metadataitem.h"

class MetadataLoader;
class ProgressIndicator;
class SqlStatement;


/*
class CharacterSet
{
private:
    wxString nameM;
    int idM;
    int bytesPerCharM;
public:
    CharacterSet(const wxString& name, int id = -1, int bytesPerChar = -1);

    bool operator< (const CharacterSet& other) const;
    int getBytesPerChar() const;
    int getId() const;
    wxString getName() const;
};
*/
class Credentials
{
private:
    wxString charsetM;
    wxString roleM;
    wxString usernameM;
    wxString passwordM;
    wxString cryptKeyDataM;

public:
    wxString getCharset() const;
    wxString getUsername() const;
    wxString getPassword() const;
    wxString getRole() const;
    wxString getCryptKeyData() const;
    void setCharset(const wxString& value);
    void setUsername(const wxString& value);
    void setPassword(const wxString& value);
    void setRole(const wxString& value);
    void setCryptKeyData(const wxString& value);
};

class DatabaseInfo
{
    friend class Database;
private:
    int pageSizeM = 0;
    int buffersM = 0;
    int pagesM = 0;

    int oldestTransactionM = 0;
    int oldestActiveTransactionM = 0;
    int oldestSnapshotM = 0;
    int nextTransactionM = 0;

    int cryptStateM = 0;

    std::vector<fr::TransactionInfo> activeTransactionsM;

    int sweepM = 0;

    bool readOnlyM = false;
    bool forcedWritesM = false;
    bool reserveM = false;

    void load(const fr::DatabaseInfoData& infoData);
    void setActiveTransactions(const std::vector<fr::TransactionInfo>& transactions);
public:
    int getPageSize() const;
    int getBuffers() const;
    int getPages() const;
    int64_t getSizeInBytes() const;

    int getOldestTransaction() const;
    int getOldestActiveTransaction() const;
    int getOldestSnapshot() const;
    int getNextTransaction() const;
    int getCryptState() const;
    const std::vector<fr::TransactionInfo>& getActiveTransactions() const;

    int getSweep() const;

    bool getReadOnly() const;
    bool getForcedWrites() const;
    bool getReserve() const;
    
};

class DatabaseODSVersion
{
    friend class Database;
private:
    int odsMajorM = 0;
    int odsMinorM = 0;

    bool odsFB15OrHigher = false;
    bool odsFB20OrHigher = false;
    bool odsFB21OrHigher = false;
    bool odsFB25OrHigher = false;
    bool odsFB30OrHigher = false;
    bool odsFB40OrHigher = false;
    bool odsFB50OrHigher = false;
    bool odsFB60OrHigher = false;

    bool checkVersionIsAtLeast(int major, int minor) const;
    void load(const fr::DatabaseInfoData& infoData);
public:
    int Major() const { return odsMajorM; }
    int Minor() const { return odsMinorM; }

    bool isFB15OrHigher() const { return odsFB15OrHigher; }
    bool isFB20OrHigher() const { return odsFB20OrHigher; }
    bool isFB21OrHigher() const { return odsFB21OrHigher; }
    bool isFB25OrHigher() const { return odsFB25OrHigher; }
    bool isFB30OrHigher() const { return odsFB30OrHigher; }
    bool isFB40OrHigher() const { return odsFB40OrHigher; }
    bool isFB50OrHigher() const { return odsFB50OrHigher; }
    bool isFB60OrHigher() const { return odsFB60OrHigher; }
    bool isFB61OrHigher() const { return false; }
};

class DatabaseAuthenticationMode
{
public:
    DatabaseAuthenticationMode();

    enum Mode { UseSavedPassword, UseSavedEncryptedPwd, AlwaysEnterPassword,
        TrustedUser, UseSecretStore };
    int getMode() const;
    void setMode(int mode);

    wxString getConfigValue() const;
    void setConfigValue(const wxString& value);
    // support for old "encrypted password" setting
    void setStoreEncryptedPassword();

    bool getAlwaysAskForPassword() const;
    bool getIgnoreUsernamePassword() const;
    bool getUseEncryptedPassword() const;
    bool getUseSecretStore() const;
private:
    Mode modeM;
};

class TimezoneInfo
{
public:
    TimezoneInfo() { name = ""; id = 0; };

    bool empty() { return (name == "") && (id == 0); };

    wxString name;
    uint16_t id;
};

struct DatabaseSecurityStatus
{
    wxString wireEncryption;
    wxString authPlugin;
    wxString remoteProtocol;
    wxString remoteAddress;
};

class Database: public MetadataItem,
    public std::enable_shared_from_this<Database>
{
private:
    ServerWeakPtr serverM;
    fr::IDatabasePtr databaseDAL_M;
    MetadataLoader* metadataLoaderM;

    bool connectedM;
    // cached result of getSecurityProtocolStatus() for the current
    // connection, see getCachedSecurityProtocolStatus()
    bool securityStatusCachedM = false;
    bool securityStatusHasAuthMethodM = false;
    DatabaseSecurityStatus securityStatusCacheM;
    wxString databaseCharsetM;
    wxString connectionUserM;
    wxString connectionRoleM;
    wxString environmentProfileM;

    int lingerM; // ODS 12
    wxString sqlSecurityM; // ODS 13
    wxString ownerM; // ODS 14
    wxString initialUserM; // ODS 14

    wxString pathM;
    wxString clientLibraryM;
    int dialectM;
    Credentials credentialsM;
    Credentials* connectionCredentialsM;
    DatabaseAuthenticationMode authenticationModeM;
    std::vector<TimezoneInfo*> timezonesM;
    TimezoneInfo defaultTimezoneM;
    std::unordered_map<int, wxString> timezonesCacheM;
    mutable std::mutex timezoneDataMutexM;
    bool timezonesLoadedM;
    bool defaultTimezonesLoadedM;

    std::unique_ptr<wxMBConv> charsetConverterM;
    void createCharsetConverter();

    DatabaseInfo databaseInfoM;
    wxLongLong databaseInfoLoadedM;
    bool databaseInfoHasActiveTransactionsM = false;
    DatabaseODSVersion databaseODSVersionM;

    CharacterSetsPtr characterSetsM;
    CollationsPtr collationsM;
    DBTriggersPtr DBTriggersM;
    DDLTriggersPtr DDLTriggersM;
    DMLTriggersPtr DMLtriggersM;
    DomainsPtr userDomainsM;
    ExceptionsPtr exceptionsM;
    FunctionSQLsPtr functionSQLsM;
    GeneratorsPtr generatorsM;
    GTTablesPtr GTTablesM;
    IndicesPtr indicesM;
    PackagesPtr packagesM;
    ProceduresPtr proceduresM;
    RolesPtr rolesM;
    SysIndicesPtr sysIndicesM;
    SysDomainsPtr sysDomainsM;
    SysPackagesPtr sysPackagesM;
    SysRolesPtr sysRolesM;
    SysTablesPtr sysTablesM;
    TablesPtr tablesM;
    ReplicationPtr replicationM;
    SchemasPtr schemasM;
    UDFsPtr UDFsM;
    UsersPtr usersM;
    UsrIndicesPtr usrIndicesM;
    ViewsPtr viewsM;

    // copy constructor implementation removed since it's no longer needed
    // (Server uses a vector of std::shared_ptr<Database> now)
    Database(const Database& rhs);

    void setDisconnected();
    bool establishDALConnection(const wxString& password,
        ProgressIndicator* indicator);

    void loadCollations();

    void loadCollections(ProgressIndicator* progressIndicator);
    void loadRelationCollections(ProgressIndicator* progressIndicator);
    void loadTriggerCollections(ProgressIndicator* progressIndicator);
    void loadIndexCollections(ProgressIndicator* progressIndicator);

    void loadDatabaseInfoFromEngine();
    void loadDatabaseInfoFromRDBDatabase();

    void loadDefaultTimezone();
    void loadTimezones();
    void clearTimezones(bool clearDefaultTimezone);

    // small help for parser
    wxString getTableForIndex(const wxString& indexName);

    mutable unsigned idM;

    bool showSystemCharacterSet();
    bool showSystemIndices();
    bool showSystemDomains();
    bool showSystemPackages();
    bool showSystemRoles();
    bool showSystemTables();
    bool showOneNodeIndices();
    int getTreeObjectOrder();

    inline void checkConnected(const wxString& operation) const;
    // Adds an explanation to a failed embedded connection that Firebird turned
    // into a network connection to "localhost" (GitHub issue #721).  Throws a
    // std::runtime_error with the enriched message, or returns and leaves the
    // original exception to be rethrown.
    void explainEmbeddedFallback(const std::exception& e) const;
protected:
    virtual void loadChildren() override;
    virtual void lockChildren() override;
    virtual void unlockChildren() override;

public:
    Database();
    ~Database();

    virtual bool getChildren(std::vector<MetadataItem *>& temp) override;
    void getCollections(std::vector<MetadataItem *>& temp, bool system);

    CharacterSetsPtr getCharacterSets();
    CollationsPtr getCollations();
    DBTriggersPtr getDBTriggers();
    DDLTriggersPtr getDDLTriggers();
    DMLTriggersPtr getDMLTriggers();
    DomainsPtr getDomains();
    ExceptionsPtr getExceptions();
    FunctionSQLsPtr getFunctionSQLs();
    GTTablesPtr getGTTables();
    GeneratorsPtr getGenerators();
    IndicesPtr getIndices();
    PackagesPtr getPackages();
    ProceduresPtr getProcedures();
    RolesPtr getRoles();
    SysIndicesPtr getSysIndices();
    SysDomainsPtr getSysDomains();
    SysPackagesPtr getSysPackages();
    SysRolesPtr getSysRoles();
    SysTablesPtr getSysTables();
    TablesPtr getTables();
    ReplicationPtr getReplication();
    SchemasPtr getSchemas();
    UDFsPtr getUDFs();
    UsersPtr getUsers();
    UsrIndicesPtr getUsrIndices();
    ViewsPtr getViews();

    bool isConnected() const;
    void create(int pagesize, int dialect, const wxString& owner = "",
        const wxString& initialUser = "");
    void connect(const wxString& password, ProgressIndicator* indicator = 0);
    void disconnect();
    void reconnect();
    void reconnect(const wxString& password, ProgressIndicator* indicator = 0);
    void prepareTemporaryCredentials();
    void resetCredentials();
    void drop();

    MetadataLoader* getMetadataLoader();

    wxArrayString loadIdentifiers(const wxString& loadStatement,
        ProgressIndicator* progressIndicator = 0);

    wxString loadDomainNameForColumn(const wxString& table,
        const wxString& field);
    DomainPtr getDomain(const wxString& name);
    DomainPtr primeDomain(const wxString& name, fr::IStatementPtr& statement,
        wxMBConv* converter, int firstColIndex);

    void loadGeneratorValues();
    Relation* getRelationForTrigger(DMLTrigger* trigger);

    virtual DatabasePtr getDatabase() const;
    MetadataItem* findByNameAndType(NodeType nt, const wxString& name);
    MetadataItem* findByName(const wxString& name);
    MetadataItem* findByIdAndType(NodeType nt, const int id);

    Relation* findRelation(const Identifier& name);
    void dropObject(MetadataItem *object);
    void addObject(NodeType type, const wxString& name);
    void parseCommitedSql(const SqlStatement& stm);     // reads a DDL statement and does accordingly

    CharacterSetPtr getCharsetById(int id);
    wxArrayString getCharacterSet();
    wxArrayString getCollations(const wxString& charset);
    bool isDefaultCollation(const wxString& charset, const wxString& collate);

    TimezoneInfo getDefaultTimezone();
    wxString getTimezoneName(int timezone);

    //! fill vector with names of all tables, views, etc.
    void getIdentifiers(std::vector<Identifier>& temp);

    //! gets the database triggers (FB2.1+)
    void getDatabaseTriggers(std::vector<Trigger *>& list);

    wxString getPath() const;
    wxString getClientLibrary() const;
    int getSqlDialect() const;
    wxString getDatabaseCharset() const;
    wxString getConnectionCharset() const;
    wxString getConnectionInfoString() const;
    bool usesDifferentConnectionCharset() const;
    wxString getUsername() const;
    wxString getRawPassword() const;
    wxString getDecryptedPassword() const;
    DatabaseAuthenticationMode& getAuthenticationMode();
    wxString getRole() const;
    wxString getCryptKeyData() const;
    // Reads the connection's protocol, address and wire encryption from
    // RDB$GET_CONTEXT. The authentication method is only available from
    // MON$ATTACHMENTS, which can be very slow on busy servers, so it is only
    // read when includeAuthMethod is true (otherwise authPlugin is empty
    // for Firebird 3.0 and later).
    DatabaseSecurityStatus getSecurityProtocolStatus(
        bool includeAuthMethod = true);
    // Same as getSecurityProtocolStatus(), but queries the server only once
    // per connection: the values cannot change while connected (issue #822).
    DatabaseSecurityStatus getCachedSecurityProtocolStatus(
        bool includeAuthMethod = true);

    fr::IDatabasePtr getDALDatabase() const override;
    void setPath(const wxString& value);
    void setClientLibrary(const wxString& value);
    void setConnectionCharset(const wxString& value);
    void setUsername(const wxString& value);
    void setRawPassword(const wxString& value);
    void setEncryptedPassword(const wxString& value);
    void setRole(const wxString& value);
    void setCryptKeyData(const wxString& value);
    // "development", "staging" or "production", empty if not set
    wxString getEnvironmentProfile() const;
    void setEnvironmentProfile(const wxString& profile);
    bool isDevelopmentEnvironment() const;
    bool isProductionEnvironment() const;
    bool isStagingEnvironment() const;
    wxString getEnvironmentSuffix() const;
    virtual const wxString getTypeName() const;
    ServerPtr getServer() const;
    void setServer(ServerPtr server);
    // returns the complete connection wxString.
    wxString getConnectionString() const;
    // returns a candidate name based on the connection wxString. Example:
    // path is "C:\data\database.fdb" -> returns "database".
    static wxString extractNameFromConnectionString(const wxString& path);
    virtual const wxString getId() const;
    void setId(unsigned id);

    // returns the value of the Id generator and increments it afterwards.
    static unsigned getUniqueId();
    // returns the current value of the Id generator.
    static unsigned getUIDGeneratorValue();
    // sets the current value of the Id generator.
    static void setUIDGeneratorValue(unsigned value);

    virtual void acceptVisitor(MetadataItemVisitor* visitor);
    virtual void loadProperties() override;

    const DatabaseInfo& getInfo(bool includeActiveTransactions = false);
    const DatabaseODSVersion& getODSVersion() const;
    void reloadInfo();

    void getConnectedUsers(wxArrayString& users) const;
    void getCompiledStatementInfo(std::vector<fr::CompiledStatementInfo>& statements) const;
    int getLinger() const; // ODS:12
    wxString getSqlSecurity(); // ODS:13

    wxMBConv* getCharsetConverter() const;
};

#endif
