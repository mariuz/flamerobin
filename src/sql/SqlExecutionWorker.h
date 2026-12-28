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

#ifndef FR_SQLEXECUTIONWORKER_H
#define FR_SQLEXECUTIONWORKER_H

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

enum class SqlExecutionOutcome
{
    Ok,
    Cancelled,
    Error,
    SystemError
};

struct SqlWorkerResult
{
    SqlExecutionOutcome outcome = SqlExecutionOutcome::Ok;
    long elapsedMillis = 0;
    std::string errorMessage;
};

inline bool isCancelledErrorMessage(const std::string& msg)
{
    if (msg.empty())
        return false;

    std::string lower(msg);
    std::transform(lower.begin(), lower.end(), lower.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    return lower.find("operation was cancelled") != std::string::npos
        || lower.find("isc_cancelled") != std::string::npos;
}

inline std::string formatExecutionTimerText(long elapsedMillis)
{
    if (elapsedMillis < 0)
        elapsedMillis = 0;
    long totalSeconds = elapsedMillis / 1000;
    long minutes = totalSeconds / 60;
    long seconds = totalSeconds % 60;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02ld:%02ld", minutes, seconds);
    return std::string(buf);
}

inline SqlWorkerResult runSqlWorkerTask(
    const std::function<void()>& task,
    const std::atomic<bool>& cancelRequested)
{
    SqlWorkerResult result;
    const auto start = std::chrono::steady_clock::now();

    if (cancelRequested.load())
    {
        result.outcome = SqlExecutionOutcome::Cancelled;
        return result;
    }

    try
    {
        if (task)
            task();

        result.outcome = cancelRequested.load()
            ? SqlExecutionOutcome::Cancelled
            : SqlExecutionOutcome::Ok;
    }
    catch (const std::exception& e)
    {
        result.errorMessage = e.what();
        if (cancelRequested.load() || isCancelledErrorMessage(result.errorMessage))
            result.outcome = SqlExecutionOutcome::Cancelled;
        else
            result.outcome = SqlExecutionOutcome::Error;
    }
    catch (...)
    {
        if (cancelRequested.load())
            result.outcome = SqlExecutionOutcome::Cancelled;
        else
            result.outcome = SqlExecutionOutcome::SystemError;
    }

    const auto end = std::chrono::steady_clock::now();
    result.elapsedMillis = static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count());
    return result;
}

// Persistent single-thread SQL execution worker.
// Starts lazily on the first submit() and stays alive across statements so
// multi-statement scripts avoid spawning and joining 2 OS threads per
// statement. Callers can wait synchronously for a short threshold via waitFor()
// before spinning up a nested GUI event loop / cancel button.
class PersistentSqlWorker
{
private:
    mutable std::mutex mutexM;
    std::condition_variable workCvM;
    std::condition_variable doneCvM;
    std::thread threadM;

    bool stopM = false;
    bool hasPendingTaskM = false;
    bool busyM = false;
    bool taskCompletedM = true;

    std::function<void()> taskM;
    const std::atomic<bool>* cancelRequestedM = nullptr;
    std::function<void()> onDoneM;
    SqlWorkerResult resultM;

    void workerLoop()
    {
        for (;;)
        {
            std::function<void()> task;
            const std::atomic<bool>* cancelFlag = nullptr;
            std::function<void()> onDone;
            {
                std::unique_lock<std::mutex> lock(mutexM);
                workCvM.wait(lock, [this]() {
                    return stopM || hasPendingTaskM;
                });
                if (stopM && !hasPendingTaskM)
                    return;
                task = std::move(taskM);
                cancelFlag = cancelRequestedM;
                onDone = std::move(onDoneM);
                hasPendingTaskM = false;
                busyM = true;
            }

            std::atomic<bool> fallbackCancel{false};
            SqlWorkerResult res = runSqlWorkerTask(
                task, cancelFlag ? *cancelFlag : fallbackCancel);

            if (onDone)
                onDone();

            {
                std::lock_guard<std::mutex> lock(mutexM);
                resultM = std::move(res);
                busyM = false;
                taskCompletedM = true;
            }
            doneCvM.notify_all();
        }
    }

public:
    PersistentSqlWorker() = default;
    PersistentSqlWorker(const PersistentSqlWorker&) = delete;
    PersistentSqlWorker& operator=(const PersistentSqlWorker&) = delete;

    ~PersistentSqlWorker()
    {
        shutdown();
    }

    void submit(std::function<void()> task,
        const std::atomic<bool>& cancelRequested,
        std::function<void()> onDone = nullptr)
    {
        std::unique_lock<std::mutex> lock(mutexM);
        doneCvM.wait(lock, [this]() { return taskCompletedM; });
        if (!threadM.joinable())
        {
            stopM = false;
            threadM = std::thread(&PersistentSqlWorker::workerLoop, this);
        }
        taskM = std::move(task);
        cancelRequestedM = &cancelRequested;
        onDoneM = std::move(onDone);
        resultM = SqlWorkerResult{};
        taskCompletedM = false;
        hasPendingTaskM = true;
        lock.unlock();
        workCvM.notify_one();
    }

    bool waitFor(std::chrono::milliseconds timeout, SqlWorkerResult& outResult)
    {
        std::unique_lock<std::mutex> lock(mutexM);
        if (!doneCvM.wait_for(lock, timeout, [this]() { return taskCompletedM; }))
            return false;
        outResult = resultM;
        return true;
    }

    SqlWorkerResult wait()
    {
        std::unique_lock<std::mutex> lock(mutexM);
        doneCvM.wait(lock, [this]() { return taskCompletedM; });
        return resultM;
    }

    bool isBusy() const
    {
        std::lock_guard<std::mutex> lock(mutexM);
        return hasPendingTaskM || busyM || !taskCompletedM;
    }

    bool isRunning() const
    {
        std::lock_guard<std::mutex> lock(mutexM);
        return threadM.joinable();
    }

    void shutdown()
    {
        {
            std::lock_guard<std::mutex> lock(mutexM);
            if (!threadM.joinable())
                return;
            stopM = true;
        }
        workCvM.notify_one();
        if (threadM.joinable())
            threadM.join();
    }
};

#endif // FR_SQLEXECUTIONWORKER_H
