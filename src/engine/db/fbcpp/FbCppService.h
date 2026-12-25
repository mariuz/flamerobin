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

#ifndef FR_FBCPP_SERVICE_H
#define FR_FBCPP_SERVICE_H

#include "engine/db/IService.h"
#include <fb-cpp/fb-cpp.h>
#include <optional>
#include <queue>
#include <mutex>
#include <thread>
#include <functional>

#include <condition_variable>

namespace fr
{

bool parseUsersQueryReply(
    const unsigned char* buffer,
    size_t bufferSize,
    UserData& currentUser,
    std::vector<UserData>& users,
    std::vector<unsigned char>& carryOver);

class FbCppService : public IService
{
public:
    FbCppService();
    virtual ~FbCppService();

    virtual void connect() override;
    virtual void disconnect() override;

    virtual void setConnectionString(const std::string& connStr) override;
    virtual void setCredentials(const std::string& user, const std::string& password) override;
    virtual void setRole(const std::string& role) override;
    virtual void setCharset(const std::string& charset) override;
    virtual void setClientLibrary(const std::string& libraryPath) override;

    virtual void backup(const BackupConfig& config) override;
    virtual void restore(const RestoreConfig& config) override;
    virtual void maintain(const MaintenanceConfig& config) override;
    virtual void sweep(const std::string& dbPath) override;
    virtual void setReplicaMode(const std::string& dbPath, int mode) override;
    virtual void setSweepInterval(const std::string& dbPath, int sweep) override;
    virtual void setPageBuffers(const std::string& dbPath, int buffers) override;
    virtual void setSyncWrite(const std::string& dbPath, bool sync) override;
    virtual void setReserveSpace(const std::string& dbPath, bool reserve) override;
    virtual void setReadOnly(const std::string& dbPath, bool readonly) override;

    virtual void shutdown(const ShutdownConfig& config) override;
    virtual void startup(const std::string& dbPath) override;

    virtual std::string getNextLine() override;

    virtual void getUsers(std::vector<UserData>& users) override;
    virtual void addUser(const UserData& user) override;
    virtual void modifyUser(const UserData& user) override;
    virtual void removeUser(const std::string& username) override;

    virtual bool versionIsHigherOrEqualTo(int major, int minor) override;
    virtual std::string getVersion() override;

private:
    fbcpp::Client& getOwnClient();
    fbcpp::ServiceManagerOptions buildServiceOptions() const;
    void pushLine(std::string_view line);
    void runService(std::function<void()> func);

    std::optional<fbcpp::ServiceManager> serviceM;
    std::string connStrM;
    std::string userM;
    std::string passwordM;
    std::string roleM;
    std::string charsetM;
    std::string libraryPathM;

    std::queue<std::string> outputQueueM;
    std::mutex queueMutexM;
    std::condition_variable queueCvM;
    std::thread serviceThreadM;
};

} // namespace fr

#endif // FR_FBCPP_SERVICE_H
