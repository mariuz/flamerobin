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

#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

#include "sql/SqlExecutionWorker.h"

namespace
{
bool check(bool condition, const char* testName)
{
    if (condition)
        return true;
    std::cerr << "FAIL: " << testName << "\n";
    return false;
}
} // namespace

int main()
{
    bool ok = true;
    std::cout << "Starting SqlExecutionWorker tests..." << std::endl;

    // Test 1: Successful execution maps to SqlExecutionOutcome::Ok
    {
        std::atomic<bool> cancelRequested{false};
        bool executed = false;
        SqlWorkerResult res = runSqlWorkerTask([&]() {
            executed = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }, cancelRequested);

        ok = check(executed, "Test 1: task was executed") && ok;
        ok = check(res.outcome == SqlExecutionOutcome::Ok, "Test 1: outcome is Ok") && ok;
        ok = check(res.errorMessage.empty(), "Test 1: errorMessage is empty") && ok;
        ok = check(res.elapsedMillis >= 0, "Test 1: elapsedMillis is non-negative") && ok;
    }

    // Test 2: Standard exception without cancel maps to SqlExecutionOutcome::Error
    {
        std::atomic<bool> cancelRequested{false};
        SqlWorkerResult res = runSqlWorkerTask([]() {
            throw std::runtime_error("Dynamic SQL Error: Table unknown FOO");
        }, cancelRequested);

        ok = check(res.outcome == SqlExecutionOutcome::Error, "Test 2: outcome is Error") && ok;
        ok = check(res.errorMessage == "Dynamic SQL Error: Table unknown FOO",
            "Test 2: errorMessage preserved") && ok;
    }

    // Test 3: Pre-cancelled task does not execute and maps to SqlExecutionOutcome::Cancelled
    {
        std::atomic<bool> cancelRequested{true};
        bool executed = false;
        SqlWorkerResult res = runSqlWorkerTask([&]() {
            executed = true;
        }, cancelRequested);

        ok = check(!executed, "Test 3: pre-cancelled task not executed") && ok;
        ok = check(res.outcome == SqlExecutionOutcome::Cancelled,
            "Test 3: pre-cancelled outcome is Cancelled") && ok;
    }

    // Test 4: Cooperative cancellation set during task execution (throwing server exception)
    // maps to SqlExecutionOutcome::Cancelled rather than Error
    {
        std::atomic<bool> cancelRequested{false};
        SqlWorkerResult res = runSqlWorkerTask([&]() {
            cancelRequested.store(true);
            throw std::runtime_error("aborted by cancel request");
        }, cancelRequested);

        ok = check(res.outcome == SqlExecutionOutcome::Cancelled,
            "Test 4: exception with cancelRequested=true maps to Cancelled") && ok;
    }

    // Test 5: Firebird fb_cancel_raise error message ("operation was cancelled" / "isc_cancelled")
    // maps to SqlExecutionOutcome::Cancelled even if cancelRequested was not observed first
    {
        std::atomic<bool> cancelRequested{false};
        SqlWorkerResult res1 = runSqlWorkerTask([]() {
            throw std::runtime_error("Statement failed, SQLSTATE = HY008\noperation was cancelled");
        }, cancelRequested);
        ok = check(res1.outcome == SqlExecutionOutcome::Cancelled,
            "Test 5a: 'operation was cancelled' maps to Cancelled") && ok;

        SqlWorkerResult res2 = runSqlWorkerTask([]() {
            throw std::runtime_error("Firebird error: isc_cancelled (335544794)");
        }, cancelRequested);
        ok = check(res2.outcome == SqlExecutionOutcome::Cancelled,
            "Test 5b: 'isc_cancelled' maps to Cancelled") && ok;
    }

    // Test 6: Cooperative cancellation where task finishes normally after cancelRequested=true
    {
        std::atomic<bool> cancelRequested{false};
        SqlWorkerResult res = runSqlWorkerTask([&]() {
            cancelRequested.store(true);
        }, cancelRequested);
        ok = check(res.outcome == SqlExecutionOutcome::Cancelled,
            "Test 6: normal return after cancelRequested=true maps to Cancelled") && ok;
    }

    // Test 7: Non-std::exception maps to SqlExecutionOutcome::SystemError (or Cancelled if cancelled)
    {
        std::atomic<bool> cancelRequested{false};
        SqlWorkerResult res1 = runSqlWorkerTask([]() {
            throw 42;
        }, cancelRequested);
        ok = check(res1.outcome == SqlExecutionOutcome::SystemError,
            "Test 7a: unknown exception maps to SystemError") && ok;

        cancelRequested.store(true);
        SqlWorkerResult res2 = runSqlWorkerTask([]() {
            throw 42;
        }, cancelRequested);
        ok = check(res2.outcome == SqlExecutionOutcome::Cancelled,
            "Test 7b: unknown exception when cancelled maps to Cancelled") && ok;
    }

    // Test 8: Background thread execution and cancellation integration
    {
        std::atomic<bool> cancelRequested{false};
        std::atomic<bool> workerStarted{false};
        SqlWorkerResult workerRes;

        std::thread worker([&]() {
            workerRes = runSqlWorkerTask([&]() {
                workerStarted.store(true);
                while (!cancelRequested.load())
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                throw std::runtime_error("operation was cancelled");
            }, cancelRequested);
        });

        while (!workerStarted.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        cancelRequested.store(true);
        worker.join();

        ok = check(workerRes.outcome == SqlExecutionOutcome::Cancelled,
            "Test 8: background worker thread cancellation outcome is Cancelled") && ok;
    }

    // Test 9: Status bar execution timer formatting (MM:SS)
    {
        ok = check(formatExecutionTimerText(-500) == "00:00",
            "Test 9a: negative millis clamps to 00:00") && ok;
        ok = check(formatExecutionTimerText(0) == "00:00",
            "Test 9b: 0 ms formats as 00:00") && ok;
        ok = check(formatExecutionTimerText(999) == "00:00",
            "Test 9c: 999 ms formats as 00:00") && ok;
        ok = check(formatExecutionTimerText(1000) == "00:01",
            "Test 9d: 1000 ms formats as 00:01") && ok;
        ok = check(formatExecutionTimerText(59999) == "00:59",
            "Test 9e: 59999 ms formats as 00:59") && ok;
        ok = check(formatExecutionTimerText(60000) == "01:00",
            "Test 9f: 60000 ms formats as 01:00") && ok;
        ok = check(formatExecutionTimerText(125400) == "02:05",
            "Test 9g: 125400 ms formats as 02:05") && ok;
        ok = check(formatExecutionTimerText(3661000) == "61:01",
            "Test 9h: 3661000 ms formats as 61:01") && ok;
    }

    // Test 10: PersistentSqlWorker lazy start, thread reuse across 100 tasks,
    // fast-path waitFor(), slow-path onDone callback, error/cancel handling, shutdown
    {
        PersistentSqlWorker worker;
        ok = check(!worker.isRunning() && !worker.isBusy(),
            "Test 10a: PersistentSqlWorker starts lazily (no thread before submit)") && ok;

        std::atomic<bool> cancelRequested{false};
        std::thread::id firstThreadId;
        bool sameThreadForAll = true;
        int counter = 0;

        for (int i = 0; i < 100; ++i)
        {
            worker.submit([&]() {
                std::thread::id tid = std::this_thread::get_id();
                if (firstThreadId == std::thread::id{})
                    firstThreadId = tid;
                else if (tid != firstThreadId)
                    sameThreadForAll = false;
                ++counter;
            }, cancelRequested);

            SqlWorkerResult res;
            bool fast = worker.waitFor(std::chrono::milliseconds(500), res);
            if (!fast || res.outcome != SqlExecutionOutcome::Ok)
            {
                sameThreadForAll = false;
                break;
            }
        }
        ok = check(worker.isRunning() && !worker.isBusy(),
            "Test 10b: PersistentSqlWorker thread stays alive and idle after tasks") && ok;
        ok = check(counter == 100 && sameThreadForAll,
            "Test 10c: 100 sequential tasks ran on the exact same persistent OS thread") && ok;

        // Slow task exceeds waitFor() threshold and fires onDone callback
        std::atomic<bool> onDoneFired{false};
        worker.submit([]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }, cancelRequested, [&]() {
            onDoneFired.store(true);
        });
        SqlWorkerResult dummy;
        bool finishedFast = worker.waitFor(std::chrono::milliseconds(5), dummy);
        ok = check(!finishedFast,
            "Test 10d: slow task exceeds 5ms fast waitFor threshold") && ok;
        SqlWorkerResult slowRes = worker.wait();
        ok = check(slowRes.outcome == SqlExecutionOutcome::Ok,
            "Test 10e: wait() completes slow task cleanly") && ok;
        // Brief spin for onDone callback (fires immediately after notify_all)
        for (int tries = 0; tries < 50 && !onDoneFired.load(); ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ok = check(onDoneFired.load(),
            "Test 10f: onDone callback fired on completion") && ok;

        // Error and cancellation propagation
        worker.submit([]() {
            throw std::runtime_error("syntax error");
        }, cancelRequested);
        SqlWorkerResult errRes = worker.wait();
        ok = check(errRes.outcome == SqlExecutionOutcome::Error
            && errRes.errorMessage == "syntax error",
            "Test 10g: PersistentSqlWorker propagates errors cleanly") && ok;

        cancelRequested.store(true);
        worker.submit([]() {}, cancelRequested);
        SqlWorkerResult cancelRes = worker.wait();
        ok = check(cancelRes.outcome == SqlExecutionOutcome::Cancelled,
            "Test 10h: PersistentSqlWorker honors cancelRequested") && ok;

        worker.shutdown();
        ok = check(!worker.isRunning() && !worker.isBusy(),
            "Test 10i: shutdown() joins persistent worker cleanly") && ok;
    }

    if (ok)
        std::cout << "All SqlExecutionWorker tests PASSED." << std::endl;
    return ok ? 0 : 1;
}
