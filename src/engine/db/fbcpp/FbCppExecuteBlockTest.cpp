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

// Regression test for GitHub issue #779:
// Crash after executing EXECUTE BLOCK with parameters, sub-procedures and BLOB
// output when fetching all rows or executing a subsequent statement.

#include <wx/wxprec.h>
#ifndef WX_PRECOMP
    #include <wx/wx.h>
#endif

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/db/DatabaseFactory.h"
#include "engine/db/TestUtils.h"
#include "engine/db/fbcpp/FbCppBlob.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppExtensions.h"
#include "engine/db/fbcpp/FbCppStatement.h"
#include "engine/db/fbcpp/FbCppTransaction.h"

namespace
{

bool check(bool cond, const char* msg)
{
    if (cond)
        return true;
    std::cerr << "FAIL: " << msg << "\n";
    return false;
}

bool testExecuteBlockParameterPreprocessing()
{
    bool ok = true;

    // 1. Exact structure from issue #779: leading newline after SET TERM ^;,
    // 5 named input parameters, DECLARE PROCEDURE sub-procedures, comments,
    // and PSQL :VAR references (:LLENGTH, :TABLE_NAME, :FIELD_NAME, :NEW_VALUE, :LHITS).
    const std::string issue779Sql = R"SQL(
execute block (
    XSEARCHTERM     varchar( 200) = :SEARCH_TERM,
    XREPLACEMENT    varchar( 200) = :REPLACEMENT,
    XCASESENSITIVE  boolean = :CASE_SENSITIVE,
    XWHOLEWORDSONLY boolean = :WHOLE_WORDS_ONLY,
    XPREVIEWONLY    boolean = :PREVIEW_ONLY)
returns (
    TABLE_NAME varchar( 63) character set UTF8,
    FIELD_NAME varchar( 63) character set UTF8,
    OLD_VALUE  blob sub_type TEXT,
    NEW_VALUE  blob sub_type TEXT,
    STATUS     varchar( 100))
as
    declare variable LLENGTH integer;
    declare procedure REPLACETEXT (
        XTEXT varchar(8191))
    returns (
        XNEW varchar(8191),
        XHITS integer)
    as
    begin
        XNEW = XTEXT;
        XHITS = 1;
    end
begin
    for select trim(RF.RDB$RELATION_NAME), trim(RF.RDB$FIELD_NAME)
        from RDB$RELATION_FIELDS RF
        where RF.RDB$FIELD_POSITION >= :LLENGTH
        into :TABLE_NAME, :FIELD_NAME
    do
    begin
        execute procedure REPLACETEXT(:OLD_VALUE)
            returning_values :NEW_VALUE, :LHITS;
        suspend;
    end
end
)SQL";

    std::vector<std::string> params;
    std::string processed = fr::FbCppStatement::preprocessSqlForParameters(issue779Sql, params);

    const std::vector<std::string> expectedParams = {
        "SEARCH_TERM", "REPLACEMENT", "CASE_SENSITIVE", "WHOLE_WORDS_ONLY", "PREVIEW_ONLY"
    };
    ok = check(params == expectedParams,
        "issue #779 EXECUTE BLOCK extracts only the 5 header input parameters") && ok;
    ok = check(processed.find(":LLENGTH") != std::string::npos,
        "PSQL :LLENGTH inside body is preserved untouched") && ok;
    ok = check(processed.find("into :TABLE_NAME, :FIELD_NAME") != std::string::npos,
        "PSQL INTO :TABLE_NAME, :FIELD_NAME is preserved untouched") && ok;
    ok = check(processed.find("returning_values :NEW_VALUE, :LHITS") != std::string::npos,
        "PSQL RETURNING_VALUES :NEW_VALUE, :LHITS is preserved untouched") && ok;

    // 2. Parameter name containing BEGIN (e.g. :BEGIN_DATE) in EXECUTE BLOCK header
    // must NOT prematurely stop replacing subsequent header parameters!
    const std::string beginParamSql =
        "  /* comment */\n"
        "  EXECUTE BLOCK (D1 DATE = :BEGIN_DATE, D2 DATE = :END_DATE)\n"
        "  RETURNS (OUT_D DATE)\n"
        "  AS\n"
        "    DECLARE VARIABLE V DATE;\n"
        "  BEGIN\n"
        "    V = :OUT_D;\n"
        "    SUSPEND;\n"
        "  END;";

    std::vector<std::string> beginParams;
    std::string beginProcessed =
        fr::FbCppStatement::preprocessSqlForParameters(beginParamSql, beginParams);
    const std::vector<std::string> expectedBeginParams = { "BEGIN_DATE", "END_DATE" };
    ok = check(beginParams == expectedBeginParams,
        "header parameter named :BEGIN_DATE does not truncate header parameter scan") && ok;
    ok = check(beginProcessed.find("V = :OUT_D;") != std::string::npos,
        "PSQL variable :OUT_D after AS BEGIN is preserved") && ok;
    ok = check(beginProcessed.back() != ';',
        "trailing semicolon stripped") && ok;

    // 3. EXECUTE BLOCK without input parameter list must not touch any :VAR
    const std::string noInputBlock =
        "\nEXECUTE BLOCK RETURNS (ID INT) AS BEGIN SELECT 1 FROM RDB$DATABASE INTO :ID; SUSPEND; END";
    std::vector<std::string> noInputParams;
    std::string noInputProcessed =
        fr::FbCppStatement::preprocessSqlForParameters(noInputBlock, noInputParams);
    ok = check(noInputParams.empty(),
        "parameterless EXECUTE BLOCK reports zero host parameters") && ok;
    ok = check(noInputProcessed.find("INTO :ID") != std::string::npos,
        "parameterless EXECUTE BLOCK preserves INTO :ID") && ok;

    // 4. Escaped quotes in regular SELECT do not confuse parameter replacement
    const std::string quotedSql =
        "SELECT 'it''s :NOT_A_PARAM', :REAL_PARAM FROM RDB$DATABASE";
    std::vector<std::string> quotedParams;
    std::string quotedProcessed =
        fr::FbCppStatement::preprocessSqlForParameters(quotedSql, quotedParams);
    const std::vector<std::string> expectedQuoted = { "REAL_PARAM" };
    ok = check(quotedParams == expectedQuoted,
        "escaped single quotes do not leak fake parameters") && ok;
    ok = check(quotedProcessed.find("'it''s :NOT_A_PARAM'") != std::string::npos,
        "string literal with escaped quote preserved") && ok;

    return ok;
}

bool testDisconnectedBlobHandleSafety()
{
    bool ok = true;

    auto db = std::make_shared<fr::FbCppDatabase>();
    fbcpp::BlobId fakeId;
    fakeId.id.gds_quad_high = 1;
    fakeId.id.gds_quad_low = 1;

    // Constructing and calling open()/close() on FbCppBlob when transaction/connection
    // is inactive must throw a clean std::runtime_error instead of dereferencing
    // dangling references or crashing (#779).
    fr::FbCppBlob orphanBlob(db, nullptr, fakeId);
    bool threwCleanly = false;
    try
    {
        orphanBlob.open();
    }
    catch (const std::runtime_error&)
    {
        threwCleanly = true;
    }
    ok = check(threwCleanly,
        "opening FbCppBlob without active transaction throws clean std::runtime_error") && ok;

    orphanBlob.close();
    orphanBlob.cancel();
    return ok;
}

struct RefCountTracker
{
    int liveRefCount = 0;
    int destroyCount = 0;
    bool doubleReleaseDetected = false;
};

class MockFbHandle
{
public:
    explicit MockFbHandle(RefCountTracker& tracker)
        : trackerM(tracker)
    {
        trackerM.liveRefCount = 1;
    }

    void addRef() noexcept
    {
        ++trackerM.liveRefCount;
    }

    int release() noexcept
    {
        if (trackerM.liveRefCount <= 0)
        {
            trackerM.doubleReleaseDetected = true;
            return -1;
        }
        int rc = --trackerM.liveRefCount;
        if (rc == 0)
        {
            ++trackerM.destroyCount;
            delete this;
        }
        return rc;
    }

    void terminalCloseSuccess()
    {
        // Mirrors Why::YHelper::destroy2(DF_RELEASE) in Firebird's yvalve:
        // a successful terminal call (close/free/commit/rollback/detach)
        // consumes one reference count on the handle.
        release();
    }

    void terminalCloseError()
    {
        // Mirrors Why::done() when IStatus::STATE_ERRORS is set:
        // does NOT consume a reference count and throws via StatusWrapper.
        throw std::runtime_error("simulated Firebird status error");
    }

private:
    RefCountTracker& trackerM;
};

bool testCloseAndResetFbRefNoDoubleRelease()
{
    bool ok = true;

    // 1. Successful terminal close must drop refCount 1 -> 0 exactly once
    //    without triggering a second release() on freed memory (#779).
    {
        RefCountTracker tracker;
        fbcpp::FbRef<MockFbHandle> ref(new MockFbHandle(tracker));
        fbcpp::detail::closeAndResetFbRef(ref, [](MockFbHandle* raw) {
            raw->terminalCloseSuccess();
        });
        ok = check(!ref, "closeAndResetFbRef resets FbRef to nullptr on success") && ok;
        ok = check(tracker.liveRefCount == 0, "handle refCount reaches 0 on success") && ok;
        ok = check(tracker.destroyCount == 1, "handle destroyed exactly once on success") && ok;
        ok = check(!tracker.doubleReleaseDetected,
            "no double-release on successful terminal close") && ok;
    }

    // 2. Failing terminal close (throws before consuming ref) must restore
    //    refCount to 1 and cleanly release once when FbRef is destroyed.
    {
        RefCountTracker tracker;
        {
            fbcpp::FbRef<MockFbHandle> ref(new MockFbHandle(tracker));
            bool caught = false;
            try
            {
                fbcpp::detail::closeAndResetFbRef(ref, [](MockFbHandle* raw) {
                    raw->terminalCloseError();
                });
            }
            catch (const std::runtime_error&)
            {
                caught = true;
            }
            ok = check(caught, "closeAndResetFbRef propagates terminal close exception") && ok;
            ok = check(static_cast<bool>(ref), "FbRef retains handle when terminal close fails") && ok;
            ok = check(tracker.liveRefCount == 1,
                "guard addRef is balanced on exception (refCount == 1)") && ok;
            ok = check(tracker.destroyCount == 0, "handle not prematurely destroyed on error") && ok;
        }
        ok = check(tracker.liveRefCount == 0 && tracker.destroyCount == 1
            && !tracker.doubleReleaseDetected,
            "FbRef destructor releases failed handle cleanly exactly once") && ok;
    }

    return ok;
}

bool testLiveExecuteBlockBlobsAndSubsequentStatements()
{
    const char* envServer = std::getenv("IBPP_TEST_SERVER");
    const std::string serverName = envServer ? envServer : "";
    if (serverName.empty())
    {
        std::cout << "IBPP_TEST_SERVER is not set, skipping live Firebird #779 test.\n";
        return true;
    }

    bool ok = true;
    const std::string dbPath = fr_test::getTestDbPath("issue_779_exec_block");
    const std::string fullConn = serverName + ":" + dbPath;

    fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
    db->setConnectionString(fullConn);
    db->setCredentials("SYSDBA", "masterkey");
    db->setCharset("UTF8");

    try
    {
        db->create(8192, 3);
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "create issue_779 test database");
        return false;
    }

    try
    {
        // Create a table with BLOB SUB_TYPE TEXT data and populate rows so the
        // EXECUTE BLOCK exercises sub-procedures, EXECUTE STATEMENT, BLOB
        // replacement, and 6,236 returned rows (12,472 BLOB open/read/close cycles).
        {
            fr::ITransactionPtr ddlTr = db->createTransaction();
            ddlTr->start();
            fr::IStatementPtr ddlSt = db->createStatement(ddlTr);
            ddlSt->prepare(
                "CREATE TABLE T779 ("
                "  ID INTEGER NOT NULL PRIMARY KEY,"
                "  NOTE BLOB SUB_TYPE TEXT CHARACTER SET UTF8"
                ")");
            ddlSt->execute();
            ddlSt.reset();
            ddlTr->commit();
        }

        {
            fr::ITransactionPtr seedTr = db->createTransaction();
            seedTr->start();
            fr::IStatementPtr seedSt = db->createStatement(seedTr);
            seedSt->prepare(
                "EXECUTE BLOCK AS "
                "  DECLARE VARIABLE I INTEGER = 1; "
                "BEGIN "
                "  WHILE (I <= 6236) DO "
                "  BEGIN "
                "    INSERT INTO T779 (ID, NOTE) VALUES (:I, 'alpha old_token omega #' || :I); "
                "    I = I + 1; "
                "  END "
                "END");
            seedSt->execute();
            seedSt.reset();
            seedTr->commit();
        }

        fr::ITransactionPtr tr = db->createTransaction();
        tr->start();

        const std::string execBlockSql = R"SQL(
EXECUTE BLOCK (
    SUCHEN VARCHAR(100) = :SUCHEN,
    ERSETZEN VARCHAR(100) = :ERSETZEN
)
RETURNS (
    TABELLE VARCHAR(63),
    PK_WERT INTEGER,
    BLOB_VORHER BLOB SUB_TYPE TEXT,
    BLOB_NACHHER BLOB SUB_TYPE TEXT
)
AS
    DECLARE PROCEDURE REPLACE_BLOB_TEXT (
        IN_BLOB BLOB SUB_TYPE TEXT,
        FIND_STR VARCHAR(100),
        REPL_STR VARCHAR(100)
    )
    RETURNS (
        OUT_BLOB BLOB SUB_TYPE TEXT
    )
    AS
    BEGIN
        OUT_BLOB = REPLACE(IN_BLOB, FIND_STR, REPL_STR);
        SUSPEND;
    END
BEGIN
    TABELLE = 'T779';
    FOR EXECUTE STATEMENT
        'SELECT ID, NOTE FROM T779 WHERE NOTE CONTAINING ''' || :SUCHEN || ''' ORDER BY ID'
        INTO :PK_WERT, :BLOB_VORHER
    DO
    BEGIN
        SELECT OUT_BLOB
        FROM REPLACE_BLOB_TEXT(:BLOB_VORHER, :SUCHEN, :ERSETZEN)
        INTO :BLOB_NACHHER;

        EXECUTE STATEMENT ('UPDATE T779 SET NOTE = :NEW_VAL WHERE ID = :PK')
            (NEW_VAL := :BLOB_NACHHER, PK := :PK_WERT);
        SUSPEND;
    END
END
)SQL";

        fr::IStatementPtr st = db->createStatement(tr);
        st->prepare(execBlockSql);
        ok = check(st->getParameterCount() == 2,
            "live EXECUTE BLOCK prepares 2 input parameters") && ok;
        st->setString(0, "old_token");
        st->setString(1, "new_token");
        st->execute();

        int fetchedRows = 0;
        std::vector<fr::IBlobPtr> retainedBlobs;
        retainedBlobs.reserve(6236 * 2);

        while (st->fetch())
        {
            ++fetchedRows;
            for (int col : {2, 3})
            {
                fr::IBlobPtr blob = st->getBlob(col);
                blob->open();
                char buf[128] = {};
                int n = blob->read(buf, sizeof(buf) - 1);
                blob->close();
                if (fetchedRows == 1 || fetchedRows == 6236)
                {
                    std::string text(buf, static_cast<size_t>(std::max(0, n)));
                    if (col == 2)
                    {
                        ok = check(text.find("old_token") != std::string::npos,
                            "BLOB_VORHER contains original text") && ok;
                    }
                    else
                    {
                        ok = check(text.find("new_token") != std::string::npos,
                            "BLOB_NACHHER contains replaced text") && ok;
                    }
                }
                retainedBlobs.push_back(std::move(blob));
            }
        }

        ok = check(fetchedRows == 6236,
            "live EXECUTE BLOCK fetched all 6,236 rows to EOF") && ok;

        // Reproduce exact ExecuteSqlFrame teardown order before executing a new
        // statement in the same SQL editor: clear retained row/BLOB buffers,
        // close & release statementM, then prepare & execute next statements.
        retainedBlobs.clear();
        st->close();
        st.reset();

        // Execute subsequent statements in the SAME transaction and attachment (#779).
        fr::IStatementPtr nextSt1 = db->createStatement(tr);
        nextSt1->prepare("SELECT COUNT(*) FROM T779 WHERE NOTE CONTAINING 'new_token'");
        nextSt1->execute();
        ok = check(nextSt1->fetch() && nextSt1->getInt64(0) == 6236,
            "subsequent SELECT in same transaction succeeds and sees all 6,236 updated BLOB rows") && ok;
        nextSt1->close();
        nextSt1.reset();

        fr::IStatementPtr nextSt2 = db->createStatement(tr);
        nextSt2->prepare("SELECT ID, NOTE FROM T779 WHERE ID <= 5 ORDER BY ID");
        nextSt2->execute();
        int checkCount = 0;
        while (nextSt2->fetch())
        {
            ++checkCount;
            fr::IBlobPtr b = nextSt2->getBlob(1);
            b->open();
            char buf[64] = {};
            b->read(buf, sizeof(buf) - 1);
            b->close();
        }
        ok = check(checkCount == 5,
            "second subsequent BLOB SELECT succeeds cleanly without fatal error") && ok;
        nextSt2->close();
        nextSt2.reset();

        tr->commit();

        // Also verify post-commit transaction & statement execution on same attachment.
        fr::ITransactionPtr tr2 = db->createTransaction();
        tr2->start();
        fr::IStatementPtr nextSt3 = db->createStatement(tr2);
        nextSt3->prepare("SELECT COUNT(*) FROM T779");
        nextSt3->execute();
        ok = check(nextSt3->fetch() && nextSt3->getInt64(0) == 6236,
            "post-commit SELECT on same attachment succeeds cleanly") && ok;
        nextSt3->close();
        nextSt3.reset();
        tr2->commit();

        // Verify out-of-order teardown: statement with open cursor outliving
        // both tr->commit() and db->disconnect() without crashing in YResultSet.
        {
            auto connA = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
            connA->setConnectionString(fullConn);
            connA->setCredentials("SYSDBA", "masterkey");
            connA->setCharset("UTF8");
            connA->connect();

            fr::ITransactionPtr trA = connA->createTransaction();
            trA->start();
            fr::IStatementPtr stA = connA->createStatement(trA);
            stA->prepare("SELECT ID, NOTE FROM T779 WHERE ID <= 3 ORDER BY ID");
            stA->execute();
            ok = check(stA->fetch(), "cursor open before commit + disconnect") && ok;
            trA->commit();
            connA->disconnect();
            // stA and trA destructors run here after disconnect!
        }

        // Verify sudden disconnect while transaction & cursor are still active.
        {
            auto connB = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
            connB->setConnectionString(fullConn);
            connB->setCredentials("SYSDBA", "masterkey");
            connB->setCharset("UTF8");
            connB->connect();

            fr::ITransactionPtr trB = connB->createTransaction();
            trB->start();
            fr::IStatementPtr stB = connB->createStatement(trB);
            stB->prepare("SELECT ID, NOTE FROM T779 WHERE ID <= 3 ORDER BY ID");
            stB->execute();
            ok = check(stB->fetch(), "cursor open before sudden disconnect") && ok;
            connB->disconnect();
            // stB and trB destructors run here after sudden disconnect!
        }
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "live issue #779 test");
        ok = false;
    }

    try
    {
        db->drop();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "drop issue_779 test database");
        ok = false;
    }

    return ok;
}

} // namespace

int main()
{
    bool ok = true;
    ok = testExecuteBlockParameterPreprocessing() && ok;
    ok = testDisconnectedBlobHandleSafety() && ok;
    ok = testCloseAndResetFbRefNoDoubleRelease() && ok;
    ok = testLiveExecuteBlockBlobsAndSubsequentStatements() && ok;

    if (ok)
        std::cout << "All FbCppExecuteBlockTest checks passed.\n";
    return ok ? 0 : 1;
}
