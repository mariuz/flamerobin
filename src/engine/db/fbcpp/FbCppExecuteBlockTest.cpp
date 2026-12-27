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

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/db/DatabaseFactory.h"
#include "engine/db/TestUtils.h"
#include "engine/db/fbcpp/FbCppBlob.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppExtensions.h"
#include "engine/db/fbcpp/FbCppInfoBuffer.h"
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

bool testInfoBufferTruncationAndDynamicGrowth()
{
    bool ok = true;

    // Build a realistic 250-relation Firebird attachment getInfo() payload across
    // all 5 relation count items (250 * 6 = 1,500 bytes per item -> 7,516 bytes total,
    // exceeding the legacy 1,024-byte and 2,048-byte stack buffers in getCounts() /
    // getDetailedCounts() (#779 comment 7303906269)).
    constexpr int kNumRelations = 250;
    const unsigned char countItems[] = {
        isc_info_insert_count,
        isc_info_update_count,
        isc_info_delete_count,
        isc_info_read_idx_count,
        isc_info_read_seq_count
    };

    struct ItemBlock
    {
        unsigned char item;
        std::vector<unsigned char> encoded; // [item][len_lo][len_hi][payload...]
    };
    std::vector<ItemBlock> blocks;

    for (unsigned char item : countItems)
    {
        ItemBlock blk;
        blk.item = item;
        const uint16_t payloadLen = static_cast<uint16_t>(kNumRelations * 6);
        blk.encoded.push_back(item);
        blk.encoded.push_back(static_cast<unsigned char>(payloadLen & 0xFF));
        blk.encoded.push_back(static_cast<unsigned char>((payloadLen >> 8) & 0xFF));
        for (int r = 1; r <= kNumRelations; ++r)
        {
            const uint16_t relId = static_cast<uint16_t>(128 + r);
            int32_t countVal = 0;
            if (item == isc_info_insert_count) countVal = 1;
            else if (item == isc_info_update_count) countVal = 2;
            else if (item == isc_info_delete_count) countVal = 3;
            else if (item == isc_info_read_idx_count) countVal = 4;
            else if (item == isc_info_read_seq_count) countVal = 5;

            blk.encoded.push_back(static_cast<unsigned char>(relId & 0xFF));
            blk.encoded.push_back(static_cast<unsigned char>((relId >> 8) & 0xFF));
            blk.encoded.push_back(static_cast<unsigned char>(countVal & 0xFF));
            blk.encoded.push_back(static_cast<unsigned char>((countVal >> 8) & 0xFF));
            blk.encoded.push_back(static_cast<unsigned char>((countVal >> 16) & 0xFF));
            blk.encoded.push_back(static_cast<unsigned char>((countVal >> 24) & 0xFF));
        }
        blocks.push_back(std::move(blk));
    }

    // Simulate Firebird's INF_put_item behavior: write complete items that fit,
    // and write a single isc_info_truncated byte (with NO length field and leaving
    // remaining bytes untouched!) as soon as the next item does not fit.
    auto simulateFirebirdGetInfo = [&](unsigned char* dst, unsigned dstLen) -> bool {
        size_t pos = 0;
        for (const auto& blk : blocks)
        {
            if (pos + blk.encoded.size() + 1 > dstLen)
            {
                if (pos < dstLen)
                    dst[pos] = isc_info_truncated;
                return true;
            }
            std::memcpy(dst + pos, blk.encoded.data(), blk.encoded.size());
            pos += blk.encoded.size();
        }
        dst[pos] = isc_info_end;
        return true;
    };

    // 1. Direct truncated buffer filled with 0xFF garbage bytes after isc_info_truncated
    //    (including isc_info_truncated at the very last byte [2047]!) must NEVER read
    //    past the end of the buffer.
    {
        std::vector<unsigned char> dirty2048(2048, 0xFF);
        simulateFirebirdGetInfo(dirty2048.data(), static_cast<unsigned>(dirty2048.size()));
        ok = check(fr::fbcpp_info::isInfoBufferTruncated(dirty2048),
            "isInfoBufferTruncated detects truncation in 2048-byte buffer") && ok;

        // Also place isc_info_truncated at the exact final byte (offset 2047)
        // which previously triggered ASan stack-buffer-overflow at FbCppDatabase.cpp:692.
        std::vector<unsigned char> edgeBuf(2048, 0xFF);
        std::memcpy(edgeBuf.data(), blocks[0].encoded.data(), blocks[0].encoded.size());
        const size_t remPayload = 2048 - blocks[0].encoded.size() - 4;
        edgeBuf[blocks[0].encoded.size()] = isc_info_update_count;
        edgeBuf[blocks[0].encoded.size() + 1] = static_cast<unsigned char>(remPayload & 0xFF);
        edgeBuf[blocks[0].encoded.size() + 2] = static_cast<unsigned char>((remPayload >> 8) & 0xFF);
        std::memset(edgeBuf.data() + blocks[0].encoded.size() + 3, 0, remPayload);
        for (size_t off = 0; off + 6 <= remPayload; off += 6)
        {
            const uint16_t relId = 129;
            edgeBuf[blocks[0].encoded.size() + 3 + off] = static_cast<unsigned char>(relId & 0xFF);
            edgeBuf[blocks[0].encoded.size() + 3 + off + 1] = static_cast<unsigned char>((relId >> 8) & 0xFF);
        }
        edgeBuf[2047] = isc_info_truncated;

        ok = check(fr::fbcpp_info::isInfoBufferTruncated(edgeBuf),
            "isInfoBufferTruncated safely handles isc_info_truncated at final buffer byte") && ok;

        int ins = 0, upd = 0, del = 0, ridx = 0, rseq = 0;
        fr::fbcpp_info::parseRelationCounts(edgeBuf, &ins, &upd, &del, &ridx, &rseq);
        ok = check(ins == kNumRelations * 1,
            "parseRelationCounts parses complete item and stops safely at trailing isc_info_truncated") && ok;

        std::map<int, fr::CountInfo> partialDetailed;
        fr::fbcpp_info::parseDetailedRelationCounts(edgeBuf, partialDetailed);
        ok = check(partialDetailed.size() == static_cast<size_t>(kNumRelations),
            "parseDetailedRelationCounts stops safely at trailing isc_info_truncated without stack garbage") && ok;
    }

    // 2. Dynamic retry from 1,024 bytes automatically grows to 8,192 bytes and
    //    recovers all 250 relations across all 5 counter categories.
    {
        size_t calls = 0;
        std::vector<unsigned char> fullBuf = fr::fbcpp_info::queryInfoBuffer(
            [&](unsigned char* ptr, unsigned len) {
                ++calls;
                return simulateFirebirdGetInfo(ptr, len);
            },
            1024, 64 * 1024);

        ok = check(calls == 4,
            "queryInfoBuffer doubles 1024 -> 2048 -> 4096 -> 8192 until untruncated") && ok;
        ok = check(!fr::fbcpp_info::isInfoBufferTruncated(fullBuf),
            "grown buffer is complete and not truncated") && ok;

        int ins = 0, upd = 0, del = 0, ridx = 0, rseq = 0;
        fr::fbcpp_info::parseRelationCounts(fullBuf, &ins, &upd, &del, &ridx, &rseq);
        ok = check(ins == 250 && upd == 500 && del == 750 && ridx == 1000 && rseq == 1250,
            "parseRelationCounts returns exact totals across all 250 relations") && ok;

        std::map<int, fr::CountInfo> detailed;
        fr::fbcpp_info::parseDetailedRelationCounts(fullBuf, detailed);
        ok = check(detailed.size() == 250,
            "parseDetailedRelationCounts populates all 250 relation entries") && ok;
        ok = check(detailed[129].inserts == 1 && detailed[129].updates == 2
            && detailed[129].deletes == 3 && detailed[129].readIndex == 4
            && detailed[129].readSequence == 5,
            "parseDetailedRelationCounts decodes per-relation counts accurately") && ok;
    }

    return ok;
}

bool testLiveManyTablesExecuteBlockRollbackAndCounts()
{
    const char* envServer = std::getenv("IBPP_TEST_SERVER");
    const std::string serverName = envServer ? envServer : "";
    if (serverName.empty())
        return true;

    bool ok = true;
    const std::string dbPath = fr_test::getTestDbPath("issue_779_many_tables_counts");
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
        fr_test::printException(e, "create issue_779_many_tables_counts test database");
        return false;
    }

    try
    {
        // Create 200 user tables so scanning + updating all user tables in an
        // EXECUTE BLOCK pushes Firebird's attachment-level relation count info
        // well past 2,048 bytes (#779 comment 7303906269).
        constexpr int kTableCount = 200;
        for (int t = 1; t <= kTableCount; ++t)
        {
            fr::ITransactionPtr ddlTr = db->createTransaction();
            ddlTr->start();
            fr::IStatementPtr ddlSt = db->createStatement(ddlTr);
            ddlSt->prepare("CREATE TABLE UT779_" + std::to_string(t)
                + " (ID INTEGER, TXT BLOB SUB_TYPE TEXT CHARACTER SET UTF8)");
            ddlSt->execute();
            ddlSt.reset();
            ddlTr->commit();

            fr::ITransactionPtr insTr = db->createTransaction();
            insTr->start();
            fr::IStatementPtr insSt = db->createStatement(insTr);
            insSt->prepare("INSERT INTO UT779_" + std::to_string(t)
                + " (ID, TXT) VALUES (1, 'Test value in table " + std::to_string(t) + "')");
            insSt->execute();
            insSt.reset();
            insTr->commit();
        }

        // Fresh connection, matching opening an SQL editor against an existing database.
        db->disconnect();
        db->connect();

        fr::ITransactionPtr tr = db->createTransaction();
        tr->start();
        {
            fr::IStatementPtr st = db->createStatement(tr);
            st->prepare(R"SQL(
                EXECUTE BLOCK RETURNS (
                    TABLE_NAME VARCHAR(63),
                    OLD_VAL BLOB SUB_TYPE TEXT,
                    NEW_VAL BLOB SUB_TYPE TEXT
                ) AS
                    DECLARE VARIABLE DBK CHAR(8) CHARACTER SET OCTETS;
                BEGIN
                    FOR SELECT TRIM(RDB$RELATION_NAME)
                        FROM RDB$RELATIONS
                        WHERE COALESCE(RDB$SYSTEM_FLAG, 0) = 0
                          AND COALESCE(RDB$RELATION_TYPE, 0) = 0
                        ORDER BY RDB$RELATION_NAME
                        INTO :TABLE_NAME
                    DO BEGIN
                        FOR EXECUTE STATEMENT (
                            'SELECT RDB$DB_KEY, TXT FROM "' || TABLE_NAME || '" WHERE TXT CONTAINING ''Test'''
                        ) INTO :DBK, :OLD_VAL
                        DO BEGIN
                            NEW_VAL = REPLACE(OLD_VAL, 'Test', 'Peter');
                            EXECUTE STATEMENT (
                                'UPDATE "' || TABLE_NAME || '" SET TXT = ? WHERE RDB$DB_KEY = ?'
                            )(NEW_VAL, DBK);
                            SUSPEND;
                        END
                    END
                END
            )SQL");
            st->execute();

            int rows = 0;
            while (st->fetch())
            {
                ++rows;
                for (int col : {1, 2})
                {
                    fr::IBlobPtr b = st->getBlob(col);
                    b->open();
                    char buf[64] = {};
                    b->read(buf, sizeof(buf) - 1);
                    b->close();
                }
            }
            ok = check(rows == kTableCount,
                "many-table EXECUTE BLOCK fetched all 200 rows across 200 user tables") && ok;
            st->close();
        }

        // Explicitly roll back the transaction after fetching all rows, exactly as
        // reported in #779 comment 7303906269, then run pre-statement statistics
        // queries (getStatistics / getCounts / getDetailedCounts) and a new statement.
        tr->rollback();

        int fetch1 = 0, mark1 = 0, read1 = 0, write1 = 0, mem1 = 0;
        int ins1 = 0, upd1 = 0, del1 = 0, ridx1 = 0, rseq1 = 0;
        std::map<int, fr::CountInfo> counts1;
        db->getStatistics(&fetch1, &mark1, &read1, &write1, &mem1);
        db->getCounts(&ins1, &upd1, &del1, &ridx1, &rseq1);
        db->getDetailedCounts(counts1);

        ok = check(upd1 >= kTableCount && rseq1 >= kTableCount,
            "post-rollback getCounts succeeds without truncation across 200+ relations") && ok;
        ok = check(counts1.size() >= static_cast<size_t>(kTableCount),
            "post-rollback getDetailedCounts returns all 200+ relations without stack overflow") && ok;

        tr->start();
        fr::IStatementPtr nextSt = db->createStatement(tr);
        nextSt->prepare("SELECT COUNT(*) FROM UT779_1 WHERE TXT CONTAINING 'Test'");
        nextSt->execute();
        ok = check(nextSt->fetch() && nextSt->getInt64(0) == 1,
            "subsequent statement after rollback executes cleanly and sees rolled-back data") && ok;
        nextSt->close();
        nextSt.reset();

        std::map<int, fr::CountInfo> counts2;
        db->getDetailedCounts(counts2);
        ok = check(counts2.size() >= counts1.size(),
            "post-next-statement getDetailedCounts succeeds cleanly") && ok;
        tr->commit();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "live many-tables issue #779 test");
        ok = false;
    }

    try
    {
        db->drop();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "drop issue_779_many_tables_counts database");
        ok = false;
    }

    return ok;
}

bool testLiveStatementRebindAcrossTransactions()
{
    const char* envServer = std::getenv("IBPP_TEST_SERVER");
    const std::string serverName = envServer ? envServer : "";
    if (serverName.empty())
        return true;

    std::cout << "Running live Firebird FbCppStatement::rebindTransaction test...\n";
    bool ok = true;
    const std::string dbPath = fr_test::getTestDbPath("tier2_rebind_stmt");
    const std::string fullConn = serverName + ":" + dbPath;

    auto db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
    db->setConnectionString(fullConn);
    db->setCredentials("SYSDBA", "masterkey");
    db->setCharset("UTF8");
    try
    {
        db->create(8192, 3);
        // create() already attaches the database; test directly on this attachment.

        // Prepare in tx1, execute, fetch, commit tx1
        auto tr1 = db->createTransaction();
        tr1->setAccessMode(fr::TransactionAccessMode::Read);
        tr1->setIsolationLevel(fr::TransactionIsolationLevel::ReadCommitted);
        tr1->start();

        auto st = db->createStatement(tr1);
        st->prepare("SELECT CAST(? AS INTEGER) + 10 FROM RDB$DATABASE");
        st->setInt32(0, 5);
        st->execute();
        ok = check(st->fetch() && st->getInt32(0) == 15,
            "live rebind: initial execution in tx1 returns 15") && ok;
        st->close();
        tr1->commit();

        // Rebind to tx2 on the same attachment without re-preparing
        auto tr2 = db->createTransaction();
        tr2->setAccessMode(fr::TransactionAccessMode::Read);
        tr2->setIsolationLevel(fr::TransactionIsolationLevel::ReadCommitted);
        tr2->start();

        ok = check(st->rebindTransaction(tr2),
            "live rebind: rebindTransaction succeeds on same attachment") && ok;
        st->setInt32(0, 32);
        st->execute();
        ok = check(st->fetch() && st->getInt32(0) == 42,
            "live rebind: re-execution in tx2 returns 42 without re-prepare") && ok;
        st->close();
        tr2->commit();

        // Disconnect and reconnect -> new attachment; rebind must return false
        db->disconnect();
        db->connect();
        auto tr3 = db->createTransaction();
        tr3->start();
        ok = check(!st->rebindTransaction(tr3),
            "live rebind: rebindTransaction rejects stale statement after reconnect") && ok;
        tr3->commit();
        st.reset();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "live statement rebind test");
        ok = false;
    }

    try
    {
        db->drop();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "drop tier2_rebind_stmt database");
        ok = false;
    }
    return ok;
}

bool testAttachmentInfoBufferParsing()
{
    std::cout << "Testing batched attachment info buffer parsing...\n";
    bool ok = true;

    const std::string verStr = "\x01LI-V5.0.4.1812 Firebird 5.0";
    std::vector<unsigned char> buf;
    // isc_info_db_sql_dialect = 3 (4-byte LE)
    buf.push_back(isc_info_db_sql_dialect);
    buf.push_back(4); buf.push_back(0);
    buf.push_back(3); buf.push_back(0); buf.push_back(0); buf.push_back(0);
    // isc_info_ods_version = 13 (4-byte LE)
    buf.push_back(isc_info_ods_version);
    buf.push_back(4); buf.push_back(0);
    buf.push_back(13); buf.push_back(0); buf.push_back(0); buf.push_back(0);
    // isc_info_version
    buf.push_back(isc_info_version);
    buf.push_back(static_cast<unsigned char>(verStr.size() & 0xFF));
    buf.push_back(static_cast<unsigned char>((verStr.size() >> 8) & 0xFF));
    buf.insert(buf.end(), verStr.begin(), verStr.end());
    buf.push_back(isc_info_end);

    int dialect = 0;
    int ods = 0;
    std::string engineVer;
    bool parsed = fr::fbcpp_info::parseAttachmentInfoBuffer(buf, dialect, ods, engineVer);
    ok = check(parsed, "parseAttachmentInfoBuffer parses multi-item buffer") && ok;
    ok = check(dialect == 3, "parseAttachmentInfoBuffer extracts dialect 3") && ok;
    ok = check(ods == 13, "parseAttachmentInfoBuffer extracts ODS 13") && ok;
    ok = check(engineVer == verStr, "parseAttachmentInfoBuffer extracts engine version") && ok;

    // 1-byte dialect & 2-byte ODS + unknown item skipped safely
    std::vector<unsigned char> buf2 = {
        isc_info_db_sql_dialect, 1, 0, 1,
        isc_info_ods_version, 2, 0, 11, 0,
        isc_info_end
    };
    dialect = 0;
    ods = 0;
    engineVer.clear();
    parsed = fr::fbcpp_info::parseAttachmentInfoBuffer(buf2, dialect, ods, engineVer);
    ok = check(parsed && dialect == 1 && ods == 11,
        "parseAttachmentInfoBuffer handles 1-byte dialect and 2-byte ODS") && ok;

    // Plain SQL fast-path without ':' or '?'
    std::vector<std::string> params;
    std::string plain = fr::FbCppStatement::preprocessSqlForParameters(
        "SELECT RDB$RELATION_NAME FROM RDB$RELATIONS ;  ", params);
    ok = check(plain == "SELECT RDB$RELATION_NAME FROM RDB$RELATIONS" && params.empty(),
        "preprocessSqlForParameters fast-path strips trailing semicolon cleanly") && ok;

    return ok;
}

} // namespace

int main()
{
    bool ok = true;
    ok = testExecuteBlockParameterPreprocessing() && ok;
    ok = testDisconnectedBlobHandleSafety() && ok;
    ok = testCloseAndResetFbRefNoDoubleRelease() && ok;
    ok = testInfoBufferTruncationAndDynamicGrowth() && ok;
    ok = testAttachmentInfoBufferParsing() && ok;
    ok = testLiveExecuteBlockBlobsAndSubsequentStatements() && ok;
    ok = testLiveManyTablesExecuteBlockRollbackAndCounts() && ok;
    ok = testLiveStatementRebindAcrossTransactions() && ok;

    if (ok)
        std::cout << "All FbCppExecuteBlockTest checks passed.\n";
    return ok ? 0 : 1;
}
