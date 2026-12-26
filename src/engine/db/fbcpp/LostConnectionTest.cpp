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

// Checks that FlameRobin survives a connection that the other side has closed.
// Sending to it raises SIGPIPE, which ends the program if it isn't ignored.
//
// With IBPP_TEST_SERVER set the test connects through a small proxy and cuts
// the connection, like a server that stops or a network that fails.

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netdb.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "engine/db/DatabaseFactory.h"
#include "engine/db/IDatabase.h"
#include "engine/db/IStatement.h"
#include "engine/db/ITransaction.h"
#include "engine/db/TestUtils.h"
#include "engine/db/fbcpp/FbCppDatabase.h"

using fr_test::check;

namespace
{

// Forwards one connection to the server until cut() is called
class Proxy
{
public:
    Proxy(const std::string& host, const std::string& port)
    {
        addrinfo hints = {};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0)
            throw std::runtime_error("cannot resolve " + host);
        for (addrinfo* a = found; a && serverM < 0; a = a->ai_next)
        {
            serverM = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (serverM >= 0 && connect(serverM, a->ai_addr, a->ai_addrlen) != 0)
            {
                close(serverM);
                serverM = -1;
            }
        }
        freeaddrinfo(found);
        if (serverM < 0)
            throw std::runtime_error("cannot connect to " + host + ":" + port);

        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof(address);
        listenerM = socket(AF_INET, SOCK_STREAM, 0);
        if (listenerM < 0
            || bind(listenerM, reinterpret_cast<sockaddr*>(&address), size) != 0
            || listen(listenerM, 1) != 0
            || getsockname(listenerM, reinterpret_cast<sockaddr*>(&address), &size) != 0)
        {
            throw std::runtime_error("cannot listen on a local port");
        }
        portM = ntohs(address.sin_port);
        threadM = std::thread([this] { run(); });
    }

    ~Proxy() { cut(); }

    int port() const { return portM; }

    void cut()
    {
        stopM = true;
        if (threadM.joinable())
            threadM.join();
    }

private:
    int listenerM = -1;
    int serverM = -1;
    int portM = 0;
    std::atomic<bool> stopM{ false };
    std::thread threadM;

    static bool forward(int from, int to)
    {
        char buffer[16384];
        const ssize_t size = recv(from, buffer, sizeof(buffer), 0);
        for (ssize_t done = 0; done < size; )
        {
            const ssize_t sent = send(to, buffer + done, size - done, 0);
            if (sent <= 0)
                return false;
            done += sent;
        }
        return size > 0;
    }

    void run()
    {
        int client = -1;
        while (!stopM)
        {
            // a negative descriptor is skipped by poll()
            pollfd fds[3] = { { client < 0 ? listenerM : -1, POLLIN, 0 },
                { client, POLLIN, 0 }, { serverM, POLLIN, 0 } };
            if (poll(fds, 3, 20) <= 0)
                continue;
            if (fds[0].revents)
                client = accept(listenerM, nullptr, nullptr);
            if (fds[1].revents && !forward(client, serverM))
                break;
            if (client >= 0 && fds[2].revents && !forward(serverM, client))
                break;
        }
        if (client >= 0)
            close(client);
        close(serverM);
        close(listenerM);
    }
};

bool isSignalIgnored()
{
    struct sigaction action = {};
    return sigaction(SIGPIPE, nullptr, &action) == 0
        && action.sa_handler == SIG_IGN;
}

void otherHandler(int) {}

// no server needed
bool testSignal()
{
    signal(SIGPIPE, SIG_DFL);
    fr::FbCppDatabase::getClient();
    bool ok = check(isSignalIgnored(), "SIGPIPE is ignored when there is a client");

    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0)
    {
        close(sockets[1]);
        ok = check(send(sockets[0], "x", 1, 0) == -1 && errno == EPIPE,
            "Sending to a closed connection returns an error") && ok;
        close(sockets[0]);
    }
    return ok;
}

bool testOtherHandler()
{
    signal(SIGPIPE, otherHandler);
    fr::FbCppDatabase::getClient();
    struct sigaction action = {};
    sigaction(SIGPIPE, nullptr, &action);
    return check(action.sa_handler == otherHandler,
        "A handler installed by others is kept");
}

bool fails(const fr::IDatabasePtr& db, const fr::ITransactionPtr& tr)
{
    try
    {
        fr::IStatementPtr st = db->createStatement(tr);
        st->prepare("SELECT COUNT(*) FROM RDB$RELATIONS");
        st->execute();
        st->fetch();
        return false;
    }
    catch (const std::exception& e)
    {
        std::cout << "  error: " << e.what() << std::endl;
        return true;
    }
}

fr::IDatabasePtr makeDatabase(const std::string& connection)
{
    fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(
        fr::DatabaseBackend::FbCpp);
    db->setConnectionString(connection);
    db->setCredentials("SYSDBA", "masterkey");
    db->setCharset("UTF8");
    return db;
}

bool testLostConnection(const std::string& server, const std::string& path,
    bool ignoreSignal)
{
    const size_t slash = server.find('/');
    const std::string host = server.substr(0, slash);
    const std::string port = slash == std::string::npos ? "3050"
        : server.substr(slash + 1);

    fr::IDatabasePtr owner = makeDatabase(server + ":" + path);
    owner->create(8192, 3);

    bool ok = true;
    try
    {
        Proxy proxy(host, port);
        fr::IDatabasePtr db = makeDatabase("127.0.0.1/"
            + std::to_string(proxy.port()) + ":" + path);
        db->connect();

        fr::ITransactionPtr tr = db->createTransaction();
        tr->start();
        ok = check(!fails(db, tr), "The query works while connected") && ok;
        {
            fr::IStatementPtr open = db->createStatement(tr);
            open->prepare("SELECT RDB$RELATION_NAME FROM RDB$RELATIONS");
            open->execute();

            if (!ignoreSignal)
                signal(SIGPIPE, SIG_DFL);
            proxy.cut();

            ok = check(fails(db, tr), "The first query after the loss is an error") && ok;
            ok = check(fails(db, tr), "The second one too") && ok;
        }

        // Committing on a dead connection must fail and mark the transaction inactive (#888)
        bool commitThrew = false;
        try
        {
            tr->commit();
        }
        catch (const std::exception& e)
        {
            commitThrew = true;
            std::cout << "  commit error after cut: " << e.what() << std::endl;
        }
        ok = check(commitThrew, "Committing after connection loss throws") && ok;
        ok = check(!tr->isActive(),
            "Transaction is marked inactive after commit fails on lost connection") && ok;

        db->disconnect();
        ok = check(!db->isConnected(), "Disconnecting works") && ok;
        ok = check(!tr->isActive(),
            "Transaction from the lost attachment is no longer active") && ok;

        db->setConnectionString(server + (":" + path));
        db->connect();
        ok = check(!tr->isActive(),
            "Old transaction stays inactive after reconnecting") && ok;
        tr->start();
        ok = check(!fails(db, tr),
            "Starting a new transaction works on the reconnected database") && ok;
        tr->commit();
        db->disconnect();
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "lost connection test");
        ok = false;
    }

    signal(SIGPIPE, SIG_IGN);
    owner->drop();
    return ok;
}

// Runs this program with another argument, returns the status of waitpid()
int runSelf(const char* program, const char* argument, const char* path = nullptr)
{
    const pid_t child = fork();
    if (child == 0)
    {
        execl(program, program, argument, path, static_cast<char*>(nullptr));
        _exit(127);
    }
    int status = -1;
    if (child > 0)
        waitpid(child, &status, 0);
    return status;
}

} // namespace

int main(int argc, char** argv)
{
    const char* server = std::getenv("IBPP_TEST_SERVER");
    const bool haveServer = server && *server;
    const std::string mode = argc > 1 ? argv[1] : "";
    try
    {
        if (mode == "--other-handler")
            return testOtherHandler() ? 0 : 1;
        if (mode == "--default-signal")
            return haveServer && argc > 2 && testLostConnection(server, argv[2], false) ? 0 : 1;

        // these first, as a process with a client should not fork
        const bool handlerOk = runSelf(argv[0], "--other-handler") == 0;
        const std::string path = fr_test::getTestDbPath(
            "lost_connection_" + std::to_string(getpid()));
        bool leftDatabase = false;
        if (haveServer)
        {
            // only for information, the result depends on the client library
            std::cout << "Without ignoring SIGPIPE:" << std::endl;
            const int status = runSelf(argv[0], "--default-signal", path.c_str());
            leftDatabase = WIFSIGNALED(status);
            if (WIFSIGNALED(status) && WTERMSIG(status) == SIGPIPE)
                std::cout << "  INFO: ended by SIGPIPE" << std::endl;
            else
                std::cout << "  INFO: not ended by SIGPIPE, status "
                    << status << std::endl;
        }

        std::cout << "Lost connection tests:" << std::endl;
        bool ok = testSignal() && handlerOk;
        if (haveServer)
            ok = testLostConnection(server, path + ".2", true) && ok;
        else
            std::cout << "  SKIPPED: IBPP_TEST_SERVER is not set\n";
        if (leftDatabase)
        {
            fr::IDatabasePtr db = makeDatabase(server + (":" + path));
            db->connect();
            db->drop();
        }
        return ok ? 0 : 1;
    }
    catch (const std::exception& e)
    {
        fr_test::printException(e, "main");
        return 1;
    }
}
