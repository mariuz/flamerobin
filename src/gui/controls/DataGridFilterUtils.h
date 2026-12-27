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

#ifndef FR_DATAGRIDFILTERUTILS_H
#define FR_DATAGRIDFILTERUTILS_H

#include <wx/intl.h>
#include <wx/string.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// Pre-lowered search needle that performs case-insensitive substring matching
// without allocating a lowered wxString copy for every scanned cell (#773).
class CaseInsensitiveNeedle
{
private:
    bool emptyM = true;
    bool asciiOnlyM = true;
    std::string asciiLowerM;
    std::vector<wxUniChar::value_type> unicodeLowerM;

public:
    explicit CaseInsensitiveNeedle(const wxString& filterText);

    bool empty() const { return emptyM; }
    bool isAsciiOnly() const { return asciiOnlyM; }
    bool matches(const wxString& haystack) const;
};

// Monotonic generation + cancellation token helper shared by DataGridTable
// and unit tests to guarantee superseded background filter runs abort promptly
// and never overwrite newer results (#773).
class FilterGenerationTracker
{
private:
    std::atomic<uint64_t> generationM{0};
    std::atomic<bool> cancelM{false};

public:
    uint64_t startNewJob()
    {
        uint64_t next = generationM.fetch_add(1, std::memory_order_relaxed) + 1;
        cancelM.store(false, std::memory_order_relaxed);
        return next;
    }

    void cancelCurrent()
    {
        generationM.fetch_add(1, std::memory_order_relaxed);
        cancelM.store(true, std::memory_order_relaxed);
    }

    bool isCancelled(uint64_t jobGeneration) const
    {
        return cancelM.load(std::memory_order_relaxed)
            || generationM.load(std::memory_order_relaxed) != jobGeneration;
    }

    uint64_t currentGeneration() const
    {
        return generationM.load(std::memory_order_relaxed);
    }
};

// Scans [startRow, endRow) using rowPred, periodically polling shouldCancel.
// Returns false and clears outMatches if cancelled mid-scan.
bool filterRowRangeCancellable(
    size_t startRow,
    size_t endRow,
    const std::function<bool(size_t)>& rowPred,
    const std::function<bool()>& shouldCancel,
    std::vector<size_t>& outMatches,
    size_t cancelCheckInterval = 256);

// Tracks visible-viewport-driven on-demand row prefetching (#782).
// Decoupling this from DataGridTable::GetValue() prevents non-scrolling callers
// (AutoSizeColumns, AutoSizeRows, Windows UI Automation / IAccessible, copy,
// sum timer) from triggering runaway fetch loops when GridFetchAllRecords is off.
class ViewportPrefetchTracker
{
private:
    int lastFilterTriggerBottomRowM = -1;
    int lastFilterTriggerViewRowsM = -1;

public:
    static constexpr int kLookaheadRows = 20;
    static constexpr unsigned kBatchSize = 100;

    void reset()
    {
        lastFilterTriggerBottomRowM = -1;
        lastFilterTriggerViewRowsM = -1;
    }

    unsigned evaluate(
        int firstVisibleRow,
        int lastVisibleRow,
        int cursorRow,
        int viewRowCount,
        unsigned loadedRowCount,
        unsigned currentMaxRowToFetch,
        bool allRowsFetched,
        bool fetchAllRows,
        bool hasActiveFilter)
    {
        if (allRowsFetched || fetchAllRows || viewRowCount <= 0 || lastVisibleRow < 0)
            return currentMaxRowToFetch;

        if (currentMaxRowToFetch > loadedRowCount)
            return currentMaxRowToFetch;

        int bottomRow = lastVisibleRow;
        if (cursorRow > bottomRow && cursorRow < viewRowCount)
            bottomRow = cursorRow;

        if (bottomRow + kLookaheadRows < viewRowCount)
            return currentMaxRowToFetch;

        if (hasActiveFilter)
        {
            if (firstVisibleRow <= 0)
                return currentMaxRowToFetch;
            if (bottomRow == lastFilterTriggerBottomRowM
                && viewRowCount == lastFilterTriggerViewRowsM)
            {
                return currentMaxRowToFetch;
            }
            lastFilterTriggerBottomRowM = bottomRow;
            lastFilterTriggerViewRowsM = viewRowCount;
        }
        else
        {
            lastFilterTriggerBottomRowM = -1;
            lastFilterTriggerViewRowsM = -1;
        }

        return loadedRowCount + kBatchSize;
    }
};

// Formats live row-fetch progress vs completed fetch status for status bar (#779).
// Keeps "Fetching rows..." at the front so narrow status panes never clip the
// active progress indicator.
inline wxString formatGridFetchStatusText(long rowsFetched, bool isBackgroundFetching)
{
    if (isBackgroundFetching)
        return wxString::Format(_("Fetching rows... (%ld loaded)"), rowsFetched);
    return wxString::Format(_("%ld row(s) fetched"), rowsFetched);
}

// Tracks whether an asynchronous Ctrl+End fetch-all request should jump the grid
// cursor to the final row upon completion, while clearing cleanly on cancel or
// table reset (#779).
class AsyncCursorToEndTracker
{
private:
    bool pendingM = false;

public:
    void requestMoveToEnd() noexcept { pendingM = true; }
    void clear() noexcept { pendingM = false; }
    bool isPending() const noexcept { return pendingM; }

    bool consumeShouldMoveToEnd(int numRows, int numCols) noexcept
    {
        if (!pendingM)
            return false;
        pendingM = false;
        return numRows > 0 && numCols > 0;
    }
};

struct GridCellBlock
{
    int topRow = 0;
    int leftCol = 0;
    int bottomRow = 0;
    int rightCol = 0;
};

// Normalizes wxGrid selection primitives (selected rows, selected columns,
// rectangular blocks, and individual cells) so callers iterate only the
// actually selected cells in ascending (row, col) order without duplicates
// or O(numRows * numCols) full-grid scans.
class GridSelectionHelper
{
private:
    int numRowsM = 0;
    int numColsM = 0;
    std::vector<int> selectedRowsM;
    std::vector<int> selectedColsM;
    std::vector<GridCellBlock> blocksM;
    std::vector<std::pair<int, int>> cellsM;
    std::vector<std::pair<int, int>> rowIntervalsM;

    static void mergeIntervals(std::vector<std::pair<int, int>>& intervals)
    {
        if (intervals.size() <= 1)
            return;
        std::sort(intervals.begin(), intervals.end());
        size_t out = 0;
        for (size_t i = 1; i < intervals.size(); ++i)
        {
            if (intervals[i].first <= intervals[out].second + 1)
            {
                if (intervals[i].second > intervals[out].second)
                    intervals[out].second = intervals[i].second;
            }
            else
            {
                ++out;
                intervals[out] = intervals[i];
            }
        }
        intervals.resize(out + 1);
    }

public:
    GridSelectionHelper(
        int numRows,
        int numCols,
        const std::vector<int>& selectedRows,
        const std::vector<int>& selectedCols,
        const std::vector<GridCellBlock>& blocks,
        const std::vector<std::pair<int, int>>& cells)
        : numRowsM(numRows), numColsM(numCols)
    {
        if (numRowsM <= 0 || numColsM <= 0)
            return;

        selectedRowsM.reserve(selectedRows.size());
        for (int r : selectedRows)
        {
            if (r >= 0 && r < numRowsM)
                selectedRowsM.push_back(r);
        }
        std::sort(selectedRowsM.begin(), selectedRowsM.end());
        selectedRowsM.erase(
            std::unique(selectedRowsM.begin(), selectedRowsM.end()),
            selectedRowsM.end());

        selectedColsM.reserve(selectedCols.size());
        for (int c : selectedCols)
        {
            if (c >= 0 && c < numColsM)
                selectedColsM.push_back(c);
        }
        std::sort(selectedColsM.begin(), selectedColsM.end());
        selectedColsM.erase(
            std::unique(selectedColsM.begin(), selectedColsM.end()),
            selectedColsM.end());

        blocksM.reserve(blocks.size());
        for (GridCellBlock b : blocks)
        {
            if (b.topRow > b.bottomRow)
                std::swap(b.topRow, b.bottomRow);
            if (b.leftCol > b.rightCol)
                std::swap(b.leftCol, b.rightCol);
            if (b.bottomRow < 0 || b.topRow >= numRowsM
                || b.rightCol < 0 || b.leftCol >= numColsM)
                continue;
            b.topRow = std::max(0, b.topRow);
            b.bottomRow = std::min(numRowsM - 1, b.bottomRow);
            b.leftCol = std::max(0, b.leftCol);
            b.rightCol = std::min(numColsM - 1, b.rightCol);
            blocksM.push_back(b);
        }

        cellsM.reserve(cells.size());
        for (const auto& cell : cells)
        {
            if (cell.first >= 0 && cell.first < numRowsM
                && cell.second >= 0 && cell.second < numColsM)
            {
                cellsM.push_back(cell);
            }
        }
        std::sort(cellsM.begin(), cellsM.end());
        cellsM.erase(std::unique(cellsM.begin(), cellsM.end()), cellsM.end());

        if (!selectedColsM.empty())
        {
            rowIntervalsM.emplace_back(0, numRowsM - 1);
            return;
        }

        rowIntervalsM.reserve(
            selectedRowsM.size() + blocksM.size() + cellsM.size());
        for (int r : selectedRowsM)
            rowIntervalsM.emplace_back(r, r);
        for (const auto& b : blocksM)
            rowIntervalsM.emplace_back(b.topRow, b.bottomRow);
        for (const auto& c : cellsM)
            rowIntervalsM.emplace_back(c.first, c.first);
        mergeIntervals(rowIntervalsM);
    }

    bool empty() const noexcept { return rowIntervalsM.empty(); }

    int64_t totalGridCells() const noexcept
    {
        return static_cast<int64_t>(numRowsM) * static_cast<int64_t>(numColsM);
    }

    // Invokes fn(row, colIntervals) for each row that contains at least one
    // selected cell, in ascending row order. colIntervals contains sorted,
    // non-overlapping inclusive [leftCol, rightCol] column intervals.
    // Return false from fn to stop iteration early.
    template<typename Fn>
    void forEachSelectedRow(Fn&& fn) const
    {
        if (rowIntervalsM.empty())
            return;

        size_t rowCursor = 0;
        size_t cellCursor = 0;
        std::vector<std::pair<int, int>> colIntervals;
        colIntervals.reserve(selectedColsM.size() + blocksM.size() + 4);

        for (const auto& rInterval : rowIntervalsM)
        {
            for (int row = rInterval.first; row <= rInterval.second; ++row)
            {
                while (rowCursor < selectedRowsM.size()
                    && selectedRowsM[rowCursor] < row)
                {
                    ++rowCursor;
                }
                while (cellCursor < cellsM.size()
                    && cellsM[cellCursor].first < row)
                {
                    ++cellCursor;
                }

                colIntervals.clear();
                if (rowCursor < selectedRowsM.size()
                    && selectedRowsM[rowCursor] == row)
                {
                    colIntervals.emplace_back(0, numColsM - 1);
                }
                else
                {
                    for (int c : selectedColsM)
                        colIntervals.emplace_back(c, c);
                    for (const auto& b : blocksM)
                    {
                        if (b.topRow <= row && row <= b.bottomRow)
                            colIntervals.emplace_back(b.leftCol, b.rightCol);
                    }
                    size_t k = cellCursor;
                    while (k < cellsM.size() && cellsM[k].first == row)
                    {
                        colIntervals.emplace_back(cellsM[k].second, cellsM[k].second);
                        ++k;
                    }
                    mergeIntervals(colIntervals);
                }

                if (!colIntervals.empty())
                {
                    if (!fn(row, colIntervals))
                        return;
                }
            }
        }
    }
};

#endif // FR_DATAGRIDFILTERUTILS_H
