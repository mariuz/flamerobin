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


#include "core/FRError.h"
#include "core/ProgressIndicator.h"
#include "core/StringUtils.h"
#include "engine/MetadataLoader.h"
#include "metadata/database.h"
#include "metadata/generator.h"
#include "metadata/MetadataItemVisitor.h"
#include "sql/StatementBuilder.h"

// Generator

/*static*/
std::string Generator::getLoadStatement()
{
    std::string stmt("select rdb$generator_name, rdb$initial_value, rdb$generator_increment"
        " from rdb$generators"
        " where rdb$generator_name = ?");
    return stmt;
}

Generator::Generator(DatabasePtr database, const wxString& name)
    : MetadataItem(ntGenerator, database.get(), name)
{
}

int64_t Generator::getValue()
{
    ensurePropertiesLoaded();
    return valueM.value_or(0);
}

void Generator::invalidate()
{
    generatorMetadataLoadedM = false;
    MetadataItem::invalidate();
}

void Generator::loadValue()
{
    DatabasePtr db = getDatabase();
    if (db->getODSVersion().isFB30OrHigher() && !generatorMetadataLoadedM)
    {
        loadProperties();
        return;
    }

    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();
    std::string sqlName(wx2std(getQuotedName(), converter));
    loadValue(loader, sqlName);

    setPropertiesLoaded(true);
    notifyObservers();
}

void Generator::loadProperties()
{
    setPropertiesLoaded(false);

    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();

    // IMPORTANT: for all other loading where the name of the db object is
    // setString() into a parameter getName_() is used, but for dynamically
    // building the SQL statement getQuotedName() must be used!
    std::string sqlName(wx2std(getQuotedName(), converter));
    loadValue(loader, sqlName);

    if (db->getODSVersion().isFB30OrHigher() && !generatorMetadataLoadedM)
    {
        fr::IStatementPtr& st = loader->getStatement(getLoadStatement());
        st->setString(0, wx2std(getName_(), converter));
        st->execute();
        if (st->fetch())
            loadProperties(st);
        else
        {
            initialValueM.reset();
            incrementalValueM.reset();
        }
    }

    setPropertiesLoaded(true);
    notifyObservers();
}

bool Generator::loadProperties(fr::IStatementPtr& statement)
{
    std::optional<int64_t> newInitial;
    if (!statement->isNull(1))
        newInitial = statement->getInt64(1);

    std::optional<int64_t> newIncrement;
    if (!statement->isNull(2))
        newIncrement = statement->getInt64(2);

    bool changed = (initialValueM != newInitial)
        || (incrementalValueM != newIncrement);
    initialValueM = newInitial;
    incrementalValueM = newIncrement;
    generatorMetadataLoadedM = true;
    return changed;
}

bool Generator::loadValue(MetadataLoader* loader, const std::string& name)
{
    // do not use cached statements, because this can not be reused
    fr::IStatementPtr st = loader->createStatement(
        "select gen_id(" + name + ", 0) from rdb$database");

    st->execute();
    std::optional<int64_t> newVal = 0;
    if (st->fetch() && !st->isNull(0))
        newVal = st->getInt64(0);

    bool changed = (valueM != newVal);
    valueM = newVal;
    return changed;
}

const wxString Generator::getTypeName() const
{
    return "SEQUENCE";
}

void Generator::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitGenerator(*this);
}

wxString Generator::getSource()
{
    ensurePropertiesLoaded();

    StatementBuilder sql;
    sql << kwSEQUENCE << " " << getQuotedName();
    if (initialValueM.value_or(0) != 0)
    {
        sql << " " << kwSTART << " " << kwWITH << " "
            << std::to_string(initialValueM.value());
    }
    if (incrementalValueM.value_or(1) != 1)
    {
        sql << " " << kwINCREMENT << " " << kwBY << " "
            << std::to_string(incrementalValueM.value());
    }
    return sql;
}

std::vector<Privilege>* Generator::getPrivileges(bool splitPerGrantor)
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
        "where RDB$RELATION_NAME = ? and rdb$object_type = 14 "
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

// Generators collection

/*static*/
std::string Generators::getLoadStatement(bool isFB30OrHigher)
{
    std::string stmt("select rdb$generator_name");
    if (isFB30OrHigher)
    {
        stmt += ", rdb$initial_value, rdb$generator_increment";
    }
    stmt += " from rdb$generators";
    stmt += " where rdb$system_flag is null or rdb$system_flag = 0 order by 1";
    return stmt;
}

Generators::Generators(DatabasePtr database)
    : MetadataCollection<Generator>(ntGenerators, database, _("Sequences"))
{
}

void Generators::acceptVisitor(MetadataItemVisitor* visitor)
{
    visitor->visitGenerators(*this);
}

void Generators::load(ProgressIndicator* progressIndicator)
{
    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();

    bool isFB30OrHigher = db->getODSVersion().isFB30OrHigher();
    fr::IStatementPtr& st = loader->getStatement(getLoadStatement(isFB30OrHigher));

    CollectionType generators;
    st->execute();
    checkProgressIndicatorCanceled(progressIndicator);
    while (st->fetch())
    {
        if (!st->isNull(0))
        {
            std::string s = st->getString(0);
            wxString name(std2wxIdentifier(s, converter));

            bool existed = true;
            GeneratorPtr generator = findByName(name);
            if (!generator)
            {
                existed = false;
                generator.reset(new Generator(db, name));
                initializeLockCount(generator, getLockCount());
            }
            generators.push_back(generator);
            bool changed = false;
            if (isFB30OrHigher)
                changed = generator->loadProperties(st);

            // refresh the value if the generator did already exist and value was loaded
            if (generator->hasValue())
            {
                // IMPORTANT: for all other loading where the name of the db object is
                // setString() into a parameter getName_() is used, but for dynamically
                // building the SQL statement getQuotedName() must be used!
                std::string sqlName(wx2std(generator->getQuotedName(), converter));
                if (generator->loadValue(loader, sqlName))
                    changed = true;

                // everything is updated
                generator->setPropertiesLoaded(true);
            }
            if (existed && changed)
                generator->notifyObservers();
        }
        checkProgressIndicatorCanceled(progressIndicator);
    }

    setItems(generators);
}

void Generators::loadChildren()
{
    load(0);
}

const wxString Generators::getTypeName() const
{
    return "SEQUENCE_COLLECTION";
}

