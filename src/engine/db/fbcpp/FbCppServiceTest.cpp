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

#include "engine/db/DatabaseFactory.h"
#include "engine/db/IService.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "engine/db/TestUtils.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppExtensions.h"
#include "engine/db/fbcpp/FbCppService.h"

namespace
{

void appendStrAttr(std::vector<unsigned char>& buf, unsigned char tag, const std::string& val)
{
    buf.push_back(tag);
    unsigned short len = static_cast<unsigned short>(val.size());
    buf.push_back(static_cast<unsigned char>(len & 0xFF));
    buf.push_back(static_cast<unsigned char>((len >> 8) & 0xFF));
    buf.insert(buf.end(), val.begin(), val.end());
}

void appendIntAttr(std::vector<unsigned char>& buf, unsigned char tag, uint32_t val)
{
    buf.push_back(tag);
    buf.push_back(static_cast<unsigned char>(val & 0xFF));
    buf.push_back(static_cast<unsigned char>((val >> 8) & 0xFF));
    buf.push_back(static_cast<unsigned char>((val >> 16) & 0xFF));
    buf.push_back(static_cast<unsigned char>((val >> 24) & 0xFF));
}

std::vector<unsigned char> makeUsersChunk(
    const std::vector<unsigned char>& payload,
    unsigned char trailingTag)
{
    std::vector<unsigned char> reply;
    reply.push_back(isc_info_svc_get_users);
    unsigned short len = static_cast<unsigned short>(payload.size());
    reply.push_back(static_cast<unsigned char>(len & 0xFF));
    reply.push_back(static_cast<unsigned char>((len >> 8) & 0xFF));
    reply.insert(reply.end(), payload.begin(), payload.end());
    reply.push_back(trailingTag);
    if (trailingTag != isc_info_end)
        reply.push_back(isc_info_end);
    return reply;
}

// Without auto undo, a rollback leaves its changes to garbage collection, and
// the oldest transaction can't advance past it until the database is swept.
void leaveRolledBackTransaction(const std::string& connectionString)
{
    fbcpp::Attachment attachment(fr::FbCppDatabase::getClient(""),
        connectionString, fbcpp::AttachmentOptions()
            .setUserName("SYSDBA").setPassword("masterkey"));
    fbcpp::Transaction transaction(attachment,
        fbcpp::TransactionOptions().setNoAutoUndo(true));
    // fbcpp::Statement fails to prepare on Firebird 3
    fbcpp::StatementExt statement(attachment, transaction,
        "INSERT INTO SWEEP_TEST (ID) VALUES (1)");
    statement.execute(transaction);
    transaction.rollback();
}

bool testParseUsersQueryReply()
{
    bool ok = true;
    std::cout << "Running parseUsersQueryReply unit tests (#758, #815)...\n";

    const auto emptyEofReply = makeUsersChunk({}, isc_info_end);

    // Test 1: Single data chunk followed by 0-length EOF chunk
    // (Firebird's Service::query2 sends isc_info_end after every non-empty
    // isc_info_svc_get_users cluster, then a 0-length cluster when finished)
    {
        std::vector<unsigned char> payload;
        appendStrAttr(payload, isc_spb_sec_username, "SYSDBA");
        appendStrAttr(payload, isc_spb_sec_firstname, "Sql");
        appendStrAttr(payload, isc_spb_sec_middlename, "Server");
        appendStrAttr(payload, isc_spb_sec_lastname, "Administrator");
        appendIntAttr(payload, isc_spb_sec_userid, 0);
        appendIntAttr(payload, isc_spb_sec_groupid, 0);
        appendIntAttr(payload, isc_spb_sec_admin, 1);

        appendStrAttr(payload, isc_spb_sec_username, "ALICE");
        appendStrAttr(payload, isc_spb_sec_groupname, "STAFF");
        appendStrAttr(payload, isc_spb_sec_firstname, "Alice");
        appendStrAttr(payload, isc_spb_sec_lastname, "Smith");
        appendIntAttr(payload, isc_spb_sec_userid, 101);
        appendIntAttr(payload, isc_spb_sec_groupid, 200);

        auto reply = makeUsersChunk(payload, isc_info_end);
        fr::UserData currentUser;
        std::vector<fr::UserData> users;
        std::vector<unsigned char> carryOver;

        bool needMore1 = fr::parseUsersQueryReply(
            reply.data(), reply.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore1, "single data chunk: needMore is true until 0-length EOF chunk") && ok;
        ok = fr_test::check(carryOver.empty(), "single data chunk: carryOver is empty") && ok;

        bool needMore2 = fr::parseUsersQueryReply(
            emptyEofReply.data(), emptyEofReply.size(), currentUser, users, carryOver);
        if (!currentUser.username.empty())
            users.push_back(currentUser);

        ok = fr_test::check(!needMore2, "0-length EOF chunk: needMore is false") && ok;
        ok = fr_test::check(carryOver.empty(), "0-length EOF chunk: carryOver is empty") && ok;
        ok = fr_test::check(users.size() == 2, "single chunk + EOF: parsed 2 users") && ok;
        if (users.size() == 2)
        {
            ok = fr_test::check(users[0].username == "SYSDBA", "user 0 username") && ok;
            ok = fr_test::check(users[0].firstName == "Sql", "user 0 firstName") && ok;
            ok = fr_test::check(users[0].middleName == "Server", "user 0 middleName") && ok;
            ok = fr_test::check(users[0].lastName == "Administrator", "user 0 lastName") && ok;
            ok = fr_test::check(users[1].username == "ALICE", "user 1 username") && ok;
            ok = fr_test::check(users[1].firstName == "Alice", "user 1 firstName") && ok;
            ok = fr_test::check(users[1].lastName == "Smith", "user 1 lastName") && ok;
            ok = fr_test::check(users[1].userId == 101, "user 1 userId") && ok;
            ok = fr_test::check(users[1].groupId == 200, "user 1 groupId") && ok;
        }
    }

    // Test 2 (#815 regression): Multi-chunk reply WITHOUT isc_info_truncated
    // where chunk 1 ends cleanly on an exact attribute boundary (both mid-user
    // and between users), so carryOver is empty at the end of chunk 1.
    {
        std::vector<unsigned char> chunk1Payload;
        appendStrAttr(chunk1Payload, isc_spb_sec_username, "USER_ONE");
        appendStrAttr(chunk1Payload, isc_spb_sec_firstname, "First1");
        appendStrAttr(chunk1Payload, isc_spb_sec_lastname, "Last1");
        appendIntAttr(chunk1Payload, isc_spb_sec_userid, 1);
        appendIntAttr(chunk1Payload, isc_spb_sec_groupid, 1);

        // USER_TWO starts in chunk 1 and ends right on an attribute boundary
        // (NO isc_info_truncated in reply1 — Firebird never emits it here!)
        appendStrAttr(chunk1Payload, isc_spb_sec_username, "USER_TWO");
        appendStrAttr(chunk1Payload, isc_spb_sec_firstname, "First2");

        // Chunk 2 finishes USER_TWO on a user boundary; Chunk 3 delivers USER_THREE
        std::vector<unsigned char> chunk2Payload;
        appendStrAttr(chunk2Payload, isc_spb_sec_middlename, "Middle2");
        appendStrAttr(chunk2Payload, isc_spb_sec_lastname, "Last2");
        appendIntAttr(chunk2Payload, isc_spb_sec_userid, 2);
        appendIntAttr(chunk2Payload, isc_spb_sec_groupid, 20);
        appendIntAttr(chunk2Payload, isc_spb_sec_admin, 0);

        std::vector<unsigned char> chunk3Payload;
        appendStrAttr(chunk3Payload, isc_spb_sec_username, "USER_THREE");
        appendStrAttr(chunk3Payload, isc_spb_sec_firstname, "First3");
        appendStrAttr(chunk3Payload, isc_spb_sec_lastname, "Last3");
        appendIntAttr(chunk3Payload, isc_spb_sec_userid, 3);
        appendIntAttr(chunk3Payload, isc_spb_sec_groupid, 30);

        auto reply1 = makeUsersChunk(chunk1Payload, isc_info_end);
        auto reply2 = makeUsersChunk(chunk2Payload, isc_info_end);
        auto reply3 = makeUsersChunk(chunk3Payload, isc_info_end);

        fr::UserData currentUser;
        std::vector<fr::UserData> users;
        std::vector<unsigned char> carryOver;

        bool needMore1 = fr::parseUsersQueryReply(
            reply1.data(), reply1.size(), currentUser, users, carryOver);
        ok = fr_test::check(carryOver.empty(), "boundary chunk 1: carryOver is empty") && ok;
        ok = fr_test::check(needMore1, "boundary chunk 1 (#815): needMore is true without isc_info_truncated") && ok;
        ok = fr_test::check(users.size() == 1, "boundary chunk 1: USER_ONE committed") && ok;
        ok = fr_test::check(currentUser.username == "USER_TWO", "boundary chunk 1: USER_TWO in progress") && ok;

        bool needMore2 = fr::parseUsersQueryReply(
            reply2.data(), reply2.size(), currentUser, users, carryOver);
        ok = fr_test::check(carryOver.empty(), "boundary chunk 2: carryOver is empty at user boundary") && ok;
        ok = fr_test::check(needMore2, "boundary chunk 2 (#815): needMore is true at exact user boundary") && ok;

        bool needMore3 = fr::parseUsersQueryReply(
            reply3.data(), reply3.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore3, "boundary chunk 3: needMore is true before 0-length EOF") && ok;

        bool needMore4 = fr::parseUsersQueryReply(
            emptyEofReply.data(), emptyEofReply.size(), currentUser, users, carryOver);
        if (!currentUser.username.empty())
            users.push_back(currentUser);

        ok = fr_test::check(!needMore4, "boundary EOF chunk: needMore is false") && ok;
        ok = fr_test::check(users.size() == 3, "boundary chunks: all 3 users present") && ok;
        if (users.size() == 3)
        {
            ok = fr_test::check(users[1].username == "USER_TWO", "USER_TWO username") && ok;
            ok = fr_test::check(users[1].firstName == "First2", "USER_TWO firstName from chunk 1") && ok;
            ok = fr_test::check(users[1].middleName == "Middle2", "USER_TWO middleName from chunk 2") && ok;
            ok = fr_test::check(users[1].lastName == "Last2", "USER_TWO lastName from chunk 2") && ok;
            ok = fr_test::check(users[1].userId == 2, "USER_TWO userId from chunk 2") && ok;
            ok = fr_test::check(users[1].groupId == 20, "USER_TWO groupId from chunk 2") && ok;
            ok = fr_test::check(users[2].username == "USER_THREE", "USER_THREE username") && ok;
            ok = fr_test::check(users[2].lastName == "Last3", "USER_THREE lastName") && ok;
        }
    }

    // Test 3: Mid-attribute split across chunks combined with intermediate
    // 0-length isc_info_data_not_ready and isc_info_svc_timeout replies
    {
        std::vector<unsigned char> fullPayload;
        appendStrAttr(fullPayload, isc_spb_sec_username, "SPLIT_USER");
        appendStrAttr(fullPayload, isc_spb_sec_lastname, "LongLastNameSplitMidString");
        appendIntAttr(fullPayload, isc_spb_sec_userid, 42);
        appendIntAttr(fullPayload, isc_spb_sec_groupid, 7);

        // Split right in the middle of the lastname string attribute
        const size_t splitPos = 22;
        std::vector<unsigned char> part1(fullPayload.begin(), fullPayload.begin() + splitPos);
        std::vector<unsigned char> part2(fullPayload.begin() + splitPos, fullPayload.end());

        auto reply1 = makeUsersChunk(part1, isc_info_end);
        auto notReadyReply = makeUsersChunk({}, isc_info_data_not_ready);
        auto timeoutReply = makeUsersChunk({}, isc_info_svc_timeout);
        auto reply2 = makeUsersChunk(part2, isc_info_end);

        fr::UserData currentUser;
        std::vector<fr::UserData> users;
        std::vector<unsigned char> carryOver;

        bool needMore = fr::parseUsersQueryReply(
            reply1.data(), reply1.size(), currentUser, users, carryOver);
        const size_t savedCarrySize = carryOver.size();
        ok = fr_test::check(needMore, "mid-attr split part 1: needMore is true") && ok;
        ok = fr_test::check(savedCarrySize > 0, "mid-attr split part 1: carryOver populated") && ok;

        needMore = fr::parseUsersQueryReply(
            notReadyReply.data(), notReadyReply.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore, "0-length data_not_ready: needMore is true") && ok;
        ok = fr_test::check(carryOver.size() == savedCarrySize, "0-length data_not_ready: carryOver preserved") && ok;

        needMore = fr::parseUsersQueryReply(
            timeoutReply.data(), timeoutReply.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore, "0-length svc_timeout: needMore is true") && ok;
        ok = fr_test::check(carryOver.size() == savedCarrySize, "0-length svc_timeout: carryOver preserved") && ok;

        needMore = fr::parseUsersQueryReply(
            reply2.data(), reply2.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore, "mid-attr split part 2: needMore is true before EOF") && ok;
        ok = fr_test::check(carryOver.empty(), "mid-attr split part 2: carryOver consumed") && ok;

        needMore = fr::parseUsersQueryReply(
            emptyEofReply.data(), emptyEofReply.size(), currentUser, users, carryOver);
        if (!currentUser.username.empty())
            users.push_back(currentUser);

        ok = fr_test::check(!needMore, "mid-attr split EOF: needMore is false") && ok;
        ok = fr_test::check(users.size() == 1 && users[0].lastName == "LongLastNameSplitMidString" && users[0].userId == 42,
            "mid-attr split: reassembled SPLIT_USER fields intact") && ok;
    }

    // Test 4: Large user list (> 64 KB, 2,000 users) using real Firebird framing:
    // NO isc_info_truncated on data chunks, tested both with Firebird's 65,530-byte
    // payload limit (mid-attribute split) AND with chunk 1 landing on an exact
    // user/attribute boundary <= 65,530 bytes (#815 scenario).
    {
        const size_t totalUsers = 2000;
        std::vector<unsigned char> fullStream;
        size_t exactBoundaryUnder64K = 0;
        size_t boundaryUserIdx = 0;
        for (size_t i = 0; i < totalUsers; ++i)
        {
            if (fullStream.size() <= 65530)
            {
                exactBoundaryUnder64K = fullStream.size();
                boundaryUserIdx = i;
            }
            std::string idx = std::to_string(i);
            appendStrAttr(fullStream, isc_spb_sec_username, "USER_" + idx);
            appendStrAttr(fullStream, isc_spb_sec_firstname, "FirstName_" + idx);
            appendStrAttr(fullStream, isc_spb_sec_middlename, "Middle_" + idx);
            appendStrAttr(fullStream, isc_spb_sec_lastname, "LastName_" + idx);
            appendIntAttr(fullStream, isc_spb_sec_userid, static_cast<uint32_t>(1000 + i));
            appendIntAttr(fullStream, isc_spb_sec_groupid, static_cast<uint32_t>(i % 10));
            appendIntAttr(fullStream, isc_spb_sec_admin, 0);
        }
        ok = fr_test::check(fullStream.size() > 65535, "2000-user stream exceeds 64 KB") && ok;
        ok = fr_test::check(exactBoundaryUnder64K > 0 && exactBoundaryUnder64K <= 65530,
            "exact user boundary chunk size fits in 16-bit SPB length") && ok;

        for (size_t chunkCap : { static_cast<size_t>(65530), exactBoundaryUnder64K })
        {
            fr::UserData currentUser;
            std::vector<fr::UserData> users;
            std::vector<unsigned char> carryOver;

            size_t offset = 0;
            size_t chunks = 0;
            while (offset < fullStream.size())
            {
                size_t count = std::min(chunkCap, fullStream.size() - offset);
                std::vector<unsigned char> slice(
                    fullStream.begin() + offset, fullStream.begin() + offset + count);
                // Real Firebird framing: always isc_info_end on non-empty chunks
                auto reply = makeUsersChunk(slice, isc_info_end);

                bool needMore = fr::parseUsersQueryReply(
                    reply.data(), reply.size(), currentUser, users, carryOver);
                ok = fr_test::check(needMore, "non-empty data chunk always sets needMore") && ok;
                offset += count;
                ++chunks;
            }

            bool eofNeedMore = fr::parseUsersQueryReply(
                emptyEofReply.data(), emptyEofReply.size(), currentUser, users, carryOver);
            ok = fr_test::check(!eofNeedMore, "final 0-length EOF chunk clears needMore") && ok;

            if (!currentUser.username.empty())
                users.push_back(currentUser);

            ok = fr_test::check(chunks >= 2, "stream required multiple chunks") && ok;
            ok = fr_test::check(carryOver.empty(), "no leftover carryOver after final chunk") && ok;
            ok = fr_test::check(users.size() == totalUsers, "all 2000 users parsed without omission") && ok;
            if (users.size() == totalUsers)
            {
                ok = fr_test::check(users.front().username == "USER_0", "first user is USER_0") && ok;
                ok = fr_test::check(users[boundaryUserIdx].username == "USER_" + std::to_string(boundaryUserIdx),
                    "boundary user right after chunk 1 split is present") && ok;
                ok = fr_test::check(users.back().username == "USER_1999", "last user is USER_1999") && ok;
                ok = fr_test::check(users.back().firstName == "FirstName_1999", "last user firstName") && ok;
                ok = fr_test::check(users.back().lastName == "LastName_1999", "last user lastName") && ok;
                ok = fr_test::check(users.back().userId == 2999, "last user userId") && ok;
            }
        }
    }

    // Test 5: Premature 0-length EOF after an incomplete attribute must terminate
    // (needMore == false) rather than infinite-looping, leaving carryOver non-empty
    // so FbCppService::getUsers() throws an incomplete-record error.
    {
        // Truncated 4-byte integer attribute (only tag + 2 bytes instead of 5)
        std::vector<unsigned char> truncatedAttr = { isc_spb_sec_userid, 0x01, 0x00 };
        auto reply1 = makeUsersChunk(truncatedAttr, isc_info_end);

        fr::UserData currentUser;
        std::vector<fr::UserData> users;
        std::vector<unsigned char> carryOver;

        bool needMore1 = fr::parseUsersQueryReply(
            reply1.data(), reply1.size(), currentUser, users, carryOver);
        ok = fr_test::check(needMore1, "premature EOF test chunk 1: needMore is true") && ok;
        ok = fr_test::check(carryOver.size() == 3, "premature EOF test chunk 1: 3 bytes in carryOver") && ok;

        bool needMore2 = fr::parseUsersQueryReply(
            emptyEofReply.data(), emptyEofReply.size(), currentUser, users, carryOver);
        ok = fr_test::check(!needMore2, "premature EOF test chunk 2: 0-length EOF stops loop") && ok;
        ok = fr_test::check(carryOver.size() == 3, "premature EOF test chunk 2: leftover carryOver retained for error check") && ok;
    }

    return ok;
}

} // namespace

int main()
{
    if (!testParseUsersQueryReply())
    {
        std::cout << "SOME FbCppService TESTS FAILED\n";
        return 1;
    }

    const char* envServer = std::getenv("IBPP_TEST_SERVER");
    const std::string serverName = envServer ? envServer : "";
    if (serverName.empty())
    {
        std::cout << "IBPP_TEST_SERVER is not set, skipping FbCppServiceTest.\n";
        return 0;
    }

    const std::string dbName = fr_test::getTestDbPath("fbcpp_svc_test");

    // Create DB using FbCpp
    try 
    {
        fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
        db->setConnectionString(serverName + ":" + dbName);
        db->setCredentials("SYSDBA", "masterkey");
        db->create(8192, 3);
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "create test database");
        return 1;
    }

    bool ok = true;
    std::cout << "Starting FbCppService tests...\n";

    try 
    {
        fr::IServicePtr svc = fr::DatabaseFactory::createService(fr::DatabaseBackend::FbCpp);
        std::cout << "  Setting connection string: " << serverName << "\n";
        svc->setConnectionString(serverName);
        svc->setCredentials("SYSDBA", "masterkey");
        
        std::cout << "  Testing getVersion...\n";
        std::string version = svc->getVersion();
        std::cout << "    Debug: Raw version string length: " << version.length() << "\n";
        std::cout << "    Version: " << version << "\n";
        ok = fr_test::check(!version.empty(), "getVersion result is not empty") && ok;

        std::cout << "  Testing getUsers...\n";
        std::vector<fr::UserData> serverUsers;
        svc->getUsers(serverUsers);
        std::cout << "    Fetched " << serverUsers.size() << " service user(s).\n";
        bool foundSysdbaServiceUser = false;
        for (const auto& u : serverUsers)
        {
            if (u.username == "SYSDBA")
                foundSysdbaServiceUser = true;
        }
        ok = fr_test::check(foundSysdbaServiceUser, "getUsers returned SYSDBA") && ok;

        std::cout << "  Testing getConnectedUsers (via IDatabase)...\n";
        fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
        std::string fullConnStr = serverName + ":" + dbName;
        std::cout << "  Connecting to database: " << fullConnStr << "\n";
        db->setConnectionString(fullConnStr);
        db->setCredentials("SYSDBA", "masterkey");
        try {
            db->connect();
            std::cout << "    Connected successfully.\n";
        } catch (const std::exception& e) {
            std::cerr << "    FAILED to connect to " << fullConnStr << "\n";
            std::cerr << "    Exception: " << e.what() << "\n";
            throw;
        }

        std::cout << "    Engine Version: " << db->getEngineVersion() << "\n";
        fr::DatabaseInfoData info;
        std::cout << "    Fetching database info...\n";
        db->getInfo(&info);
        std::cout << "    ODS Version: " << info.ods << "." << info.odsMinor << "\n";
        std::cout << "    Page Size: " << info.pageSize << ", Pages: " << info.pages << "\n";
        std::cout << "    Forced Writes: " << (info.forcedWrites ? "ON" : "OFF") << "\n";
        std::cout << "    Reserve Space: " << (info.reserve ? "ON" : "OFF") << "\n";
        std::cout << "    Sweep Interval: " << info.sweep << "\n";
        std::cout << "    Page Buffers: " << info.buffers << "\n";
        std::cout << "    Next Transaction: " << info.nextTransaction << "\n";

        ok = fr_test::check(info.pageSize > 0, "pageSize > 0") && ok;
        ok = fr_test::check(info.sweep >= 0, "sweep >= 0") && ok;
        
        std::cout << "    Fetching connected users...\n";
        std::vector<std::string> users;
        db->getConnectedUsers(users);
        std::cout << "    Debug: Found " << users.size() << " connected users.\n";
        ok = fr_test::check(!users.empty(), "getConnectedUsers list is not empty") && ok;
        bool foundSysdba = false;
        for (const auto& u : users)
        {
            std::cout << "    Connected user: [" << u << "]\n";
            if (u == "SYSDBA") foundSysdba = true;
        }
        ok = fr_test::check(foundSysdba, "found SYSDBA in connected users list") && ok;

        std::cout << "  Testing getDialect...\n";
        int dialect = db->getDialect();
        std::cout << "    Dialect: " << dialect << "\n";
        ok = fr_test::check(dialect == 3, "getDialect returns 3") && ok;

        // #876: the sweep has to run while the database is in use
        std::cout << "  Testing sweep...\n";
        {
            // leave a rolled back transaction that the oldest transaction
            // is stuck at until the database is swept
            auto tr = db->createTransaction();
            tr->start();
            auto st = db->createStatement(tr);
            st->prepare("CREATE TABLE SWEEP_TEST (ID INTEGER)");
            st->execute();
            tr->commit();
            leaveRolledBackTransaction(serverName + ":" + dbName);

            fr::DatabaseInfoData before, after;
            db->getInfo(&before);
            svc->sweep(dbName);
            db->getInfo(&after);
            std::cout << "    Oldest transaction: " << before.oldestTransaction
                << " -> " << after.oldestTransaction << "\n";
            ok = fr_test::check(after.oldestTransaction > before.oldestTransaction,
                "sweep advances the oldest transaction") && ok;
        }
        bool sweepThrew = false;
        try
        {
            svc->sweep(dbName + ".missing");
        }
        catch (const std::exception&)
        {
            sweepThrew = true;
        }
        ok = fr_test::check(sweepThrew, "sweep of a missing database throws") && ok;

        std::cout << "  Testing database property modifications via Service...\n";
        svc->setSweepInterval(dbName, 20000);
        std::vector<std::string> logLines;
        std::string logLine;
        while (!(logLine = svc->getNextLine()).empty())
        {
            logLines.push_back(logLine);
        }
        std::cout << "    Fetched " << logLines.size() << " log lines for sweep interval.\n";
        ok = fr_test::check(!logLines.empty(), "getNextLine streamed log lines successfully") && ok;

        svc->setPageBuffers(dbName, 2500);
        svc->setSyncWrite(dbName, true);
        svc->setReserveSpace(dbName, true);

        // Setting database to READ ONLY requires exclusive access (no active attachments)
        std::cout << "  Disconnecting db to test setReadOnly(true)...\n";
        db->disconnect();
        std::cout << "  Testing setReadOnly(true)...\n";
        svc->setReadOnly(dbName, true);

        // Reconnect and check updated properties
        db->connect();
        fr::DatabaseInfoData updatedInfo;
        db->getInfo(&updatedInfo);
        std::cout << "    Updated Sweep: " << updatedInfo.sweep << ", ForcedWrites: " << (updatedInfo.forcedWrites ? "ON" : "OFF") << ", ReadOnly: " << (updatedInfo.readOnly ? "ON" : "OFF") << "\n";
        ok = fr_test::check(updatedInfo.sweep == 20000, "updated sweep interval is 20000") && ok;
        ok = fr_test::check(updatedInfo.forcedWrites == true, "updated forced writes is true") && ok;
        ok = fr_test::check(updatedInfo.reserve == true, "updated reserve space is true") && ok;
        ok = fr_test::check(updatedInfo.readOnly == true, "updated read-only is true") && ok;

        // Disconnect to restore READ WRITE mode
        std::cout << "  Disconnecting db to test setReadOnly(false)...\n";
        db->disconnect();
        std::cout << "  Testing setReadOnly(false)...\n";
        svc->setReadOnly(dbName, false);
        db->connect();
        db->getInfo(&updatedInfo);
        std::cout << "    Restored ReadOnly: " << (updatedInfo.readOnly ? "ON" : "OFF") << "\n";
        ok = fr_test::check(updatedInfo.readOnly == false, "restored read-only is false") && ok;

        std::cout << "  Disconnecting...\n";
        db->disconnect();
        std::cout << "    Disconnected successfully.\n";
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "FbCppServiceTest");
        ok = false;
    }

    // Cleanup
    try 
    {
        fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(fr::DatabaseBackend::FbCpp);
        db->setConnectionString(serverName + ":" + dbName);
        db->setCredentials("SYSDBA", "masterkey");
        db->connect();
        db->drop();
    }
    catch (...) {}

    if (ok)
    {
        std::cout << "ALL FbCppService TESTS PASSED\n";
        return 0;
    }
    else
    {
        std::cout << "SOME FbCppService TESTS FAILED\n";
        return 1;
    }
}

