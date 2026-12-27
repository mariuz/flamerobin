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


#include "core/StringUtils.h"
#include "core/FRError.h"
#include "engine/MetadataLoader.h"
#include "frutils.h"
#include "firebird/constants.h"
#include "metadata/column.h"
#include "metadata/CreateDDLVisitor.h"
#include "metadata/database.h"
#include "metadata/domain.h"
#include "metadata/procedure.h"
#include "metadata/function.h"
#include "metadata/package.h"
#include "metadata/table.h"
#include "metadata/view.h"
#include "sql/StatementBuilder.h"

Relation::Relation(NodeType type, DatabasePtr database, const wxString& name)
    : MetadataItem(type, database.get(), name)
{
}

ColumnPtrs::iterator Relation::begin()
{
    // please - don't load here
    // this code is used to get columns we want to alert about changes
    // but if there aren't any columns, we don't want to waste time
    // loading them
    return columnsM.begin();
}

ColumnPtrs::iterator Relation::end()
{
    // please see comment for begin()
    return columnsM.end();
}

ColumnPtrs::const_iterator Relation::begin() const
{
    return columnsM.begin();
}

ColumnPtrs::const_iterator Relation::end() const
{
    return columnsM.end();
}

ColumnPtr Relation::findColumn(const wxString& name) const
{
    for (const auto& col : columnsM)
    {
        if (col->getName_() == name)
            return col;
    }
    return ColumnPtr();
}

int Relation::findColumnPosition(const wxString& name) const
{
    int pos = 0;
    for (const auto& col : columnsM)
    {
        pos++;
        if (col->getName_() == name)
            return pos;
    }
    return -1;
}

size_t Relation::getColumnCount() const
{
    return columnsM.size();
}

void Relation::loadProperties()
{
    setPropertiesLoaded(false);

    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();

    std::string sql("select rdb$owner_name, ");
    sql += db->getODSVersion().isFB21OrHigher() ? "rdb$relation_type, " :" 0, ";
    // for tables: path to external file as string
    sql += "rdb$external_file, ";
    // for views: source as blob
    sql += "rdb$view_source ";
    sql += db->getODSVersion().isFB40OrHigher() ? ", rdb$sql_security " : ", null ";
    sql += db->getODSVersion().isFB61OrHigher() ? ", rdb$external_format " : ", 0 ";
    sql += "from rdb$relations where rdb$relation_name = ?";

    fr::IStatementPtr& st1 = loader->getStatement(sql);
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    if (st1->fetch())
    {
        std::string name = st1->getString(0);
        ownerM = std2wxIdentifier(name, converter);
        relationTypeM = st1->getInt32(1);

        wxString value;
        // for tables: path to external file
        if (!st1->isNull(2))
        {
            std::string s = st1->getString(2);
            setExternalFilePath(wxString(s.c_str(), *converter));
        }
        else
            setExternalFilePath(wxEmptyString);

        // for views: source
        if (!st1->isNull(3))
        {
            value = wxString(st1->getString(3).c_str(), *converter);
            setSource(value);
        }
        else
            setSource(wxEmptyString);
        // Sql Security
        if (!st1->isNull(4))
        {
            bool b = st1->getBool(4);
            sqlSecurityM = wxString(b ? "SQL SECURITY DEFINER" : "SQL SECURITY INVOKER");

        }
        else
            sqlSecurityM.clear();
        // External Format (FB 6.0+)
        if (!st1->isNull(5))
            setExternalFormat(st1->getInt32(5));
        else
            setExternalFormat(0);
    }

    setPropertiesLoaded(true);
}

void Relation::setExternalFilePath(const wxString& /*value*/)
{
}

void Relation::setExternalFormat(int value)
{
    externalFormatM = value;
}

void Relation::setSource(const wxString& /*value*/)
{
}

wxString Relation::getOwner()
{
    ensurePropertiesLoaded();
    return ownerM;
}

wxString Relation::getSqlSecurity()
{
    ensurePropertiesLoaded();
    return sqlSecurityM;
}

int Relation::getRelationType()
{
    ensurePropertiesLoaded();
    return relationTypeM;
}

int Relation::getExternalFormat()
{
    ensurePropertiesLoaded();
    return externalFormatM;
}

void Relation::loadChildren()
{
    // in case an exception is thrown this should be repeated
    setChildrenLoaded(false);

    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    // first start a transaction for metadata loading, then lock the database
    // (lock the database instead of the relation itself, as loading columns
    // will cause domains to be loaded as well, so the domain collection
    // should be locked as well)
    // when objects go out of scope and are destroyed, object will be unlocked
    // before the transaction is committed - any update() calls on observers
    // can possibly use the same transaction
    MetadataLoaderTransaction tr(loader);
    SubjectLocker lock(db.get());
    wxMBConv* converter = db->getCharsetConverter();
    std::string sql(
            "select r.rdb$field_name, r.rdb$null_flag, r.rdb$field_source,"         //0,1,2
            " l.rdb$collation_name, f.rdb$computed_source, r.rdb$default_source,"   //3,4,5
            " r.rdb$description ");                                                 //6
    sql += db->getODSVersion().isFB30OrHigher() ? ", r.RDB$GENERATOR_NAME, r.RDB$IDENTITY_TYPE, g.RDB$INITIAL_VALUE, g.RDB$GENERATOR_INCREMENT " : ", null, null, null, null "; //7,8,9,10
    sql += "," + Domain::getFieldsSelectColumns();                                  //11..23
    sql +=  " from rdb$fields f"
            " join rdb$relation_fields r "
            "     on f.rdb$field_name=r.rdb$field_source"
            " left outer join rdb$character_sets c"
            "     on c.rdb$character_set_id = f.rdb$character_set_id"
            " left outer join rdb$collations ld"
            "     on ld.rdb$collation_id = f.rdb$collation_id"
            "     and ld.rdb$character_set_id = f.rdb$character_set_id"
            " left outer join rdb$collations l "
            "     on l.rdb$collation_id = coalesce(r.rdb$collation_id, f.rdb$collation_id) ";
    sql += " and l.rdb$character_set_id = f.rdb$character_set_id";
    
    if (db->getODSVersion().isFB30OrHigher())
        sql += " left join RDB$GENERATORS g on g.RDB$GENERATOR_NAME = r.RDB$GENERATOR_NAME ";
    sql +=  " where r.rdb$relation_name = ?"
            " order by r.rdb$field_position";
    
    fr::IStatementPtr& st1 = loader->getStatement(sql);
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();

    const bool hasDomainColumns =
        (st1->getColumnCount() >= 11 + Domain::kFieldsSelectColumnCount);

    ColumnPtrs columns;
    while (st1->fetch())
    {
        std::string s = st1->getString(0);
        wxString fname(std2wxIdentifier(s, converter));
        bool notNull = false;
        if (!st1->isNull(1))
            notNull = st1->getBool(1);
        s = st1->getString(2);
        wxString source(std2wxIdentifier(s, converter));
        wxString collation;
        if (!st1->isNull(3))
            collation = std2wxIdentifier(st1->getString(3), converter);
        
        wxString computedSrc = wxString(st1->getString(4).c_str(), *converter);
        bool hasDefault = !st1->isNull(5);
        wxString defaultSrc;
        if (hasDefault)
        {
            defaultSrc = wxString(st1->getString(5).c_str(), *converter);
            // Some users reported two spaces before DEFAULT word in source
            // Perhaps some other tools can put garbage here? Should we
            // parse it as SQL to clean up comments, whitespace, etc?
            defaultSrc.Trim(false).Remove(0, 8);
        }
        bool hasDescription = !st1->isNull(6);
        wxString identityType = "";
        int64_t initialValue = 0, incrementValue = 0;
        if (!st1->isNull(7)) {
            int i = st1->getInt32(8);
            identityType = i == IDENT_TYPE_BY_DEFAULT ? "BY DEFAULT" : i == IDENT_TYPE_ALWAYS ? "ALWAYS" : "";
            initialValue = st1->getInt64(9);
            incrementValue = st1->getInt64(10);
        }

        if (hasDomainColumns && !source.empty() && !st1->isNull(11))
            db->primeDomain(source, st1, converter, 11);

        ColumnPtr col = findColumn(fname);
        if (!col)
        {
            col.reset(new Column(this, fname));
            initializeLockCount(col, getLockCount());
        }
        columns.push_back(col);
        col->initialize(source, computedSrc, collation, !notNull,
            defaultSrc, hasDefault, hasDescription, identityType, initialValue, incrementValue);
    }

    setChildrenLoaded(true);
    if (columnsM != columns)
    {
        columnsM.swap(columns);
        notifyObservers();
    }
}

//! holds all views + self (even if it's a table)
void Relation::getDependentViews(std::vector<Relation *>& views,
    const wxString& forColumn)
{
    std::vector<Dependency> list;
    if (forColumn.IsEmpty())
        getDependencies(list, false);
    else
        getDependencies(list, false, forColumn);
    for (std::vector<Dependency>::iterator it = list.begin();
        it != list.end(); ++it)
    {
        View *v = dynamic_cast<View *>((*it).getDependentObject());
        if (v && views.end() == std::find(views.begin(), views.end(), v))
            v->getDependentViews(views);
    }

    // add self
    views.push_back(this);
}

void Relation::getDependentChecks(std::vector<CheckConstraint>& checks)
{
    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    // first start a transaction for metadata loading, then lock the relation
    // when objects go out of scope and are destroyed, object will be unlocked
    // before the transaction is committed - any update() calls on observers
    // can possibly use the same transaction
    MetadataLoaderTransaction tr(loader);
    SubjectLocker lock(this);
    wxMBConv* converter = db->getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        "select c.rdb$constraint_name, t.rdb$relation_name, "
        "   t.rdb$trigger_source "
        "from rdb$check_constraints c "
        "join rdb$triggers t on c.rdb$trigger_name = t.rdb$trigger_name "
        "join rdb$dependencies d on "
        "   t.rdb$trigger_name = d.rdb$dependent_name "
        "where d.rdb$depended_on_name = ? "
        "and d.rdb$dependent_type = 2 and d.rdb$depended_on_type = 0 "
        "and t.rdb$trigger_type = 1 and d.rdb$field_name is null "
    );

    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    while (st1->fetch())
    {
        std::string s = st1->getString(0);
        wxString cname(std2wxIdentifier(s, converter));
        s = st1->getString(1);
        wxString table(std2wxIdentifier(s, converter));

        wxString source = wxString(st1->getString(2).c_str(), *converter);

        Table* tab = dynamic_cast<Table*>(db->findRelation(
            Identifier(table)));
        if (!tab)
            continue;

        // check if it exists
        std::vector<CheckConstraint>::iterator it;
        for (it = checks.begin(); it != checks.end(); ++it)
            if ((*it).getTable() == tab && (*it).getName_() == cname)
                break;

        if (it != checks.end())     // already there
            continue;

        CheckConstraint c;
        c.setParent(tab);
        c.setName_(cname);
        c.sourceM = source;
        checks.push_back(c);
    }
}

// STEPS:
// * drop dependent check constraints (checks reference this view)
//      these checks can include other objects that might be dropped here
//      put CREATE of all checks at the end
// * alter all dep. stored procedures (empty)
// * drop dep. views (BUILD DEPENDENCY TREE) + TODO: computed table columns
// * drop this view
// * create this view
// * create dep. views + TODO: computed table columns
// * alter back SPs
// * recreate triggers
// * create checks
// * grant back privileges on all! dropped views
//
// TODO: we don't support computed columns. A table's column (if computed) can
//       reference the view, so view cannot be dropped. Since it is a column,
//       it can be referenced by other view, SP, trigger, etc.
//       All that could get a lot complicated, so we don't support it (yet).
//       P.S. Whoever builds a computed column based on a view, and decides
//            to reference it in other object, deserves the pleasure of
//            building the "rebuild" script manually ;)
wxString Relation::getRebuildSql(const wxString& forColumn)
{
    // 0. prepare stuff
    std::vector<Procedure *> procedures;
    std::vector<FunctionSQL *> functions;
    std::vector<Package *> packages;
    std::vector<CheckConstraint> checks;
    wxString privileges, createTriggers, dropTriggers, dropViews, createViews;
    wxString fkDrop, fkDropSelf, fkCreate, fkCreateSelf, pkDrop, pkCreate;
    wxString idxDrop, idxCreate;
    wxString alterColumnSample;

    // 1. build view list (dependency tree) - ordered by DROP
    std::vector<Relation *> viewList;
    getDependentViews(viewList, forColumn);

    // 2. walk the tree and add stuff
    for (std::vector<Relation *>::iterator vi = viewList.begin();
        vi != viewList.end(); ++vi)
    {
        View *v = dynamic_cast<View*>(*vi);
        if (v)
        {
            dropViews += "DROP VIEW " + v->getQuotedName() + ";\n";
            createViews = v->getCreateSql() + "\n" + createViews;
        }
        else if (!forColumn.IsEmpty() && (*vi) != this)
            continue;
        std::vector<Dependency> list;               // procedures
        std::vector<Trigger *> trigs;
        // the following two lines are maybe not needed as own triggers should
        // be listed as dependencies as well:
        //(*vi)->getTriggers(trigs, Trigger::afterTrigger);   // own triggers
        //(*vi)->getTriggers(trigs, Trigger::beforeTrigger);
        if (v || forColumn.IsEmpty())
            (*vi)->getDependencies(list, false);
        else
            (*vi)->getDependencies(list, false, forColumn);
        for (std::vector<Dependency>::iterator it = list.begin();
            it != list.end(); ++it)
        {
            Procedure *p = dynamic_cast<Procedure *>(
                (*it).getDependentObject());
            if (p && procedures.end() == std::find(procedures.begin(),
                procedures.end(), p))
            {
                procedures.push_back(p);
            }

            Trigger *t = dynamic_cast<Trigger *>((*it).getDependentObject());
            if (t && trigs.end() == std::find(trigs.begin(), trigs.end(), t))
                trigs.push_back(t);

            FunctionSQL *f = dynamic_cast<FunctionSQL *>((*it).getDependentObject());
            if (f && functions.end() == std::find(functions.begin(), functions.end(), f))
                functions.push_back(f);

            Package *pkg = dynamic_cast<Package *>((*it).getDependentObject());
            if (pkg && packages.end() == std::find(packages.begin(), packages.end(), pkg))
                packages.push_back(pkg);
        }
        (*vi)->getDependentChecks(checks);

        for (std::vector<Trigger *>::iterator it = trigs.begin();
            it != trigs.end(); ++it)
        {
            // TODO: this would need a progress indicator that is created
            //       outside of the loop, otherwise several dialogs would be
            //       created and destroyed
            //       besides: this introduces GUI stuff into metadata, so
            //       we first need a global facility to create an instance
            //       of ProgressIndicator
            //       for the time being: don't use a progress indicator
            CreateDDLVisitor cdv(0);
            (*it)->acceptVisitor(&cdv);
            createTriggers += cdv.getSql() + "\n";

            // view's triggers would be dropped together with view anyway
            // but it is much simpler this way
            dropTriggers += "DROP TRIGGER " + (*it)->getQuotedName()
                + ";\n";
        }

        const std::vector<Privilege>* priv = (*vi)->getPrivileges();
        if (priv)
        {
            for (std::vector<Privilege>::const_iterator ci = priv->begin();
                ci != priv->end(); ++ci)
            {
                privileges += (*ci).getSql();
            }
        }
    }

    // only for tables
    Table *t1 = dynamic_cast<Table *>(this);
    if (t1)
    {
        // add own check constraints as well
        std::vector<CheckConstraint> *cc = t1->getCheckConstraints();
        if (cc)
        {
            for (std::vector<CheckConstraint>::iterator ccc = cc->begin();
                ccc != cc->end(); ++ccc)
            {
                if (forColumn.IsEmpty() || (*ccc).hasColumn(forColumn))
                    checks.push_back(*ccc);
            }
        }

        // The following must be done in this order (and reverse for CREATE):
        // a) drop and create foreign keys that reference this table
        // Query incoming foreign keys directly instead of loading FKs for every
        // table in the database.
        DatabasePtr db = getDatabase();
        std::vector<ForeignKey> fkeys;
        {
            MetadataLoader* loader = db->getMetadataLoader();
            MetadataLoaderTransaction tr(loader);
            wxMBConv* conv = db->getCharsetConverter();

            fr::IStatementPtr& stFk = loader->getStatement(
                "select r.rdb$relation_name, r.rdb$constraint_name, i.rdb$field_name, "
                " c.rdb$update_rule, c.rdb$delete_rule, i2.rdb$field_name, r.rdb$index_name "
                "from rdb$relation_constraints r2 "
                "join rdb$ref_constraints c on c.rdb$const_name_uq = r2.rdb$constraint_name "
                "join rdb$relation_constraints r on r.rdb$constraint_name = c.rdb$constraint_name "
                "join rdb$index_segments i on i.rdb$index_name = r.rdb$index_name "
                "join rdb$index_segments i2 on i2.rdb$index_name = r2.rdb$index_name "
                " and i2.rdb$field_position = i.rdb$field_position "
                "where r2.rdb$relation_name = ? "
                " and r.rdb$constraint_type = 'FOREIGN KEY' "
                " and r.rdb$relation_name <> ? "
                "order by 1, 2, i.rdb$field_position"
            );
            std::string selfName = wx2std(getName_(), conv);
            stFk->setString(0, selfName);
            stFk->setString(1, selfName);
            stFk->execute();

            std::vector<ForeignKey> incomingFks;
            ForeignKey* fkp = nullptr;
            wxString lastTableName;
            while (stFk->fetch())
            {
                wxString refTableName(std2wxIdentifier(stFk->getString(0), conv));
                wxString cname(std2wxIdentifier(stFk->getString(1), conv));
                wxString fname(std2wxIdentifier(stFk->getString(2), conv));
                wxString updateRule(std2wxIdentifier(stFk->getString(3), conv));
                wxString deleteRule(std2wxIdentifier(stFk->getString(4), conv));
                wxString refCol(std2wxIdentifier(stFk->getString(5), conv));
                wxString ixname(std2wxIdentifier(stFk->getString(6), conv));

                if (fkp && lastTableName == refTableName && fkp->getName_() == cname)
                {
                    fkp->columnsM.push_back(fname);
                    fkp->referencedColumnsM.push_back(refCol);
                }
                else
                {
                    Table* refTable = dynamic_cast<Table*>(
                        db->findRelation(Identifier(refTableName)));
                    if (!refTable || refTable == t1)
                    {
                        fkp = nullptr;
                        lastTableName.clear();
                        continue;
                    }
                    incomingFks.emplace_back();
                    fkp = &incomingFks.back();
                    lastTableName = refTableName;
                    fkp->setName_(cname);
                    fkp->setParent(refTable);
                    fkp->updateActionM = updateRule;
                    fkp->deleteActionM = deleteRule;
                    fkp->indexNameM = ixname;
                    fkp->referencedTableM = getName_();
                    fkp->columnsM.push_back(fname);
                    fkp->referencedColumnsM.push_back(refCol);
                }
            }
            for (const ForeignKey& fkItem : incomingFks)
            {
                if (forColumn.IsEmpty() || fkItem.hasColumn(forColumn))
                    fkeys.push_back(fkItem);
            }
        }

        // b) drop own primary and unique keys
        PrimaryKeyConstraint* pk = t1->getPrimaryKey();
        if (pk && (forColumn.IsEmpty() || pk->hasColumn(forColumn)))
        {
            pkDrop += "ALTER TABLE " + getQuotedName() +
                " DROP CONSTRAINT " + pk->getQuotedName() + ";\n";
            CreateDDLVisitor cdv(0);
            pk->acceptVisitor(&cdv);
            pkCreate += cdv.getSql();
        }
        std::vector<UniqueConstraint>* c = t1->getUniqueConstraints();
        if (c)
        {
            for (std::vector<UniqueConstraint>::iterator it = c->begin(); it != c->end(); ++it)
            {
                if (!forColumn.IsEmpty() && !(*it).hasColumn(forColumn))
                    continue;
                pkDrop += "ALTER TABLE " + getQuotedName() +
                    " DROP CONSTRAINT " + (*it).getQuotedName() + ";\n";
                CreateDDLVisitor cdv(0);
                (*it).acceptVisitor(&cdv);
                pkCreate += cdv.getSql();
            }
        }

        // b) drop foreign keys (others' and own)
        std::vector<ForeignKey> *fk = t1->getForeignKeys();
        if (fk)
            fkeys.insert(fkeys.end(), fk->begin(), fk->end());
        for (std::vector<ForeignKey>::iterator i2 = fkeys.begin();
            i2 != fkeys.end(); ++i2)
        {
            if (!forColumn.IsEmpty() && !(*i2).hasColumn(forColumn))
                continue;
            fkDrop += "ALTER TABLE " +
                (*i2).getTable()->getQuotedName() +
                " DROP CONSTRAINT " +
                (*i2).getQuotedName() + ";\n";
            CreateDDLVisitor cdv(0);
            (*i2).acceptVisitor(&cdv);
            fkCreate += cdv.getSql();
        }

        //Finally drop indexes for column
        std::vector<Index>* idx = t1->getIndices();
        if (idx)
        {
            for (std::vector<Index>::iterator i3 = idx->begin(); i3 != idx->end(); ++i3)
            {
                if (!forColumn.IsEmpty() && !(*i3).hasColumn(forColumn) || (*i3).isSystem())
                    continue;
                
                idxDrop += (*i3).getDropSqlStatement() + "\n";
                CreateDDLVisitor cdv(0);
                (*i3).acceptVisitor(&cdv);
                idxCreate += cdv.getSql();

            }
        }

        //Create a sample "recreate" column SQL like this:
        /*
        alter table TBL add TMP$COLUMN OLD SAME TYPE;
        update TBL set TMP$COLUMN = OLD_COLUMN;
        alter table TBL drop OLD_COLUMN;
        alter table TBL alter column TMP$COLUMN to OLD_COLUMN;
        alter table TBL alter OLD_COLUMN position OLD_POSITION;
        */
        
        if (!forColumn.IsEmpty())
        {
            ColumnPtr col = t1->findColumn(forColumn);
            if (col)
            {
                alterColumnSample += "/* --Sample to recreate column-- \n\n";
                col->setName_("TMP$COLUMN");
                CreateDDLVisitor cdv(0);
                (*col).acceptVisitor(&cdv);
                alterColumnSample += "ALTER TABLE " +
                        t1->getQuotedName() + " ADD " + cdv.getPrefixSql() + "; --here you can change the type if necessary" + "\n";
                alterColumnSample += cdv.getSuffixSql();
                col->setName_(forColumn);

                alterColumnSample += "COMMIT;\n";

                alterColumnSample += "UPDATE " +
                    t1->getQuotedName() + " SET TMP$COLUMN = " + forColumn + ";--here you can put your logic" + "\n";
                
                alterColumnSample += col->getDropSqlStatement() + ";" + "\n";
                alterColumnSample += "ALTER TABLE " +
                    t1->getQuotedName() + " ALTER COLUMN TMP$COLUMN TO " + forColumn + ";" + "\n";
                alterColumnSample += "ALTER TABLE " +
                    t1->getQuotedName() + " ALTER COLUMN " + forColumn +
                    " POSITION " + wxString::Format("%d", t1->findColumnPosition(forColumn)) + ";" + "\n";
                alterColumnSample += "-- */\n\n\n";
            }
        }
    }

    wxString createChecks, dropChecks;
    for (std::vector<CheckConstraint>::iterator it = checks.begin();
        it != checks.end(); ++it)
    {
        if (!forColumn.IsEmpty() && !(*it).hasColumn(forColumn))
            continue;
        wxString cname = "CONSTRAINT " + (*it).getQuotedName();
        dropChecks += "ALTER TABLE " + (*it).getTable()->getQuotedName()
            + " DROP " + cname + ";\n";
        createChecks += "ALTER TABLE " +
            (*it).getTable()->getQuotedName() + " ADD ";
        if (!(*it).isSystem())
            createChecks += cname;
        createChecks += "\n  " + (*it).sourceM + ";\n";
    }

    wxString sql("SET AUTODDL ON;\n\n");
    sql += dropChecks;
    sql += dropTriggers;
    sql += fkDrop;
    sql += fkDropSelf;
    sql += pkDrop;
    sql += idxDrop;
    for (std::vector<Procedure*>::iterator it = procedures.begin();
        it != procedures.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n"
            + (*it)->getAlterSql(false);
    }
    for (std::vector<FunctionSQL*>::iterator it = functions.begin();
        it != functions.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n"
            + (*it)->getAlterSql(false);
    }
    for (std::vector<Package*>::iterator it = packages.begin();
        it != packages.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n";
        sql += "DROP PACKAGE BODY " + (*it)->getQuotedName() + ";\n";
    }
    sql += dropViews;
    sql += "\n/**************** DROPPING COMPLETE ***************/\n\n";
    
    sql += alterColumnSample;

    sql += createViews;


    for (std::vector<Package*>::iterator it = packages.begin();
        it != packages.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n"
            + (*it)->getAlterBody() + ";\n";
    }

    for (std::vector<FunctionSQL*>::iterator it = functions.begin();
        it != functions.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n"
            + (*it)->getAlterSql(true);
    }
    for (std::vector<Procedure *>::iterator it = procedures.begin();
        it != procedures.end(); ++it)
    {
        sql += "\n/* ------------------------------------------ */\n\n"
            + (*it)->getAlterSql(true);
    }
    sql += createTriggers;
    sql += createChecks;
    sql += pkCreate;
    sql += fkCreateSelf;
    sql += idxCreate;
    sql += fkCreate;
    sql += "/* ------------------------------------------ */\n\n";
    sql += privileges;

    // TODO: restore view and trigger descriptions

    return sql;
}

std::vector<Privilege>* Relation::getPrivileges(bool splitPerGrantor)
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
        "where RDB$RELATION_NAME = ? and rdb$object_type = 0 "
        "order by rdb$user, rdb$user_type, rdb$grantor, rdb$grant_option, rdb$privilege"
    );
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    std::string lastuser;
    std::string lastGrantor;
    int lasttype = -1;
    Privilege *pr = 0;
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

//! load list of triggers for relation
//! link them to triggers in database's collection
void Relation::getTriggers(std::vector<Trigger *>& list,
    Trigger::FiringTime time)
{
    DatabasePtr db = getDatabase();
    MetadataLoader* loader = db->getMetadataLoader();
    MetadataLoaderTransaction tr(loader);
    wxMBConv* converter = db->getCharsetConverter();

    fr::IStatementPtr& st1 = loader->getStatement(
        "select rdb$trigger_name from rdb$triggers"
        " where rdb$relation_name = ?"
        " order by rdb$trigger_sequence"
    );
    st1->setString(0, wx2std(getName_(), converter));
    st1->execute();
    while (st1->fetch())
    {
        std::string name = st1->getString(0);
        Trigger* t = dynamic_cast<Trigger*>(db->findByNameAndType(ntDMLTrigger,
            std2wxIdentifier(name, converter)));
        if (t && t->getFiringTime() == time)
            list.push_back(t);
    }
}

bool Relation::getChildren(std::vector<MetadataItem*>& temp)
{
    if (columnsM.empty())
        return false;
    std::transform(columnsM.begin(), columnsM.end(), std::back_inserter(temp),
        std::mem_fn(&ColumnPtr::get));
    return !columnsM.empty();
}

void Relation::lockChildren()
{
    std::for_each(columnsM.begin(), columnsM.end(),
        std::mem_fn(&Column::lockSubject));
}

void Relation::unlockChildren()
{
    std::for_each(columnsM.begin(), columnsM.end(),
        std::mem_fn(&Column::unlockSubject));
}
