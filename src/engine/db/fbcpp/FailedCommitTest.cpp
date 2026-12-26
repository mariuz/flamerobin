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

// Regression test for issue #888:
// When COMMIT fails for a normal Firebird reason (constraint violation,
// trigger exception, conflict, etc.), FbCppTransaction must keep the
// transaction active so pending work is preserved and the user can fix the
// problem and retry COMMIT, or explicitly ROLLBACK. Only dead-connection or
// invalid-handle errors should discard the transaction.

#include <cstdlib>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include <fb-cpp/Exception.h>

#include "engine/db/DatabaseFactory.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "engine/db/TestUtils.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppTransaction.h"
#include "firebird/constants.h"

using fr_test::check;

namespace
{

fbcpp::DatabaseException makeDbException(const std::vector<std::intptr_t>& statusVec)
{
    return fbcpp::DatabaseException(fr::FbCppDatabase::getClient(), statusVec.data());
}

bool testErrorClassification()
{
    std::cout << "Testing dead-connection error classification..." << std::endl;
    bool ok = true;

    const std::intptr_t deadCodes[] = {
        isc_bad_db_handle,
        isc_bad_trans_handle,
        isc_unavailable,
        isc_shutinprog,
        isc_shutdown,
        isc_conn_lost,
        isc_network_error,
        isc_net_read_err,
        isc_net_write_err,
        isc_lost_db_connection,
        isc_att_shutdown,
        isc_net_server_shutdown,
    };

    for (std::intptr_t code : deadCodes)
    {
        auto ex = makeDbException({ isc_arg_gds, code, isc_arg_end });
        ok = check(fr::FbCppTransaction::isConnectionOrHandleLost(ex),
            ("dead error code " + std::to_string(code) + " is classified as lost").c_str()) && ok;
    }

    // Secondary GDS code in status vector (e.g., network error wrapping net_read_err)
    {
        auto ex = makeDbException({
            isc_arg_gds, isc_except,
            isc_arg_gds, isc_lost_db_connection,
            isc_arg_end
        });
        ok = check(fr::FbCppTransaction::isConnectionOrHandleLost(ex),
            "secondary lost_db_connection code in status vector is classified as lost") && ok;
    }

    // SQLSTATE 08003 / 08006 (covers FB 4/5+ connection shutdown errors)
    {
        const char* sqlState08003 = "08003";
        auto ex1 = makeDbException({
            isc_arg_gds, isc_random,
            isc_arg_sql_state, reinterpret_cast<std::intptr_t>(sqlState08003),
            isc_arg_end
        });
        ok = check(fr::FbCppTransaction::isConnectionOrHandleLost(ex1),
            "SQLSTATE 08003 is classified as lost") && ok;

        const char* sqlState08006 = "08006";
        auto ex2 = makeDbException({
            isc_arg_gds, isc_random,
            isc_arg_sql_state, reinterpret_cast<std::intptr_t>(sqlState08006),
            isc_arg_end
        });
        ok = check(fr::FbCppTransaction::isConnectionOrHandleLost(ex2),
            "SQLSTATE 08006 is classified as lost") && ok;
    }

    // Normal commit/execution errors must NOT be treated as dead handles
    const std::intptr_t recoverableCodes[] = {
        isc_foreign_key,
        isc_unique_key_violation,
        isc_check_constraint,
        isc_except,
        isc_deadlock,
        isc_update_conflict,
        isc_lock_conflict,
        isc_depend_on_uncommitted_rel,
        isc_cancelled,
    };

    for (std::intptr_t code : recoverableCodes)
    {
        auto ex = makeDbException({ isc_arg_gds, code, isc_arg_end });
        ok = check(!fr::FbCppTransaction::isConnectionOrHandleLost(ex),
            ("recoverable error code " + std::to_string(code) + " keeps transaction active").c_str()) && ok;
    }

    return ok;
}

void execSql(const fr::IDatabasePtr& db, const fr::ITransactionPtr& tr, const std::string& sql)
{
    fr::IStatementPtr st = db->createStatement(tr);
    st->prepare(sql);
    st->execute();
}

int queryCount(const fr::IDatabasePtr& db, const fr::ITransactionPtr& tr, const std::string& sql)
{
    fr::IStatementPtr st = db->createStatement(tr);
    st->prepare(sql);
    st->execute();
    if (!st->fetch())
        return -1;
    return static_cast<int>(st->getInt64(0));
}

bool testLiveFailedCommit(const std::string& server)
{
    std::cout << "Testing live Firebird failed COMMIT preservation (#888)..." << std::endl;
    bool ok = true;

    const std::string dbPath = fr_test::getTestDbPath("failed_commit_888");
    fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
    db->setConnectionString(server + ":" + dbPath);
    db->setCredentials("SYSDBA", "masterkey");
    db->setCharset("UTF8");

    try
    {
        db->create(8192, 3);
        db->connect();

        fr::ITransactionPtr tr = db->createTransaction();

        // Setup schema using an ON TRANSACTION COMMIT trigger so COMMIT fails
        // reliably at commit time across Firebird 3, 4, 5, and 6 (FB 6
        // validates ALTER TABLE ADD FOREIGN KEY at DDL execution time).
        tr->start();
        execSql(db, tr, "CREATE TABLE LOG_TEST (TXT VARCHAR(20))");
        execSql(db, tr, "CREATE EXCEPTION COMMIT_BLOCKED 'Blocked at commit'");
        execSql(db, tr,
            "CREATE TRIGGER TRG_ON_COMMIT ACTIVE ON TRANSACTION COMMIT AS "
            "BEGIN "
            "  IF (EXISTS (SELECT 1 FROM LOG_TEST WHERE TXT = 'block')) THEN "
            "    EXCEPTION COMMIT_BLOCKED; "
            "END");
        tr->commit();

        // 1. Insert pending row + blocking row, then attempt COMMIT
        tr->start();
        execSql(db, tr, "INSERT INTO LOG_TEST (TXT) VALUES ('pending')");
        execSql(db, tr, "INSERT INTO LOG_TEST (TXT) VALUES ('block')");

        bool commitFailed = false;
        try
        {
            tr->commit();
        }
        catch (const std::exception& e)
        {
            commitFailed = true;
            std::cout << "  Expected commit failure: " << e.what() << std::endl;
        }
        ok = check(commitFailed, "COMMIT blocked by ON TRANSACTION COMMIT trigger throws") && ok;
        ok = check(tr->isActive(), "Transaction remains active after failed COMMIT") && ok;

        // Pending rows must still be visible in the same active transaction
        ok = check(queryCount(db, tr, "SELECT COUNT(*) FROM LOG_TEST") == 2,
            "Pending rows are still visible in the same transaction after failed COMMIT") && ok;

        // Fix the blocker and commit again in the same transaction
        execSql(db, tr, "DELETE FROM LOG_TEST WHERE TXT = 'block'");
        tr->commit();
        ok = check(!tr->isActive(), "Transaction is inactive after retry COMMIT succeeds") && ok;

        // Verify persisted row in a fresh transaction
        tr->start();
        ok = check(queryCount(db, tr, "SELECT COUNT(*) FROM LOG_TEST") == 1,
            "Pending row is persisted after fixing blocker and retrying COMMIT") && ok;
        tr->commit();

        // 2. Rollback after failed COMMIT must cleanly discard pending work
        tr->start();
        execSql(db, tr, "INSERT INTO LOG_TEST (TXT) VALUES ('pending_rb')");
        execSql(db, tr, "INSERT INTO LOG_TEST (TXT) VALUES ('block')");

        bool commitFailed2 = false;
        try
        {
            tr->commit();
        }
        catch (const std::exception&)
        {
            commitFailed2 = true;
        }
        ok = check(commitFailed2, "Second blocked COMMIT throws") && ok;
        ok = check(tr->isActive(), "Transaction remains active before explicit ROLLBACK") && ok;

        tr->rollback();
        ok = check(!tr->isActive(), "Explicit ROLLBACK after failed COMMIT succeeds") && ok;

        tr->start();
        ok = check(queryCount(db, tr, "SELECT COUNT(*) FROM LOG_TEST") == 1,
            "Row inserted before rolled-back failed COMMIT is discarded") && ok;
        tr->commit();

        db->disconnect();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "live failed commit test");
        ok = false;
    }

    try
    {
        db->drop();
    }
    catch (...)
    {
    }
    return ok;
}

} // namespace

int main()
{
    bool ok = testErrorClassification();

    const char* server = std::getenv("IBPP_TEST_SERVER");
    if (server && *server)
        ok = testLiveFailedCommit(server) && ok;
    else
        std::cout << "  SKIPPED: IBPP_TEST_SERVER is not set (live Firebird #888 test)" << std::endl;

    if (ok)
        std::cout << "All FailedCommitTest checks PASSED." << std::endl;
    return ok ? 0 : 1;
}
