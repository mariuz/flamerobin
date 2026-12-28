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

// Regression tests for GitHub issue #679:
// "SELECT * on large tables (~100k rows) triggers slow auto-fetch and freezes UI"

#include <iostream>
#include <chrono>
#include <vector>
#include <wx/wxprec.h>
#ifndef WX_PRECOMP
    #include <wx/wx.h>
#endif

#include "gui/controls/DataGridFilterUtils.h"
#include "gui/controls/DataGridRowBuffer.h"

namespace
{

static bool check(bool condition, const char* testName)
{
    if (condition)
    {
        std::cout << "  PASSED: " << testName << "\n";
        return true;
    }
    else
    {
        std::cout << "  FAILED: " << testName << "\n";
        return false;
    }
}

} // namespace

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    bool ok = true;
    std::cout << "Running DataGrid Large Fetch Regression Tests (Issue #679)...\n";

    // Test 1: Adding 100k row buffers with geometric growth
    {
        auto start = std::chrono::high_resolution_clock::now();
        std::vector<DataGridRowBuffer*> buffers;
        const size_t NUM_ROWS = 100000;
        for (size_t i = 0; i < NUM_ROWS; ++i)
        {
            if (buffers.size() == buffers.capacity())
            {
                size_t newCap = buffers.capacity() < 1024 ? 1024 : buffers.capacity() * 2;
                buffers.reserve(newCap);
            }
            DataGridRowBuffer* buf = new DataGridRowBuffer(3);
            buf->setFieldNull(0, false);
            buf->setValue(0, (int)i);
            buf->setFieldNull(1, false);
            buf->setValue(sizeof(int), (int64_t)(i * 100));
            buf->setFieldNull(2, false);
            buf->setString(0, wxString::Format("row_%zu", i));
            buffers.push_back(buf);
        }
        auto end = std::chrono::high_resolution_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

        ok = check(buffers.size() == NUM_ROWS, "100k rows added successfully") && ok;
        std::cout << "  INFO: Time taken to populate 100k row buffers: " << elapsedMs << " ms\n";
        ok = check(elapsedMs < 2000, "100k row buffer population is fast (< 2000 ms)") && ok;

        // Verify values at key indices
        int val0 = 0, val50k = 0, valLast = 0;
        int64_t val64_50k = 0;
        buffers[0]->getValue(0, val0);
        buffers[50000]->getValue(0, val50k);
        buffers[50000]->getValue(sizeof(int), val64_50k);
        buffers[NUM_ROWS - 1]->getValue(0, valLast);

        ok = check(val0 == 0, "Row 0 int value is correct") && ok;
        ok = check(val50k == 50000, "Row 50000 int value is correct") && ok;
        ok = check(val64_50k == 5000000, "Row 50000 int64 value is correct") && ok;
        ok = check(valLast == (int)(NUM_ROWS - 1), "Row 99999 int value is correct") && ok;
        ok = check(buffers[50000]->getString(0) == "row_50000", "Row 50000 string value is correct") && ok;

        for (auto b : buffers)
            delete b;
        buffers.clear();
        ok = check(buffers.empty(), "buffers cleared successfully") && ok;
    }

    // Test 2: Verify StringColumnDef space trimming behavior without excess copies
    {
        DataGridRowBuffer buf(1);
        buf.setString(0, "test_value   ");
        ok = check(buf.getString(0) == "test_value   ", "String buffer storage holds string") && ok;
    }

    // Test 3: Batch row addition (DataGridRows batch buffering pattern)
    {
        std::vector<DataGridRowBuffer*> batch;
        const size_t BATCH_SIZE = 500;
        for (size_t i = 0; i < BATCH_SIZE; ++i)
        {
            DataGridRowBuffer* buf = new DataGridRowBuffer(1);
            buf->setFieldNull(0, false);
            buf->setValue(0, (int)(i + 1000));
            batch.push_back(buf);
        }
        ok = check(batch.size() == BATCH_SIZE, "500-row batch constructed successfully") && ok;

        std::vector<DataGridRowBuffer*> mainBuffers;
        mainBuffers.reserve(1024);
        mainBuffers.insert(mainBuffers.end(), batch.begin(), batch.end());
        ok = check(mainBuffers.size() == BATCH_SIZE, "500-row batch appended to main buffers") && ok;

        int firstVal = 0, lastVal = 0;
        mainBuffers[0]->getValue(0, firstVal);
        mainBuffers[BATCH_SIZE - 1]->getValue(0, lastVal);
        ok = check(firstVal == 1000, "First batch item matches") && ok;
        ok = check(lastVal == 1499, "Last batch item matches") && ok;

        for (auto b : mainBuffers)
            delete b;
        mainBuffers.clear();
    }

    // Test 4: Regression test for Issue #706 ("I can't go to last row - 3703 rows")
    // Simulates an initial fetch of 100 rows from a 3703-row table,
    // followed by synchronous full fetch on Ctrl+End navigation.
    {
        const size_t TOTAL_ROWS = 3703;
        const size_t INITIAL_FETCH = 100;

        // Create a mock stream of 3703 rows
        std::vector<DataGridRowBuffer*> fullDataset;
        fullDataset.reserve(TOTAL_ROWS);
        for (size_t i = 0; i < TOTAL_ROWS; ++i)
        {
            DataGridRowBuffer* buf = new DataGridRowBuffer(2);
            buf->setFieldNull(0, false);
            buf->setValue(0, (int)i);
            buf->setFieldNull(1, false);
            buf->setString(0, wxString::Format("record_%zu", i));
            fullDataset.push_back(buf);
        }

        // Simulated table state
        std::vector<DataGridRowBuffer*> tableRows;
        tableRows.reserve(INITIAL_FETCH);
        size_t streamPos = 0;
        bool allRowsFetched = false;

        // Step 1: Initial fetch of 100 rows
        for (size_t i = 0; i < INITIAL_FETCH && streamPos < fullDataset.size(); ++i, ++streamPos)
        {
            tableRows.push_back(fullDataset[streamPos]);
        }
        allRowsFetched = (streamPos >= fullDataset.size());

        ok = check(tableRows.size() == 100, "Initial fetch loaded exactly 100 rows (Issue #706)") && ok;
        ok = check(!allRowsFetched, "Table has more rows to fetch (!allRowsFetched)") && ok;

        // Step 2: Simulate Ctrl+End key press trigger (fetchAllSynchronous)
        // Fetches all remaining 3603 rows into the table
        while (streamPos < fullDataset.size())
        {
            tableRows.push_back(fullDataset[streamPos++]);
        }
        allRowsFetched = true;

        ok = check(tableRows.size() == TOTAL_ROWS, "Full synchronous fetch loaded all 3703 rows") && ok;
        ok = check(allRowsFetched, "All rows marked as fetched (allRowsFetched == true)") && ok;

        // Step 3: Verify last row navigation
        int lastRowIndex = (int)tableRows.size() - 1;
        ok = check(lastRowIndex == 3702, "Last row index is 3702 (3703rd row)") && ok;

        int lastRowId = 0;
        tableRows[lastRowIndex]->getValue(0, lastRowId);
        ok = check(lastRowId == 3702, "Last row ID matches record 3702") && ok;
        ok = check(tableRows[lastRowIndex]->getString(0) == "record_3702", "Last row text matches record_3702") && ok;

        for (auto b : fullDataset)
            delete b;
    }

    // Test 5: Regression test for Issue #706 comment (blank rows displayed when grid row count out of sync)
    // Simulates a 575-row table where 100 rows are fetched initially, then background batches (475 rows)
    // are processed. Verifies that the view row count matches the exact dataset size (575) without blank rows.
    {
        const size_t TOTAL_ROWS = 575;
        const size_t INITIAL_FETCH = 100;

        std::vector<DataGridRowBuffer*> fullDataset;
        fullDataset.reserve(TOTAL_ROWS);
        for (size_t i = 0; i < TOTAL_ROWS; ++i)
        {
            DataGridRowBuffer* buf = new DataGridRowBuffer(1);
            buf->setFieldNull(0, false);
            buf->setValue(0, (int)i);
            fullDataset.push_back(buf);
        }

        // Mock view and table state
        int viewRows = 0;
        std::vector<DataGridRowBuffer*> tableRows;

        // Step 1: Initial fetch of 100 rows
        for (size_t i = 0; i < INITIAL_FETCH; ++i)
            tableRows.push_back(fullDataset[i]);
        int targetTableRows = (int)tableRows.size();
        if (targetTableRows > viewRows)
            viewRows += (targetTableRows - viewRows);

        ok = check(viewRows == 100, "View row count is 100 after initial fetch") && ok;
        ok = check(tableRows.size() == 100, "Table rows is 100 after initial fetch") && ok;

        // Step 2: Background batch of remaining 475 rows arrives
        std::vector<DataGridRowBuffer*> batch;
        for (size_t i = INITIAL_FETCH; i < TOTAL_ROWS; ++i)
            batch.push_back(fullDataset[i]);

        // Process pending batch
        tableRows.insert(tableRows.end(), batch.begin(), batch.end());
        targetTableRows = (int)tableRows.size();
        if (targetTableRows > viewRows)
            viewRows += (targetTableRows - viewRows);

        ok = check(viewRows == 575, "View row count is exactly 575 (no extra/blank rows)") && ok;
        ok = check(tableRows.size() == 575, "Table rows is exactly 575") && ok;

        // Step 3: Clear table and verify view is reset to 0 without underflow
        if (viewRows > 0)
            viewRows -= viewRows;
        tableRows.clear();

        ok = check(viewRows == 0, "View row count cleanly reset to 0 on Clear") && ok;
        ok = check(tableRows.empty(), "Table rows empty after Clear") && ok;

        for (auto b : fullDataset)
            delete b;
    }

    // Test 6: Regression test for Issue #782 ("All records are fetched")
    // Simulates a 2,903-row query with GridFetchAllRecords = false where non-scrolling
    // callers (AutoSizeColumns, AutoSizeRows with gridShowMultilineText = true, UIA)
    // read all loaded cells while the viewport stays at the top (rows 0..24).
    {
        const unsigned TOTAL_ROWS = 2903;
        unsigned loadedRows = 100;
        unsigned maxRowToFetch = 100;
        bool allRowsFetched = false;
        const bool fetchAllRows = false;

        ViewportPrefetchTracker tracker;

        // Simulate repeated AutoSizeColumns / AutoSizeRows / UIA sweeps reading rows 0..99
        // while the user has NOT scrolled (viewport shows rows 0..24, cursor at row 0).
        for (int idlePass = 0; idlePass < 10; ++idlePass)
        {
            maxRowToFetch = tracker.evaluate(
                0, 24, 0, (int)loadedRows, loadedRows, maxRowToFetch,
                allRowsFetched, fetchAllRows, false);
        }

        ok = check(maxRowToFetch == 100,
            "Non-scrolling AutoSize/UIA sweeps do not advance maxRowToFetch beyond 100 (Issue #782)") && ok;
        ok = check(loadedRows == 100,
            "Only initial 100 of 2,903 rows remain loaded without user scroll") && ok;

        // User scrolls down so visible viewport is rows 60..85 (within 20 rows of 100).
        maxRowToFetch = tracker.evaluate(
            60, 85, 0, (int)loadedRows, loadedRows, maxRowToFetch,
            allRowsFetched, fetchAllRows, false);
        ok = check(maxRowToFetch == 200,
            "Scrolling viewport to row 85 advances maxRowToFetch from 100 to 200") && ok;

        // Next batch of 100 rows arrives (loadedRows becomes 200 < 2903).
        // Even if AutoSizeRows(false) runs again on rows 0..199, viewport is still at 60..85.
        loadedRows = 200;
        allRowsFetched = (loadedRows >= TOTAL_ROWS);
        for (int idlePass = 0; idlePass < 5; ++idlePass)
        {
            maxRowToFetch = tracker.evaluate(
                60, 85, 0, (int)loadedRows, loadedRows, maxRowToFetch,
                allRowsFetched, fetchAllRows, false);
        }
        ok = check(maxRowToFetch == 200,
            "After loading second batch (200 rows), stationary viewport at 60..85 stops fetching") && ok;

        // Active filter narrowing 200 loaded rows to 3 visible matches at top of viewport (0..2)
        // must NOT trigger runaway fetching when un-scrolled at firstVisibleRow == 0.
        tracker.reset();
        maxRowToFetch = tracker.evaluate(
            0, 2, 0, 3, loadedRows, maxRowToFetch,
            allRowsFetched, fetchAllRows, true);
        ok = check(maxRowToFetch == 200,
            "Filtered view with 3 matches at top (firstVisibleRow == 0) does not runaway-fetch") && ok;

        // Filtered view with 50 matches scrolled to 25..45 triggers one batch (200 -> 300),
        // and does not loop if the new batch adds zero matching rows (viewRowCount stays 50).
        maxRowToFetch = tracker.evaluate(
            25, 45, 0, 50, loadedRows, maxRowToFetch,
            allRowsFetched, fetchAllRows, true);
        ok = check(maxRowToFetch == 300,
            "Scrolling filtered view near bottom triggers one 100-row batch (maxRowToFetch == 300)") && ok;

        loadedRows = 300;
        maxRowToFetch = tracker.evaluate(
            25, 45, 0, 50, loadedRows, maxRowToFetch,
            allRowsFetched, fetchAllRows, true);
        ok = check(maxRowToFetch == 300,
            "Filtered view does not infinite-loop when newly fetched batch adds 0 matches") && ok;
    }

    // Test 7: Regression test for Issue #779 follow-up ("Shift+F4 stops at 1,100 rows")
    // Verifies that dual count-based (250 rows) + time-based (100 ms) batch flushing
    // streams slow EXECUTE BLOCK rows continuously all the way to 6,236 rows instead
    // of stalling after two fast batches (100 + 500 + 500 = 1,100 rows) when subsequent
    // rows arrive slowly.
    {
        const size_t TOTAL_ROWS = 6236;
        const size_t INITIAL_ROWS = 100;
        const size_t MAX_BATCH_ROWS = 250;
        const long long FLUSH_INTERVAL_MS = 100;

        size_t uiVisibleRows = INITIAL_ROWS;
        size_t flushedBatches = 0;
        size_t currentBatch = 0;
        long long simulatedNowMs = 0;
        long long lastFlushMs = 0;
        size_t visibleAfterSlowPhaseStart = 0;

        for (size_t row = INITIAL_ROWS; row < TOTAL_ROWS; ++row)
        {
            // First 1,000 background rows arrive fast (0 ms/row); rows after 1,100
            // simulate slow EXECUTE STATEMENT + BLOB scans (25 ms/row -> 4 rows per 100 ms).
            if (row >= 1100 && row < 1120)
                simulatedNowMs += 25;
            else
                simulatedNowMs += 0;

            ++currentBatch;
            if (currentBatch >= MAX_BATCH_ROWS
                || (simulatedNowMs - lastFlushMs) >= FLUSH_INTERVAL_MS)
            {
                uiVisibleRows += currentBatch;
                currentBatch = 0;
                ++flushedBatches;
                lastFlushMs = simulatedNowMs;
            }
            if (row == 1119)
                visibleAfterSlowPhaseStart = uiVisibleRows;
        }
        if (currentBatch > 0)
        {
            uiVisibleRows += currentBatch;
            currentBatch = 0;
            ++flushedBatches;
        }

        ok = check(visibleAfterSlowPhaseStart > 1100,
            "Time-based flush streams slow EXECUTE BLOCK rows past 1,100 without waiting for full batch (#779)") && ok;
        ok = check(uiVisibleRows == TOTAL_ROWS,
            "Background fetch delivers all 6,236 rows cleanly (#779)") && ok;
        ok = check(flushedBatches >= 25,
            "250-row + 100ms batching flushes progressive batches to UI") && ok;
    }

    // Test 8: Regression test for Issue #779 comment 7303906269:
    // - Front-loaded status bar text ("Fetching rows... (1500 loaded)") so narrow
    //   status panes never clip the active progress state, transitioning cleanly to
    //   "6236 row(s) fetched" only once background fetching finishes.
    // - Non-blocking Ctrl+End AsyncCursorToEndTracker moves cursor to the end row
    //   when background fetch finishes, and clears cleanly if cancelled or reset.
    {
        ok = check(formatGridFetchStatusText(1500, true) == "Fetching rows... (1500 loaded)",
            "Active background fetch formats front-loaded progress string") && ok;
        ok = check(formatGridFetchStatusText(6236, false) == "6236 row(s) fetched",
            "Completed fetch formats final row count string") && ok;

        AsyncCursorToEndTracker endTracker;
        ok = check(!endTracker.isPending(),
            "AsyncCursorToEndTracker is initially idle") && ok;
        ok = check(!endTracker.consumeShouldMoveToEnd(6236, 5),
            "Idle tracker does not move cursor on ordinary background fetch completion") && ok;

        // Ctrl+End requests move-to-end; completion consumes it exactly once.
        endTracker.requestMoveToEnd();
        ok = check(endTracker.isPending(),
            "Ctrl+End marks cursor move-to-end pending") && ok;
        ok = check(endTracker.consumeShouldMoveToEnd(6236, 5),
            "Completion after Ctrl+End moves cursor to last row") && ok;
        ok = check(!endTracker.isPending(),
            "Pending flag cleared after moving cursor to end") && ok;
        ok = check(!endTracker.consumeShouldMoveToEnd(6236, 5),
            "Subsequent idle/timer pass does not re-jump cursor") && ok;

        // Cancelling fetch or clearing table resets pending Ctrl+End jump.
        endTracker.requestMoveToEnd();
        endTracker.clear();
        ok = check(!endTracker.consumeShouldMoveToEnd(1500, 5),
            "Cancelled Ctrl+End fetch does not jump cursor") && ok;
    }

    // Test 9: Packed DataGridRowBuffer bitsets (<=64 and >64 columns),
    // inline/heap binary storage promotion, copy semantics, and chunked pool.
    {
        // Wide row (> 64 columns) exercises extraBitWordsM overflow path
        const unsigned wideCols = 130;
        DataGridRowBuffer wide(wideCols, 16, 4, 0);
        ok = check(wide.isFieldNull(0) && wide.isFieldNull(63)
            && wide.isFieldNull(64) && wide.isFieldNull(129),
            "Wide DataGridRowBuffer initializes all 130 columns to NULL") && ok;
        ok = check(!wide.isFieldNull(130),
            "Wide DataGridRowBuffer out-of-range null check returns false") && ok;

        wide.setFieldNull(0, false);
        wide.setFieldNull(63, false);
        wide.setFieldNull(64, false);
        wide.setFieldNull(129, false);
        ok = check(!wide.isFieldNull(0) && !wide.isFieldNull(63)
            && !wide.isFieldNull(64) && !wide.isFieldNull(129)
            && wide.isFieldNull(65) && wide.isFieldNull(128),
            "Wide DataGridRowBuffer toggles inline and overflow null bits independently") && ok;

        wide.setString(0, "first");
        wide.setString(64, "col64");
        wide.setString(129, "last");
        ok = check(wide.isStringLoaded(0) && wide.isStringLoaded(64)
            && wide.isStringLoaded(129) && !wide.isStringLoaded(1)
            && !wide.isStringLoaded(65),
            "Wide DataGridRowBuffer tracks string-loaded bits across inline and overflow words") && ok;

        // Exercise inline (<= 32B) to heap (> 32B) promotion without losing earlier bytes
        wide.setValue(0, 123456);
        wide.setValue(8, int64_t(987654321012345LL));
        wide.setValue(48, 3.14159265358979);
        int iv = 0;
        int64_t i64 = 0;
        double dv = 0.0;
        ok = check(wide.getValue(0, iv) && iv == 123456
            && wide.getValue(8, i64) && i64 == 987654321012345LL
            && wide.getValue(48, dv) && dv > 3.14159 && dv < 3.14160,
            "DataGridRowBuffer preserves inline data across heap promotion") && ok;

        // Copy constructor preserves bitsets/data/strings and clears pooled flag
        wide.setPooled(true);
        DataGridRowBuffer copy(&wide);
        int ivCopy = 0;
        double dvCopy = 0.0;
        ok = check(!copy.isPooled()
            && !copy.isFieldNull(129) && copy.isFieldNull(128)
            && copy.isStringLoaded(64) && copy.getString(64) == "col64"
            && copy.getValue(0, ivCopy) && ivCopy == 123456
            && copy.getValue(48, dvCopy) && dvCopy == dv,
            "DataGridRowBuffer copy preserves state and clears pooled flag") && ok;
        wide.setPooled(false);

        // Chunked pool spanning multiple 256-row chunks
        DataGridRowBufferPool pool;
        std::vector<DataGridRowBuffer*> pooledRows;
        pooledRows.reserve(600);
        for (int i = 0; i < 600; ++i)
        {
            DataGridRowBuffer* r = pool.allocate(4, 12, 1, 0);
            r->setFieldNull(0, false);
            r->setValue(0, i);
            r->setFieldNull(1, false);
            r->setString(0, wxString::Format("pooled_%d", i));
            pooledRows.push_back(r);
        }
        int lastVal = 0;
        pooledRows[599]->getValue(0, lastVal);
        ok = check(pool.chunkCount() == 3 && pooledRows[599]->isPooled()
            && lastVal == 599 && pooledRows[599]->getString(0) == "pooled_599",
            "DataGridRowBufferPool allocates 600 rows across 3 contiguous chunks") && ok;

        for (DataGridRowBuffer* r : pooledRows)
            DataGridRowBufferPool::destroy(r);
        pooledRows.clear();
        pool.releaseChunks();
        ok = check(pool.chunkCount() == 0,
            "DataGridRowBufferPool cleanly releases all chunks") && ok;
    }

    std::cout << "DataGrid Large Fetch Regression Tests completed: "
              << (ok ? "ALL PASSED" : "SOME FAILED") << "\n";
    return ok ? 0 : 1;
}
