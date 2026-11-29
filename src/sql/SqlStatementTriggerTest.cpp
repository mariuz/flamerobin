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

// Regression test for issue #798:
// "SqlStatement bug on trigger creation" (including RECREATE TRIGGER)

#include <iostream>
#include <memory>

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "sql/SqlStatement.h"
#include "metadata/database.h"
#include "metadata/table.h"
#include "metadata/trigger.h"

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

} // namespace

int main()
{
    bool ok = true;

    std::cout << "Testing SqlStatement trigger parsing (issue #798)...\n";

    DatabasePtr db(new Database());
    db->getTables()->insert("EMP");

    // 1. Exact reproduction from issue #798:
    // CREATE TRIGGER TRG_DISCONNECT_99 ACTIVE ON DISCONNECT POSITION 99 AS ...
    {
        wxString sql =
            "CREATE TRIGGER TRG_DISCONNECT_99 ACTIVE\n"
            "ON DISCONNECT POSITION 99\n"
            "AS\n"
            "BEGIN\n"
            "    /* Please enter trigger code here */\n"
            "END";
        SqlStatement stm(sql, db.get());
        ok = check(stm.getName() == "TRG_DISCONNECT_99",
            "CREATE ACTIVE ON DISCONNECT: trigger name parsed") && ok;
        ok = check(stm.getAction() == actCREATE,
            "CREATE ACTIVE ON DISCONNECT: action is actCREATE") && ok;
        ok = check(stm.getObjectType() == ntDBTrigger,
            "CREATE ACTIVE ON DISCONNECT: objectType is ntDBTrigger") && ok;
        ok = check(stm.isDDL(),
            "CREATE ACTIVE ON DISCONNECT: identified as DDL") && ok;
    }

    // 2. Database triggers with INACTIVE / no active keyword / all db events
    {
        SqlStatement stm1(
            "CREATE TRIGGER TRG_CONNECT INACTIVE ON CONNECT POSITION 0 AS BEGIN END",
            db.get());
        ok = check(stm1.getAction() == actCREATE && stm1.getObjectType() == ntDBTrigger,
            "CREATE INACTIVE ON CONNECT -> actCREATE, ntDBTrigger") && ok;

        SqlStatement stm2(
            "CREATE TRIGGER TRG_TX_START ON TRANSACTION START AS BEGIN END",
            db.get());
        ok = check(stm2.getAction() == actCREATE && stm2.getObjectType() == ntDBTrigger,
            "CREATE ON TRANSACTION START -> actCREATE, ntDBTrigger") && ok;

        SqlStatement stm3(
            "CREATE OR ALTER TRIGGER TRG_TX_COMMIT ACTIVE ON TRANSACTION COMMIT AS BEGIN END",
            db.get());
        ok = check(stm3.getAction() == actCREATE && stm3.getObjectType() == ntDBTrigger,
            "CREATE OR ALTER new ACTIVE ON TRANSACTION COMMIT -> actCREATE, ntDBTrigger") && ok;

        SqlStatement stm4(
            "RECREATE TRIGGER TRG_TX_ROLLBACK ACTIVE ON TRANSACTION ROLLBACK AS BEGIN END",
            db.get());
        ok = check(stm4.getAction() == actCREATE && stm4.getObjectType() == ntDBTrigger,
            "RECREATE new ACTIVE ON TRANSACTION ROLLBACK -> actCREATE, ntDBTrigger") && ok;
    }

    // 3. DDL triggers: [ACTIVE | INACTIVE] {BEFORE | AFTER} <ddl_event>
    {
        SqlStatement stm1(
            "CREATE TRIGGER TRG_DDL_1 ACTIVE BEFORE CREATE TABLE AS BEGIN END",
            db.get());
        ok = check(stm1.getAction() == actCREATE && stm1.getObjectType() == ntDDLTrigger,
            "CREATE ACTIVE BEFORE CREATE TABLE -> actCREATE, ntDDLTrigger") && ok;

        SqlStatement stm2(
            "CREATE TRIGGER TRG_DDL_2 INACTIVE AFTER ANY DDL STATEMENT POSITION 10 AS BEGIN END",
            db.get());
        ok = check(stm2.getAction() == actCREATE && stm2.getObjectType() == ntDDLTrigger,
            "CREATE INACTIVE AFTER ANY DDL STATEMENT -> actCREATE, ntDDLTrigger") && ok;

        SqlStatement stm3(
            "RECREATE TRIGGER TRG_DDL_3 BEFORE DROP PROCEDURE AS BEGIN END",
            db.get());
        ok = check(stm3.getAction() == actCREATE && stm3.getObjectType() == ntDDLTrigger,
            "RECREATE new BEFORE DROP PROCEDURE -> actCREATE, ntDDLTrigger") && ok;

        SqlStatement stm4(
            "CREATE OR ALTER TRIGGER TRG_DDL_4 ACTIVE AFTER ALTER FUNCTION AS BEGIN END",
            db.get());
        ok = check(stm4.getAction() == actCREATE && stm4.getObjectType() == ntDDLTrigger,
            "CREATE OR ALTER new ACTIVE AFTER ALTER FUNCTION -> actCREATE, ntDDLTrigger") && ok;
    }

    // 4. Legacy relation triggers: FOR <tablename> [ACTIVE | INACTIVE] {BEFORE | AFTER} ...
    {
        SqlStatement stm1(
            "CREATE TRIGGER TRG_EMP_BI FOR EMP ACTIVE BEFORE INSERT POSITION 0 AS BEGIN END",
            db.get());
        ok = check(stm1.getAction() == actCREATE && stm1.getObjectType() == ntDMLTrigger,
            "CREATE FOR EMP ACTIVE BEFORE INSERT -> actCREATE, ntDMLTrigger") && ok;
        ok = check(stm1.getCreateTriggerRelation() != nullptr
            && stm1.getCreateTriggerRelation()->getName_() == "EMP",
            "CREATE FOR EMP: getCreateTriggerRelation() finds EMP") && ok;

        SqlStatement stm2(
            "RECREATE TRIGGER TRG_EMP_AI FOR EMP INACTIVE AFTER INSERT OR UPDATE AS BEGIN END",
            db.get());
        ok = check(stm2.getAction() == actCREATE && stm2.getObjectType() == ntDMLTrigger,
            "RECREATE new FOR EMP INACTIVE AFTER INSERT OR UPDATE -> actCREATE, ntDMLTrigger") && ok;
        ok = check(stm2.getCreateTriggerRelation() != nullptr
            && stm2.getCreateTriggerRelation()->getName_() == "EMP",
            "RECREATE FOR EMP: getCreateTriggerRelation() finds EMP") && ok;
    }

    // 5. SQL-2003 relation triggers: [ACTIVE | INACTIVE] {BEFORE | AFTER} <mutation_list> ON <tablename>
    {
        SqlStatement stm1(
            "CREATE TRIGGER TRG_EMP_SQL1 ACTIVE BEFORE INSERT OR UPDATE ON EMP POSITION 0 AS BEGIN END",
            db.get());
        ok = check(stm1.getAction() == actCREATE && stm1.getObjectType() == ntDMLTrigger,
            "CREATE ACTIVE BEFORE INSERT OR UPDATE ON EMP -> actCREATE, ntDMLTrigger") && ok;
        ok = check(stm1.getCreateTriggerRelation() != nullptr
            && stm1.getCreateTriggerRelation()->getName_() == "EMP",
            "CREATE SQL-2003 trigger ON EMP: getCreateTriggerRelation() finds EMP") && ok;

        SqlStatement stm2(
            "RECREATE TRIGGER TRG_EMP_SQL2 INACTIVE AFTER DELETE ON EMP AS BEGIN END",
            db.get());
        ok = check(stm2.getAction() == actCREATE && stm2.getObjectType() == ntDMLTrigger,
            "RECREATE new INACTIVE AFTER DELETE ON EMP -> actCREATE, ntDMLTrigger") && ok;
        ok = check(stm2.getCreateTriggerRelation() != nullptr
            && stm2.getCreateTriggerRelation()->getName_() == "EMP",
            "RECREATE SQL-2003 trigger ON EMP: getCreateTriggerRelation() finds EMP") && ok;

        SqlStatement stm3(
            "CREATE TRIGGER TRG_EMP_SQL3 BEFORE UPDATE ON EMP AS BEGIN END",
            db.get());
        ok = check(stm3.getAction() == actCREATE && stm3.getObjectType() == ntDMLTrigger,
            "CREATE BEFORE UPDATE ON EMP (no ACTIVE keyword) -> actCREATE, ntDMLTrigger") && ok;
    }

    // 6. Existing triggers in database: RECREATE, CREATE OR ALTER, ALTER, DROP
    db->getDBTriggers()->insert("EXISTING_DB_TRG");
    db->getDDLTriggers()->insert("EXISTING_DDL_TRG");
    db->getDMLTriggers()->insert("EXISTING_DML_TRG");

    {
        SqlStatement stmRecreateDb(
            "RECREATE TRIGGER EXISTING_DB_TRG ACTIVE ON DISCONNECT AS BEGIN END",
            db.get());
        ok = check(stmRecreateDb.getAction() == actALTER
            && stmRecreateDb.getObjectType() == ntDBTrigger
            && stmRecreateDb.getObject() != nullptr,
            "RECREATE existing DBTrigger -> actALTER, ntDBTrigger, object found") && ok;

        SqlStatement stmCoaDdl(
            "CREATE OR ALTER TRIGGER EXISTING_DDL_TRG ACTIVE BEFORE CREATE TABLE AS BEGIN END",
            db.get());
        ok = check(stmCoaDdl.getAction() == actALTER
            && stmCoaDdl.getObjectType() == ntDDLTrigger
            && stmCoaDdl.getObject() != nullptr,
            "CREATE OR ALTER existing DDLTrigger -> actALTER, ntDDLTrigger, object found") && ok;

        SqlStatement stmRecreateDml(
            "RECREATE TRIGGER EXISTING_DML_TRG FOR EMP ACTIVE BEFORE INSERT AS BEGIN END",
            db.get());
        ok = check(stmRecreateDml.getAction() == actALTER
            && stmRecreateDml.getObjectType() == ntDMLTrigger
            && stmRecreateDml.getObject() != nullptr,
            "RECREATE existing DMLTrigger -> actALTER, ntDMLTrigger, object found") && ok;

        // ALTER TRIGGER without event clause (e.g. ALTER TRIGGER name INACTIVE / AS ...)
        SqlStatement stmAlterDb("ALTER TRIGGER EXISTING_DB_TRG INACTIVE", db.get());
        ok = check(stmAlterDb.getAction() == actALTER
            && stmAlterDb.getObjectType() == ntDBTrigger
            && stmAlterDb.getObject() != nullptr,
            "ALTER TRIGGER EXISTING_DB_TRG INACTIVE -> actALTER, ntDBTrigger") && ok;

        SqlStatement stmAlterDdl("ALTER TRIGGER EXISTING_DDL_TRG POSITION 5", db.get());
        ok = check(stmAlterDdl.getAction() == actALTER
            && stmAlterDdl.getObjectType() == ntDDLTrigger
            && stmAlterDdl.getObject() != nullptr,
            "ALTER TRIGGER EXISTING_DDL_TRG POSITION 5 -> actALTER, ntDDLTrigger") && ok;

        SqlStatement stmAlterDml("ALTER TRIGGER EXISTING_DML_TRG ACTIVE", db.get());
        ok = check(stmAlterDml.getAction() == actALTER
            && stmAlterDml.getObjectType() == ntDMLTrigger
            && stmAlterDml.getObject() != nullptr,
            "ALTER TRIGGER EXISTING_DML_TRG ACTIVE -> actALTER, ntDMLTrigger") && ok;

        // DROP TRIGGER for all 3 types
        SqlStatement stmDropDb("DROP TRIGGER EXISTING_DB_TRG", db.get());
        ok = check(stmDropDb.getAction() == actDROP
            && stmDropDb.getObjectType() == ntDBTrigger
            && stmDropDb.getObject() != nullptr,
            "DROP TRIGGER EXISTING_DB_TRG -> actDROP, ntDBTrigger") && ok;

        SqlStatement stmDropDdl("DROP TRIGGER EXISTING_DDL_TRG", db.get());
        ok = check(stmDropDdl.getAction() == actDROP
            && stmDropDdl.getObjectType() == ntDDLTrigger
            && stmDropDdl.getObject() != nullptr,
            "DROP TRIGGER EXISTING_DDL_TRG -> actDROP, ntDDLTrigger") && ok;

        SqlStatement stmDropDml("DROP TRIGGER EXISTING_DML_TRG", db.get());
        ok = check(stmDropDml.getAction() == actDROP
            && stmDropDml.getObjectType() == ntDMLTrigger
            && stmDropDml.getObject() != nullptr,
            "DROP TRIGGER EXISTING_DML_TRG -> actDROP, ntDMLTrigger") && ok;
    }

    // 7. Null database pointer safety
    {
        SqlStatement stmNullDb(
            "CREATE TRIGGER TRG_DISCONNECT_99 ACTIVE ON DISCONNECT POSITION 99 AS BEGIN END",
            nullptr);
        ok = check(stmNullDb.getObjectType() == ntDBTrigger,
            "Null db: CREATE TRIGGER ACTIVE ON DISCONNECT -> ntDBTrigger") && ok;

        SqlStatement stmNullDrop("DROP TRIGGER TRG_DISCONNECT_99", nullptr);
        ok = check(stmNullDrop.getObjectType() == ntDMLTrigger && stmNullDrop.getAction() == actDROP,
            "Null db: DROP TRIGGER does not crash") && ok;
    }

    if (ok)
        std::cout << "\nAll SqlStatement trigger tests passed.\n";
    else
        std::cout << "\nSome SqlStatement trigger tests failed.\n";

    return ok ? 0 : 1;
}
