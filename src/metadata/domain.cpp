/*
  Copyright (c) 2004-2022 The FlameRobin Development Team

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

#include "core/FRError.h"
#include "core/ProgressIndicator.h"
#include "core/StringUtils.h"
#include "engine/MetadataLoader.h"
#include "frutils.h"
#include "metadata/database.h"
#include "metadata/domain.h"
#include "metadata/MetadataItemVisitor.h"
#include "sql/SqlTokenizer.h"

/*static*/
std::string Domain::getFieldsSelectColumns()
{
    return
        " f.rdb$field_type,"
        " f.rdb$field_sub_type,"
        " f.rdb$field_length,"
        " f.rdb$field_precision,"
        " f.rdb$field_scale,"
        " c.rdb$character_set_name,"
        " f.rdb$character_length,"
        " f.rdb$null_flag,"
        " f.rdb$default_source,"
        " ld.rdb$collation_name,"
        " f.rdb$validation_source,"
        " f.rdb$computed_blr,"
        " c.rdb$bytes_per_character";
}

/*static*/
std::string Domain::getLoadStatement(bool list)
{
    std::string stmt("select "
            " f.rdb$field_name,"
            + getFieldsSelectColumns() +
        " from rdb$fields f"
        " left outer join rdb$character_sets c"
            " on c.rdb$character_set_id = f.rdb$character_set_id"
        " left outer join rdb$collations ld"
            " on ld.rdb$collation_id = f.rdb$collation_id"
            " and ld.rdb$character_set_id = f.rdb$character_set_id"
        " where f.rdb$field_name ");
	if (list) {
		stmt += "not starting with 'RDB$' ";
		//if (db->getInfo().getODSVersionIsHigherOrEqualTo(12, 0)) //If Firebird 3 ODS, remove SEC$DOMAINs, this is a static method, so I wont be able to get ODS
		stmt += "and f.RDB$SYSTEM_FLAG=0 ";//Need to test on Firebird 1
		stmt += "order by 1";
	}
    else
        stmt += "= ?";
    return stmt;
}

Domain::Domain(DatabasePtr database, const wxString& name)
    : MetadataItem((hasSystemPrefix(name) ? ntSysDomain : ntDomain),
        database.get(), name)
{
    datatypeM = subtypeM = lengthM = precisionM = scaleM = 0;
    nullableM = hasDefaultM = false;
}

void Domain::loadProperties()
{
    setPropertiesLoaded(false);

    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(getLoadStatement(false));
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    if (!st1->fetch())
    {
        if (isSystem())
        {
            setPropertiesLoaded(true);
            return;
        }
        throw FRError(_("Domain not found: ") + getName_());
    }

    loadProperties(st1, converter);
}

/*static*/
wxString Domain::trimDefaultValue(const wxString& value)
{
    // Some users reported two spaces before DEFAULT word in source
    // Also, equals sign is also allowed in newer FB versions
    // Trim(false) is trim-left
    wxString defValue(value);
    defValue.Trim(false);
    if (defValue.Upper().StartsWith("DEFAULT"))
        defValue.Remove(0, 7);
    else if (defValue.StartsWith("="))
        defValue.Remove(0, 1);
    defValue.Trim(false);
    return defValue;
}

void Domain::loadProperties(fr::IStatementPtr& statement, wxMBConv* converter)
{
    loadPropertiesFromColumns(statement, converter, 1);
}

void Domain::loadPropertiesFromColumns(fr::IStatementPtr& statement,
    wxMBConv* converter, int c0)
{
    setPropertiesLoaded(false);

    datatypeM = (short)statement->getInt32(c0 + 0);
    if (statement->isNull(c0 + 1))
        subtypeM = 0;
    else
        subtypeM = (short)statement->getInt32(c0 + 1);

    // determine the (var)char field length
    // - use char_len when available (> 0), this handles special system fields
    // - computed columns have char_len = 0, use field_len/bytes_per_char
    // - older metadata can have char_len null, keep existing fallback behavior
    lengthM = (short)statement->getInt32(c0 + 2);
    short charLength = 0;
    if (!statement->isNull(c0 + 6))
        charLength = (short)statement->getInt32(c0 + 6);
    if (charLength > 0)
        lengthM = charLength;
    else
    {
        int bpc = 0;   // bytes per char
        if (!statement->isNull(c0 + 12))
            bpc = statement->getInt32(c0 + 12);
        if (bpc && (!statement->isNull(c0 + 6) || !statement->isNull(c0 + 11)))
            lengthM /= bpc;
    }

    if (statement->isNull(c0 + 3))
        precisionM = 0;
    else
        precisionM = (short)statement->getInt32(c0 + 3);
    if (statement->isNull(c0 + 4))
        scaleM = 0;
    else
        scaleM = (short)statement->getInt32(c0 + 4);
    if (statement->isNull(c0 + 5))
        charsetM = "";
    else
    {
        std::string s = statement->getString(c0 + 5);
        charsetM = std2wxIdentifier(s, converter);
    }
    bool notNull = false;
    if (!statement->isNull(c0 + 7))
    {
        notNull = statement->getBool(c0 + 7);
    }
    nullableM = !notNull;
    hasDefaultM = !statement->isNull(c0 + 8);
    if (hasDefaultM)
    {
        readBlob(statement, c0 + 8, defaultM, converter);
        defaultM = trimDefaultValue(defaultM);
    }
    else
        defaultM = wxEmptyString;

    if (statement->isNull(c0 + 9))
        collationM = wxEmptyString;
    else
    {
        std::string s = statement->getString(c0 + 9);
        collationM = std2wxIdentifier(s, converter);
    }
    readBlob(statement, c0 + 10, checkM, converter);

    setPropertiesLoaded(true);
}

bool Domain::isString()
{
    ensurePropertiesLoaded();
    return (datatypeM == 14 || datatypeM == 10 || datatypeM == 37);
}

bool Domain::isSystem() const
{
    wxString prefix(getName_().substr(0, 4));
    if (prefix == "MON$" || prefix == "SEC$" || prefix == "RDB$")
        return true;
    if (prefix != "RDB$")
        return false;
    long l;
    return getName_().Mid(4).ToLong(&l);    // numeric = system
}

//! returns column's datatype as human readable wxString.
wxString Domain::getDatatypeAsString()
{
    ensurePropertiesLoaded();
    return dataTypeToString(datatypeM, scaleM, precisionM, subtypeM, lengthM);
}

/* static*/
wxString Domain::dataTypeToString(short datatype, short scale, short precision,
    short subtype, short length)
{
    wxString retval;

    // special case (mess that some tools (ex. IBExpert) make by only
    // setting scale and not changing type)
    if (datatype == 27 && scale < 0)
    {
        retval = SqlTokenizer::getKeyword(kwNUMERIC);
        retval << "(15," << -scale << ")";
        return retval;
    }

    // INTEGER(prec=0), DECIMAL(sub_type=2), NUMERIC(sub_t=1), BIGINT(sub_t=0), 
    // Int128(sub_t=0)
    if (datatype == 7 || datatype == 8 || datatype == 16 || 
        datatype == 26)
    {
        if (scale == 0)
        {
            if (datatype == 7)
                return SqlTokenizer::getKeyword(kwSMALLINT);
            if (datatype == 8)
                return SqlTokenizer::getKeyword(kwINTEGER);
        }

        if (scale == 0 && subtype == 0)
        {
            switch (length)
            {
                case  8: return SqlTokenizer::getKeyword(kwBIGINT);
                case 16: return SqlTokenizer::getKeyword(kwINT128);
            }
        }

        retval = SqlTokenizer::getKeyword(
            (subtype == 2) ? kwDECIMAL : kwNUMERIC);
        retval << "(";
        if (datatype == 26)
        {
            // Firebird v4 - Int128
            retval << precision;
        }
        else
        {
            if (precision <= 0 || precision > 18)
                retval << 18;
            else
                retval << precision;
        }
        retval << "," << -scale << ")";
        return retval;
    }

    switch (datatype)
    {
        case 10:
            return SqlTokenizer::getKeyword(kwFLOAT);
        case 27:
            return SqlTokenizer::getKeyword(kwDOUBLE) + " "
                + SqlTokenizer::getKeyword(kwPRECISION);

        case 12:
            return SqlTokenizer::getKeyword(kwDATE);
        case 13:
            return SqlTokenizer::getKeyword(kwTIME);
        case 28: // Firebird v4
            return SqlTokenizer::getKeyword(kwTIME) + " " +
                SqlTokenizer::getKeyword(kwWITH) + " " +
                SqlTokenizer::getKeyword(kwTIME) + " " +
                SqlTokenizer::getKeyword(kwZONE);
        case 35:
            return SqlTokenizer::getKeyword(kwTIMESTAMP);
        case 29: // Firebird v4
            return SqlTokenizer::getKeyword(kwTIMESTAMP) + " " +
                SqlTokenizer::getKeyword(kwWITH) + " " +
                SqlTokenizer::getKeyword(kwTIME) + " " +
                SqlTokenizer::getKeyword(kwZONE);

        // add subtype for blob
        case 261:
            retval = SqlTokenizer::getKeyword(kwBLOB) + " "
                + SqlTokenizer::getKeyword(kwSUB_TYPE) + " ";
            retval << (subtype == 0 ? "BINARY" : "TEXT");
            return retval;
            
        case 23: // Firebird v3
            return SqlTokenizer::getKeyword(kwBOOLEAN);

        case 24: // Firebird v4 - DecFloat(16)
        case 25: // Firebird v4 - DecFloat(34)
            retval = SqlTokenizer::getKeyword(kwDECFLOAT);
            retval << "(" << precision << ")";
            return retval;

        // add length for char, varchar and cstring
        case 14:
            retval = SqlTokenizer::getKeyword(
                isBinaryDatatype(datatype, subtype) ? kwBINARY : kwCHAR);
            break;
        case 37:
            retval = SqlTokenizer::getKeyword(kwVARCHAR);
            break;
        case 40:
            retval = SqlTokenizer::getKeyword(kwCSTRING);
            break;
    }
    retval << "(" << length << ")";
    return retval;
}

wxString Domain::getCollation()
{
    ensurePropertiesLoaded();
    return collationM;
}

wxString Domain::getCheckConstraint()
{
    ensurePropertiesLoaded();
    return checkM;
}

bool Domain::getDefault(wxString& value)
{
    ensurePropertiesLoaded();
    if (hasDefaultM)
    {
        value = defaultM;
        return true;
    }
    value = wxEmptyString;
    return false;
}

bool Domain::isNullable()
{
    ensurePropertiesLoaded();
    return nullableM;
}

void Domain::getDatatypeParts(wxString& type, wxString& size, wxString& scale)
{
    size = scale = wxEmptyString;
    wxString datatype = getDatatypeAsString();
    wxString::size_type p1 = datatype.find("(");
    if (p1 != wxString::npos)
    {
        type = datatype.substr(0, p1);
        wxString::size_type p2 = datatype.find(",");
        if (p2 == wxString::npos)
            p2 = datatype.find(")");
        else
        {
            wxString::size_type p3 = datatype.find(")");
            scale = datatype.substr(p2 + 1, p3 - p2 - 1);
        }
        size = datatype.substr(p1 + 1, p2 - p1 - 1);
    }
    else
    {
        type = datatype;
        // HACK ALERT: some better fix needed, but we don't want the subtype
        if (datatypeM == 261)
            type = SqlTokenizer::getKeyword(kwBLOB);
    }
}

wxString Domain::getCharset()
{
    ensurePropertiesLoaded();
    return charsetM;
}

/* static*/
bool Domain::isBinaryDatatype(short datatype, short subtype)
{
    return datatype == 14 && subtype != 0;
}

bool Domain::isBinary()
{
    ensurePropertiesLoaded();
    return isBinaryDatatype(datatypeM, subtypeM);
}

wxString Domain::getAlterSqlTemplate() const
{
    return "ALTER DOMAIN " + getQuotedName() + "\n"
        "  SET DEFAULT { literal | NULL | USER }\n"
        "  | DROP DEFAULT\n"
        "  | ADD [CONSTRAINT] CHECK (condition)\n"
        "  | DROP CONSTRAINT\n"
        "  | new_name\n"
        "  | TYPE new_datatype;\n";
}

const wxString Domain::getTypeName() const
{
    return "DOMAIN";
}

void Domain::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitDomain(*this);
}

std::vector<Privilege>* Domain::getPrivileges(bool splitPerGrantor)
{
    // load privileges from database and return the pointer to collection
    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();

    privilegesM.clear();

    // first start a transaction for metadata loading, then lock the relation
    // when objects go out of scope and are destroyed, object will be unlocked
    // before the transaction is committed - any update() calls on observers
    // can possibly use the same transaction
    MetadataLoaderTransaction tr(loader);
    SubjectLocker lock(this);
    wxMBConv* converter = db->getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        "select RDB$USER, RDB$USER_TYPE, RDB$GRANTOR, RDB$PRIVILEGE, "
        "RDB$GRANT_OPTION, RDB$FIELD_NAME "
        "from RDB$USER_PRIVILEGES "
        "where RDB$RELATION_NAME = ? and rdb$object_type = 9 "
        "order by rdb$user, rdb$user_type, rdb$grantor, rdb$grant_option, rdb$privilege"
    );
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    std::string lastuser;
    std::string lastGrantor;
    int lasttype = -1;
    Privilege* pr = 0;
    while (st1->fetch())
    {
        std::string user = st1->getString(0);
        int usertype = st1->getInt32(1);
        std::string grantor = st1->getString(2);
        std::string privilege = st1->getString(3);
        int grantoption = 0;
        if (!st1->isNull(4))
            grantoption = st1->getInt32(4);
        std::string field = st1->getString(5);
        if (!pr || user != lastuser || usertype != lasttype || (splitPerGrantor && grantor != lastGrantor))
        {
            Privilege p(this, wxString(user.c_str(), *converter).Strip(), usertype);
            privilegesM.push_back(p);
            pr = &privilegesM.back();
            lastuser = user;
            lastGrantor = grantor;
            lasttype = usertype;
        }
        pr->addPrivilege(privilege[0], std2wxIdentifier(grantor, converter),
            grantoption == 1, std2wxIdentifier(field, converter));
    }
    return &privilegesM;
}

// DomainCollectionBase
DomainCollectionBase::DomainCollectionBase(NodeType type,
        DatabasePtr database, const wxString& name)
    : MetadataCollection<Domain>(type, database, name)
{
}

DomainPtr DomainCollectionBase::getDomain(const wxString& name)
{
    DomainPtr domain = findByName(name);
    if (!domain)
    {
        SubjectLocker lock(this);

        DatabasePtr db = getDatabase();
        MetadataLoader* loader = db->getMetadataLoader();
        MetadataLoaderTransaction tr(loader);
        wxMBConv* converter = db->getCharsetConverter();

        fr::IStatementPtr& st1 = loader->getStatement(
            Domain::getLoadStatement(false));
        st1->setString(0, wx2std(name, converter));
        st1->execute();
        if (st1->fetch())
        {
            domain = insert(name);
            domain->loadProperties(st1, converter);
        }
    }
    return domain;
}

DomainPtr DomainCollectionBase::primeDomain(const wxString& name,
    fr::IStatementPtr& statement, wxMBConv* converter, int firstColIndex)
{
    DomainPtr domain = findByName(name);
    if (!domain)
    {
        SubjectLocker lock(this);
        domain = insert(name);
    }
    if (!domain->propertiesLoaded() || domain->isSystem())
        domain->loadPropertiesFromColumns(statement, converter, firstColIndex);
    return domain;
}

// Domains collection
Domains::Domains(DatabasePtr database)
    : DomainCollectionBase(ntDomains, database, _("Domains"))
{
}

void Domains::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitDomains(*this);
}

void Domains::load(ProgressIndicator* progressIndicator)
{
    wxString stmt = "select rdb$field_name from rdb$fields "
        " where rdb$system_flag = 0 and rdb$field_name not starting 'RDB$' "
        " order by 1";
    setItems(getDatabase()->loadIdentifiers(stmt, progressIndicator));
}

void Domains::loadChildren()
{
    load(0);
}

const wxString Domains::getTypeName() const
{
    return "DOMAIN_COLLECTION";
}

// System domains collection
SysDomains::SysDomains(DatabasePtr database)
    : DomainCollectionBase(ntSysDomains, database, _("System Domains"))
{
}

void SysDomains::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitSysDomains(*this);
}

void SysDomains::load(ProgressIndicator* progressIndicator)
{
    wxString stmt = "select rdb$field_name from rdb$fields "
        " where rdb$system_flag = 1 "
        " order by 1";
    setItems(getDatabase()->loadIdentifiers(stmt, progressIndicator));
}

const wxString SysDomains::getTypeName() const
{
    return "SYSDOMAIN_COLLECTION";
}
