/*
  Copyright (c) 2004-2022 The FlameRobin Development Team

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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
  #include "wx/wx.h"
#endif

#include <wx/grid.h>
#if wxUSE_ACCESSIBILITY
#include <wx/access.h>
#endif

#include <algorithm>
#include <chrono>
#include <set>

#include "config/Config.h"
#include "core/FRError.h"
#include "core/StringUtils.h"
#include "gui/controls/DataGrid.h"
#include "gui/controls/DataGridRowBuffer.h"
#include "gui/controls/DataGridRows.h"
#include "gui/controls/DataGridTable.h"
#include "engine/db/IDatabase.h"
#include "engine/db/ITransaction.h"
#include "engine/db/IStatement.h"
#include "engine/db/IBlob.h"
#include "gui/AdvancedMessageDialog.h"
#include "gui/FRLayoutConfig.h"
#include "metadata/column.h"
#include "metadata/database.h"
#include "metadata/table.h"

DataGridTable::DataGridTable(fr::IStatementPtr s, Database* db)
    : wxGridTableBase(), statementDALM(s), databaseM(db),
        nullFlagM(false), rowsM(db)
{
    allRowsFetchedM = false;
    fetchAllRowsM = false;
    readOnlyM = false;
    canInsertRowsIsSetM = false;
    canInsertRowsM = false;
    config().getValue("GridFetchAllRecords", fetchAllRowsM);
    maxRowToFetchM = 100;
    cellAttriM = new wxGridCellAttr();
}

DataGridTable::~DataGridTable()
{
    stopBackgroundFilter();
    stopBackgroundFetch();
    Clear();
    cellAttriM->DecRef();
}

void DataGridTable::setStatement(fr::IStatementPtr s)
{
    stopBackgroundFilter();
    stopBackgroundFetch();
    statementDALM = s;
}

void DataGridTable::setNullFlag(bool isNull)
{
    nullFlagM = isNull;
}

void DataGridTable::refreshStyleCache()
{
    if (FRStyle* defStyle = stylerManager().getDefaultStyle())
    {
        defaultFgColorM = defStyle->getfgColor();
        defaultBgColorM = defStyle->getbgColor();
        styleCacheValidM = true;
    }
    else
    {
        defaultFgColorM = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
        defaultBgColorM = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
        styleCacheValidM = false;
    }
    readonlyBgColorM = frlayoutconfig().getReadonlyColour();
}

// implementation methods
bool DataGridTable::canFetchMoreRows()
{
    // this will also handle a closed result set
    return !allRowsFetchedM && getStatementColCount() > 0;
}

void DataGridTable::SetView(wxGrid* grid)
{
    if (GetView() != grid)
    {
        stopBackgroundFilter();
        stopBackgroundFetch();
    }
    wxGridTableBase::SetView(grid);
}

void DataGridTable::Clear()
{
    stopBackgroundFilter();
    stopBackgroundFetch();
    nullFlagM = false;

    allRowsFetchedM = true;
    fetchAllRowsM = false;
    canInsertRowsIsSetM = false;
    config().getValue("GridFetchAllRecords", fetchAllRowsM);

    sortedColM = -1;
    sortAscendingM = true;
    filterOrSortActiveM = false;
    currentFilterTextM.Clear();
    prefetchTrackerM.reset();
    originalColLabelsM.clear();

    wxGrid* view = GetView();
    if (view)
    {
        if (view->IsCellEditControlEnabled())
        {
            view->HideCellEditControl();
            view->DisableCellEditControl();
        }
        view->ClearSelection();
        if (view->GetNumberRows() > 0 && view->GetNumberCols() > 0
            && (view->GetGridCursorRow() > 0 || view->GetGridCursorCol() > 0))
        {
            view->SetGridCursor(0, 0);
        }
        if (DataGrid* dg = dynamic_cast<DataGrid*>(view))
            dg->onTableCleared();
    }

    int currentGridRows = view ? view->GetNumberRows() : 0;
    unsigned oldCols = view ? static_cast<unsigned>(std::max(0, view->GetNumberCols()))
                            : rowsM.getRowFieldCount();
    rowMappingM.clear();
    rowsM.clear();

    if (view)
    {
        if (currentGridRows > 0)
        {
            wxGridTableMessage rowMsg(this, wxGRIDTABLE_NOTIFY_ROWS_DELETED,
                0, currentGridRows);
            view->ProcessTableMessage(rowMsg);
        }
        if (oldCols > 0)
        {
            wxGridTableMessage colMsg(this, wxGRIDTABLE_NOTIFY_COLS_DELETED,
                0, oldCols);
            view->ProcessTableMessage(colMsg);
        }
#if wxUSE_ACCESSIBILITY
        wxAccessible::NotifyEvent(wxACC_EVENT_OBJECT_FOCUS, view,
            wxOBJID_CLIENT, wxACC_SELF);
#endif
    }
}

void DataGridTable::startBackgroundFetch()
{
    stopBackgroundFetch();
    if (!canFetchMoreRows() || !statementDALM)
        return;

    GridCellFormats::get().warmCache();

    wxGrid* view = GetView();
    const int viewId = view ? view->GetId() : wxID_ANY;
    const uint64_t generation = fetchGenerationM.fetch_add(1, std::memory_order_acq_rel) + 1;
    const size_t initialRowCount = rowsM.getRowCount();
    fr::IStatementPtr stmt = statementDALM;

    cancelFetchM = false;
    fetchThreadRunningM = true;
    backgroundFetchThreadM = std::thread(
        &DataGridTable::backgroundFetchWorker, this,
        generation, static_cast<wxEvtHandler*>(view), viewId, std::move(stmt),
        initialRowCount);
}

void DataGridTable::stopBackgroundFetch(bool interruptServer)
{
    cancelFetchM = true;
    fetchGenerationM.fetch_add(1, std::memory_order_acq_rel);
    if (backgroundFetchThreadM.joinable())
    {
        if (interruptServer && fetchThreadRunningM.load(std::memory_order_acquire))
        {
            // Give a fast in-flight row/BLOB read up to 100 ms to exit naturally
            // before issuing fb_cancel_raise on a genuinely blocked server fetch.
            for (int i = 0; i < 10 && fetchThreadRunningM.load(std::memory_order_acquire); ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (fetchThreadRunningM.load(std::memory_order_acquire)
                && databaseM && databaseM->getDALDatabase())
            {
                try
                {
                    databaseM->getDALDatabase()->cancelOperation(false);
                }
                catch (...)
                {
                }
            }
        }
        backgroundFetchThreadM.join();
    }
    fetchThreadRunningM = false;
    processPendingBatches();
}

bool DataGridTable::hasPendingBatches()
{
    std::lock_guard<std::mutex> lock(pendingBatchesMutexM);
    return !pendingBatchesM.empty();
}

unsigned DataGridTable::processPendingBatches()
{
    std::vector<std::vector<DataGridRowBuffer*>> batches;
    {
        std::lock_guard<std::mutex> lock(pendingBatchesMutexM);
        batches.swap(pendingBatchesM);
    }

    const size_t oldRows = rowsM.getRowCount();
    unsigned totalNew = 0;
    for (auto& b : batches)
    {
        if (!b.empty())
        {
            totalNew += b.size();
            rowsM.addRows(b);
        }
    }

    if (totalNew > 0)
    {
        if (!filterInProgressM.load(std::memory_order_relaxed))
        {
            if (filterOrSortActiveM)
                appendRowsToMapping(oldRows, rowsM.getRowCount());
            notifyViewRowsChanged();
        }

        if (GetView())
        {
            wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
            evt.SetExtraLong(rowsM.getRowCount());
            wxPostEvent(GetView(), evt);
        }
    }

    return totalNew;
}

void DataGridTable::backgroundFetchWorker(uint64_t generation,
    wxEvtHandler* view, int viewId, fr::IStatementPtr statement,
    size_t initialRowCount)
{
    constexpr size_t kMaxBatchRows = 250;
    constexpr size_t kEagerBlobPreloadRows = 250;
    constexpr auto kFlushInterval = std::chrono::milliseconds(100);

    std::vector<DataGridRowBuffer*> batch;
    batch.reserve(kMaxBatchRows);
    size_t totalRows = initialRowCount;
    bool eof = false;
    auto lastFlush = std::chrono::steady_clock::now();

    while (!cancelFetchM.load(std::memory_order_acquire) && statement)
    {
        bool hasRow = false;
        try
        {
            hasRow = statement->fetch();
        }
        catch (const std::exception& e)
        {
            wxLogDebug("DataGridTable::backgroundFetchWorker() fetch error: %s", e.what());
            hasRow = false;
        }
        catch (...)
        {
            wxLogDebug("DataGridTable::backgroundFetchWorker() unknown fetch error");
            hasRow = false;
        }

        if (!hasRow)
        {
            if (!cancelFetchM.load(std::memory_order_acquire))
                eof = true;
            break;
        }

        try
        {
            // Eagerly preload BLOB previews for the first 250 rows so small
            // result sets and initial viewports remain available even after
            // commit; defer BLOB reads on deeper rows to on-demand viewport
            // paint once background fetching finishes so large Fetch-All runs
            // avoid thousands of synchronous BLOB round-trips.
            const bool preloadBlobs = (totalRows < kEagerBlobPreloadRows);
            DataGridRowBuffer* buf = rowsM.fetchRowBuffer(statement, preloadBlobs);
            batch.push_back(buf);
            ++totalRows;
        }
        catch (const std::exception& e)
        {
            wxLogDebug("DataGridTable::backgroundFetchWorker() row buffer error: %s", e.what());
            eof = true;
            break;
        }
        catch (...)
        {
            wxLogDebug("DataGridTable::backgroundFetchWorker() unknown row buffer error");
            eof = true;
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        if (batch.size() >= kMaxBatchRows || (now - lastFlush) >= kFlushInterval)
        {
            {
                std::lock_guard<std::mutex> lock(pendingBatchesMutexM);
                pendingBatchesM.push_back(std::move(batch));
            }
            batch.clear();
            batch.reserve(kMaxBatchRows);
            lastFlush = now;

            if (view)
            {
                wxQueueEvent(view,
                    new wxCommandEvent(wxEVT_FRDG_BATCH_READY, viewId));
            }
        }
    }

    if (!batch.empty())
    {
        std::lock_guard<std::mutex> lock(pendingBatchesMutexM);
        pendingBatchesM.push_back(std::move(batch));
        batch.clear();
    }

    if (eof)
        allRowsFetchedM = true;

    fetchThreadRunningM = false;

    if (view)
    {
        auto* evt = new wxCommandEvent(wxEVT_FRDG_FETCH_DONE, viewId);
        evt->SetExtraLong(static_cast<long>(generation));
        wxQueueEvent(view, evt);
    }
}

void DataGridTable::fetchOne()
{
    try
    {
        if (statementDALM->fetch() || (statementDALM->getColumnCount() > 0))
        {
            const size_t oldRows = rowsM.getRowCount();
            rowsM.addRow(statementDALM);
            allRowsFetchedM = true;

            if (!filterInProgressM.load(std::memory_order_relaxed))
            {
                if (filterOrSortActiveM)
                    appendRowsToMapping(oldRows, rowsM.getRowCount());
                notifyViewRowsChanged();
            }

            if (GetView())   // notify the grid
            {
                // used in frame to update status bar
                wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
                evt.SetExtraLong(1);
                wxPostEvent(GetView(), evt);
            }
        }
    }
    catch (std::exception& e)
    {
        wxLogError("DataGridTable::fetchOne() error: %s", e.what());
    }
    catch (...)
    {
        wxLogError("DataGridTable::fetchOne() unknown error.");
    }
}

void DataGridTable::fetch()
{
    if (!canFetchMoreRows())
        return;

    unsigned oldRows = rowsM.getRowCount();
    bool initial = oldRows == 0;
    // fetch more rows until maxRowToFetchM reached or 50 ms elapsed
    wxLongLong startms = ::wxGetLocalTimeMillis();
    unsigned rowCountInBatch = 0;
    do
    {
        try
        {
            if (!statementDALM->fetch())
                allRowsFetchedM = true;
        }
        catch (const std::exception& e)
        {
            allRowsFetchedM = true;
            wxLogError("Error fetching row %u: %s", rowsM.getRowCount(), e.what());
            ::wxMessageBox(wxString::FromUTF8(e.what()),
                _("A database error occurred."), wxOK|wxICON_ERROR);
        }
        catch (...)
        {
            allRowsFetchedM = true;
            wxLogError("Unknown error fetching row %u.", rowsM.getRowCount());
            ::wxMessageBox(_("A system error occurred!"), _("Error"),
                wxOK|wxICON_ERROR);
        }
        if (allRowsFetchedM)
            break;

        rowsM.addRow(statementDALM);
        ++rowCountInBatch;

        if (!initial && (rowCountInBatch % 64 == 0) && (::wxGetLocalTimeMillis() - startms > 50))
            break;
    }
    while ((fetchAllRowsM && !initial) || rowsM.getRowCount() < maxRowToFetchM);

    unsigned newRows = rowsM.getRowCount() - oldRows;
    if (newRows > 0)
    {
        if (!filterInProgressM.load(std::memory_order_relaxed))
        {
            if (filterOrSortActiveM)
                appendRowsToMapping(oldRows, rowsM.getRowCount());
            notifyViewRowsChanged();
        }

        if (GetView())   // notify the grid
        {
            // used in frame to update status bar
            wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
            evt.SetExtraLong(rowsM.getRowCount());
            wxPostEvent(GetView(), evt);
        }
    }
}

void DataGridTable::fetchAllSynchronous()
{
    stopBackgroundFetch();
    if (!canFetchMoreRows())
        return;

    unsigned oldRows = rowsM.getRowCount();

    while (canFetchMoreRows())
    {
        try
        {
            if (!statementDALM->fetch())
            {
                allRowsFetchedM = true;
                break;
            }
            rowsM.addRow(statementDALM);
        }
        catch (const std::exception& e)
        {
            allRowsFetchedM = true;
            wxLogError("Error fetching row %u: %s", rowsM.getRowCount(), e.what());
            ::wxMessageBox(wxString::FromUTF8(e.what()),
                _("A database error occurred."), wxOK | wxICON_ERROR);
            break;
        }
        catch (...)
        {
            allRowsFetchedM = true;
            wxLogError("Unknown error fetching row %u.", rowsM.getRowCount());
            ::wxMessageBox(_("A system error occurred!"), _("Error"),
                wxOK | wxICON_ERROR);
            break;
        }
    }

    unsigned newRows = rowsM.getRowCount() - oldRows;
    if (newRows > 0)
    {
        if (!filterInProgressM.load(std::memory_order_relaxed))
        {
            if (filterOrSortActiveM)
                appendRowsToMapping(oldRows, rowsM.getRowCount());
            notifyViewRowsChanged();
        }

        if (GetView())
        {
            wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
            evt.SetExtraLong(rowsM.getRowCount());
            wxPostEvent(GetView(), evt);
        }
    }
}

void DataGridTable::addRow(DataGridRowBuffer *buffer, const wxString& sql)
{
    const size_t oldRows = rowsM.getRowCount();
    rowsM.addRow(buffer);
    if (!filterInProgressM.load(std::memory_order_relaxed))
    {
        if (filterOrSortActiveM)
            appendRowsToMapping(oldRows, rowsM.getRowCount());
        notifyViewRowsChanged();
    }

    if (GetView())  // notify the grid
    {
        // used in frame to update status bar
        wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
        evt.SetExtraLong(rowsM.getRowCount());
        wxPostEvent(GetView(), evt);

        // used in frame to show executed statements
        wxCommandEvent evt2(wxEVT_FRDG_STATEMENT, GetView()->GetId());
        evt2.SetString(sql);
        wxPostEvent(GetView(), evt2);
    }
}

wxGridCellAttr* DataGridTable::GetAttr(int row, int col,
    wxGridCellAttr::wxAttrKind kind)
{
    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return wxGridTableBase::GetAttr(row, col, kind);

    DataGridFieldInfo info;
    if (!rowsM.getFieldInfo(realRow, col, info))
        return wxGridTableBase::GetAttr(row, col, kind);

    bool useAttri = readOnlyM || info.rowInserted || info.rowDeleted
        || info.fieldReadOnly || info.fieldModified || info.fieldNull
        || info.fieldNA || info.fieldNumeric || info.fieldBlob;
    if (!useAttri)
        return wxGridTableBase::GetAttr(row, col, kind);

    if (!styleCacheValidM)
        refreshStyleCache();

    // text colour
    wxColour textCol;
    if (info.fieldNull || info.fieldNA)
        textCol = *wxRED;
    else if (info.fieldModified)
        textCol = *wxBLUE;
    else
        textCol = defaultFgColorM;
    cellAttriM->SetTextColour(textCol);

    // background colour
    wxColour bgCol;
    if (info.rowDeleted)
        bgCol = wxColour(255, 208, 208);
    else if (info.rowInserted)
        bgCol = wxColour(235, 255, 200);
    else if (readOnlyM || info.fieldReadOnly || info.fieldBlob)
        bgCol = readonlyBgColorM;
    else
        bgCol = defaultBgColorM;
    cellAttriM->SetBackgroundColour(bgCol);

    // text alignment
    if (info.fieldNumeric)
        cellAttriM->SetAlignment(wxALIGN_RIGHT, wxALIGN_TOP);
    else
        cellAttriM->SetAlignment(wxALIGN_LEFT, wxALIGN_TOP);

    cellAttriM->SetReadOnly(info.fieldReadOnly || info.fieldBlob);

    cellAttriM->SetOverflow(false);

    cellAttriM->IncRef();
    return cellAttriM;
}

wxString DataGridTable::getCellValue(int row, int col)
{
    if (!isValidCellPos(row, col))
        return wxEmptyString;

    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return wxEmptyString;
    if (rowsM.isFieldNA(realRow, col))
        return "N/A";
    if (rowsM.isFieldNull(realRow, col))
        return "[null]";
    return rowsM.getFieldValue(realRow, col);
}

wxString DataGridTable::getCellValueForInsert(int row, int col)
{
    if (!isValidCellPos(row, col))
        return wxEmptyString;

    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return wxEmptyString;
    if (rowsM.isFieldNA(realRow, col))
        return wxEmptyString;

    if (rowsM.isFieldNull(realRow, col))
        return "NULL";
    // return quoted text with Firebird-formatted value
    wxString s(rowsM.getFieldFirebirdValue(realRow, col));
    // Normalize decimal separator for SQL: Firebird always uses dot.
    // If the display value uses comma as decimal separator (locale-
    // dependent formatting) and has no dot, replace comma with dot.
    // Note: values with both comma and dot (e.g. "1,234.56") are left
    // unchanged as the dot is already the decimal separator.
    if (rowsM.isColumnNumeric(col)
            && s.Contains(",") && !s.Contains("."))
        s.Replace(",", ".");
    return "'" + s + "'";
}

wxString DataGridTable::getCellValueForCSV(int row, int col,
    const wxChar& textDelimiter)
{
    if (!isValidCellPos(row, col))
        return wxEmptyString;

    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return wxEmptyString;
    if (rowsM.isFieldNA(realRow, col))
        return wxEmptyString;

    const wxString sTextDelim =
        (textDelimiter != '\0') ? wxString(textDelimiter) : wxString("");

    if (rowsM.isFieldNull(realRow, col))
        return sTextDelim + "NULL" + sTextDelim;
    wxString s(rowsM.getFieldValue(realRow, col));
    if (rowsM.isColumnNumeric(col))
        return s;

    // wxTextOutputStream (which is used to write the CSV file) will convert
    // '\n' to the proper EOL sequence while writing the stream
    // so make sure '\r' isn't doubled on Windows
    s.Replace("\r\n", "\n");

    if (textDelimiter == '\0')
        return s;
    // return quoted text, but escape embedded quotes
    s.Replace(sTextDelim, sTextDelim + sTextDelim);
    return sTextDelim + s + sTextDelim;
}

wxString DataGridTable::GetColLabelValue(int col)
{
    return rowsM.getRowFieldName(col);
}

bool DataGridTable::getFetchAllRows()
{
    return fetchAllRowsM;
}

int DataGridTable::GetNumberCols()
{
    return rowsM.getRowFieldCount();
}

int DataGridTable::GetNumberRows()
{
    if (filterOrSortActiveM)
        return (int)rowMappingM.size();
    return rowsM.getRowCount();
}

int DataGridTable::getStatementColCount()
{
    if (statementDALM)
    {
        // Support any statement that returns columns (Select, Insert/Update/Delete Returning, ExecProcedure)
        return statementDALM->getColumnCount();
    }
    return 0;
}

wxString DataGridTable::getTableName()
{
    if (getStatementColCount() == 0)
        return wxEmptyString;
    return std2wxIdentifier(statementDALM->getColumnTable(0),
        databaseM->getCharsetConverter());
}

void DataGridTable::getTableNames(wxArrayString& tables)
{
    int colCount = getStatementColCount();
    if (colCount == 0)
    {
        tables.clear();
        return;
    }
    for (int i = 0; i < colCount; i++)
    {
        wxString tn = std2wxIdentifier(statementDALM->getColumnTable(i),
            databaseM->getCharsetConverter());
        wxString cn = std2wxIdentifier(statementDALM->getColumnName(i),
            databaseM->getCharsetConverter());

        if (wxNOT_FOUND == tables.Index(tn))
        {
            // check if table exists in metadata
            Table *t = dynamic_cast<Table *>(databaseM->findRelation(
                Identifier(tn)));
            if (!t || t->isSystem())
                continue;
            t->ensureChildrenLoaded();

            // check if table's column is 'real'
            ColumnPtr c = t->findColumn(cn);
            if (c && c->getComputedSource().empty())
            {
                tables.Add(tn);
                break;
            }
        }
    }
}

void DataGridTable::getFields(const wxString& table,
    DataGridTable::FieldSet& flds)
{
    int colCount = getStatementColCount();
    if (colCount == 0)
        return;
    Table *t = dynamic_cast<Table *>(databaseM->findRelation(
        Identifier(table)));
    if (!t || t->isSystem())
        return;
    t->ensureChildrenLoaded();

    typedef std::pair<ResultsetColumnDef *, int> TempPair;
    typedef std::map<Column *, TempPair> TempMap;
    TempMap fields;
    for (int i = 0; i < colCount; i++)
    {
        wxString tn = std2wxIdentifier(statementDALM->getColumnTable(i),
            databaseM->getCharsetConverter());
        wxString cn = std2wxIdentifier(statementDALM->getColumnName(i),
            databaseM->getCharsetConverter());

        if (tn != table)
            continue;
        // check if field exists in the table (and is not computed)
        ColumnPtr c = t->findColumn(cn);
        if (c && c->getComputedSource().empty()
            && fields.find(c.get()) == fields.end())
        {
            TempPair p(rowsM.getColumnDef(i), i);
            fields.insert(std::pair<Column *, TempPair> (c.get(), p));
        }
    }

    // we have item list sorted by column *, but user probably expects the
    // same order as in the grid, so we sort it
    typedef std::pair<ResultsetColumnDef *, Column *> FinalPair;
    for (TempMap::iterator it = fields.begin(); it != fields.end(); ++it)
    {
        FinalPair p((*it).second.first, (*it).first);
        flds.insert(std::pair<int,FinalPair>((*it).second.second, p));
    }
}

Database *DataGridTable::getDatabase()
{
    return databaseM;
}

wxString DataGridTable::GetValue(int row, int col)
{
    try
    {
        if (!isValidCellPos(row, col))
            return wxEmptyString;

        int realRow = getRealRowIndex(row);
        if (realRow < 0)
            return wxEmptyString;

        if (rowsM.isFieldNA(realRow, col))
            return "N/A";
        if (rowsM.isFieldNull(realRow, col))
            return "[null]";
        // Never touch Firebird BLOB handles from UI paint while the background
        // fetch thread is actively reading from the same statement/attachment;
        // once background fetching completes, unloaded BLOB previews load lazily
        // on demand for visible rows.
        wxString s;
        if (isBackgroundFetching() && rowsM.isBlobColumn(col))
            s = rowsM.getCachedFieldValue(rowsM.getRowBuffer(realRow), col);
        else
            s = rowsM.getFieldValue(realRow, col);
        // limit returned string to first line (speeds up output in grid) unless multiline display is enabled
        if (!GridCellFormats::get().showMultilineText())
        {
            size_t eol = s.find_first_of("\r\n");
            if (eol != wxString::npos)
                s.erase(eol);
        }
        return s;
    }
    catch (...)
    {
        // Never allow an exception to escape GetValue() across native GUI paint callbacks (#779).
        return _("[ERROR]");
    }
}

void DataGridTable::initialFetch(bool readonly)
{
    wxLogDebug("DataGridTable::initialFetch() starting.");
    Clear();
    if (!statementDALM)
        return;
    allRowsFetchedM = false;
    readOnlyM = readonly;
    canInsertRowsIsSetM = false;
    canInsertRowsM = false;
    maxRowToFetchM = 100;
    prefetchTrackerM.reset();

    try
    {
        wxLogDebug("DataGridTable::initialFetch() initializing rowsM with statementDALM. Col count: %d", statementDALM->getColumnCount());
        rowsM.initialize(statementDALM);
        wxLogDebug("DataGridTable::initialFetch() rowsM initialized.");
    }
    catch (std::exception& e)
    {
        wxLogError("DataGridTable::initialFetch() error: %s", e.what());
        ::wxMessageBox(wxString::FromUTF8(e.what()),
            _("A database error occurred."), wxOK | wxICON_ERROR);
    }
    catch (...)
    {
        wxLogError("DataGridTable::initialFetch() unknown error.");
        ::wxMessageBox(_("A system error occurred!"), _("Error"),
            wxOK | wxICON_ERROR);
    }

    if (GetView())
    {
        wxGridTableMessage msg(this, wxGRIDTABLE_NOTIFY_COLS_APPENDED,
            rowsM.getRowFieldCount());
        GetView()->ProcessTableMessage(msg);
    }

    bool execProc = (statementDALM->getType() == fr::StatementType::ExecProcedure);

    if (execProc)
    {
        wxLogDebug("DataGridTable::initialFetch() calling fetchOne() for procedure.");
        fetchOne();
    }
    else
    {
        wxLogDebug("DataGridTable::initialFetch() calling fetch() for SELECT.");
        fetch();
    }
    wxLogDebug("DataGridTable::initialFetch() finished.");
}

bool DataGridTable::IsEmptyCell(int row, int col)
{
    return !isValidCellPos(row, col);
}

bool DataGridTable::isNullableColumn(int col)
{
    return rowsM.isColumnNullable(col);
}

bool DataGridTable::isNullCell(int row, int col)
{
    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return true;
    return rowsM.isFieldNull(realRow, col);
}

bool DataGridTable::isNumericColumn(int col)
{
    return rowsM.isColumnNumeric(col);
}

bool DataGridTable::isReadonlyColumn(int col)
{
    return readOnlyM || rowsM.isColumnReadonly(col);
}

bool DataGridTable::isValidCellPos(int row, int col)
{
    return (row >= 0 && col >= 0 && row < GetNumberRows()
        && col < (int)rowsM.getRowFieldCount());
}

bool DataGridTable::canInsertRows()
{
    if (!canInsertRowsIsSetM)
    {
        wxArrayString tables;
        getTableNames(tables);
        canInsertRowsIsSetM = true;
        canInsertRowsM = tables.GetCount() > 0;
    }
    return canInsertRowsM;
}

bool DataGridTable::canRemoveRow(size_t row)
{
    int realRow = getRealRowIndex((int)row);
    if (realRow < 0)
        return false;
    return rowsM.canRemoveRow(realRow);
}

bool DataGridTable::needsMoreRowsFetched()
{
    if (allRowsFetchedM)
        return false;
    // true if all rows are to be fetched, or more rows should be cached
    // for more responsive grid scrolling
    return (fetchAllRowsM || rowsM.getRowCount() < maxRowToFetchM);
}

void DataGridTable::updatePrefetchTargetForViewport(
    int firstVisibleRow, int lastVisibleRow, int cursorRow)
{
    maxRowToFetchM = prefetchTrackerM.evaluate(
        firstVisibleRow,
        lastVisibleRow,
        cursorRow,
        GetNumberRows(),
        rowsM.getRowCount(),
        maxRowToFetchM,
        allRowsFetchedM.load(std::memory_order_relaxed),
        fetchAllRowsM,
        !currentFilterTextM.IsEmpty());
}

void DataGridTable::setFetchAllRecords(bool fetchall)
{
    fetchAllRowsM = fetchall;
}

fr::IBlobPtr DataGridTable::getBlob(unsigned row, unsigned col, bool validateBlob)
{
    int realRow = getRealRowIndex((int)row);
    if (realRow < 0)
        return fr::IBlobPtr();
    return rowsM.getBlob(realRow, col, validateBlob);
}

DataGridRowsBlob DataGridTable::setBlobPrepare(unsigned row, unsigned col)
{
    int realRow = getRealRowIndex((int)row);
    if (realRow < 0)
    {
        DataGridRowsBlob b;
        b.blob = 0;
        b.col = 0;
        b.row = 0;
        b.stDAL = 0;
        return b;
    }
    return rowsM.setBlobPrepare(realRow, col);
}

void DataGridTable::setBlob(DataGridRowsBlob &b)
{
    stopBackgroundFilter();
    rowsM.setBlob(b);
}

void DataGridTable::importBlobFile(const wxString& filename, int row, int col,
    ProgressIndicator *pi)
{
    int realRow = getRealRowIndex(row);
    if (realRow >= 0)
    {
        stopBackgroundFilter();
        rowsM.importBlobFile(filename, realRow, col, pi);
    }
}

void DataGridTable::exportBlobFile(const wxString& filename, int row, int col,
    ProgressIndicator *pi)
{
    int realRow = getRealRowIndex(row);
    if (realRow >= 0)
        rowsM.exportBlobFile(filename, realRow, col, pi);
}

bool DataGridTable::isBlobColumn(int col, bool* pIsTextual)
{
    return rowsM.isBlobColumn(col, pIsTextual);
}

void DataGridTable::SetValue(int row, int col, const wxString& value)
{
    // We need explicit exception handling here since wxGrid gets
    // into inconsistent state if exeption is thrown from here
    // (as this is not regular event-handler, but a virtual function)
    // An exception may be thrown when user string cannot be converted
    // to the actual column's data type, or when Firebird rejects the
    // UPDATE statement. See bug report #1882666 at sf.net.
    try
    {
        int realRow = getRealRowIndex(row);
        if (realRow < 0 || realRow >= (int)rowsM.getRowCount() || col < 0 || col >= (int)rowsM.getRowFieldCount())
            return;

        stopBackgroundFilter();
        wxString statement = rowsM.setFieldValue(realRow, col, value,
            nullFlagM);
        nullFlagM = false;  // reset

        if (statement.IsEmpty())
            return;

        if (wxGrid* grid = GetView())
        {
            // used in frame to show executed statements
            wxCommandEvent evt(wxEVT_FRDG_STATEMENT, grid->GetId());
            evt.SetString(statement);
            wxPostEvent(grid, evt);

            // used in frame to repaint cell (text color may have changed)
            wxCommandEvent evt2(wxEVT_FRDG_INVALIDATEATTR, grid->GetId());
            wxPostEvent(grid, evt2);
        }
    }
    catch (const FRError& err)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("Invalid data"), err.what(),
            AdvancedMessageDialogButtonsOk());
    }
    catch (const IBPP::Exception& e)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("Database error"), e.what(),
            AdvancedMessageDialogButtonsOk());
    }
    catch (const std::exception& e)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("Database error"), wxString::FromUTF8(e.what()),
            AdvancedMessageDialogButtonsOk());
    }
    catch (...)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("System error"), _("Unhandled exception"),
            AdvancedMessageDialogButtonsOk());
    }
}

void DataGridTable::setValueToNull(int row, int col)
{
    int realRow = getRealRowIndex(row);
    if (realRow < 0)
        return;
    setNullFlag(true);
    SetValue(row, col, "[null]");
    if (isBlobColumn(col,0))
    {
        // set blob to null
        DataGridRowsBlob b;
        b.blob = 0;
        b.col  = col;
        b.row  = realRow;
        b.stDAL = statementDALM;
        rowsM.setBlob(b);
    }
}

bool DataGridTable::DeleteRows(size_t pos, size_t numRows)
{
    wxArrayInt rows;
    for (size_t i = 0; i < numRows; ++i)
        rows.Add(int(pos + i));
    return removeViewRows(rows) == numRows;
}

size_t DataGridTable::removeViewRows(const wxArrayInt& viewRows)
{
    // Translate all rows before anything is changed: in a sorted or filtered
    // grid the view rows differ from the rows in the internal storage, and
    // stopping a pending filter below may change the mapping
    std::vector<int> realRows;
    realRows.reserve(viewRows.GetCount());
    for (size_t i = 0; i < viewRows.GetCount(); ++i)
        realRows.push_back(getRealRowIndex(viewRows[i]));

    const bool filterPending = isFiltering();
    size_t removed = 0;

    // Needs explicit exception handling (see comment for SetValue)
    try
    {
        stopBackgroundFilter();
        for (int realRow : realRows)
        {
            wxString statement;
            if (realRow < 0 || !rowsM.removeRows(realRow, 1, statement))
                break;
            ++removed;

            // used in frame to show executed statements
            if (wxGrid* grid = GetView())
            {
                wxCommandEvent evt(wxEVT_FRDG_STATEMENT, grid->GetId());
                evt.SetString(statement);
                wxPostEvent(grid, evt);
            }
        }
    }
    catch (const IBPP::Exception& e)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("Database error"), e.what(),
            AdvancedMessageDialogButtonsOk());
    }
    catch (const std::exception& e)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("Database error"), wxString::FromUTF8(e.what()),
            AdvancedMessageDialogButtonsOk());
    }
    catch (...)
    {
        showErrorDialog(wxGetTopLevelParent(wxGetActiveWindow()),
            _("System error"), _("Unhandled exception"),
            AdvancedMessageDialogButtonsOk());
    }

    // Removed rows are only marked as deleted, so the row mapping stays valid
    // unless a filter that was still being computed had to be cancelled
    if (filterPending)
    {
        updateRowMapping();
        notifyViewRowsChanged();
    }
    else if (removed > 0 && GetView())
        GetView()->ForceRefresh();
    return removed;
}

DEFINE_EVENT_TYPE(wxEVT_FRDG_ROWCOUNT_CHANGED)
DEFINE_EVENT_TYPE(wxEVT_FRDG_STATEMENT)
DEFINE_EVENT_TYPE(wxEVT_FRDG_INVALIDATEATTR)
DEFINE_EVENT_TYPE(wxEVT_FRDG_BATCH_READY)
DEFINE_EVENT_TYPE(wxEVT_FRDG_FETCH_DONE)
DEFINE_EVENT_TYPE(wxEVT_FRDG_FILTER_DONE)

namespace
{
struct FilterSortCancelled {};
}

int DataGridTable::getRealRowIndex(int row) const
{
    if (filterOrSortActiveM)
    {
        if (row >= 0 && row < (int)rowMappingM.size())
            return (int)rowMappingM[row];
        return -1;
    }
    return row;
}

void DataGridTable::notifyViewRowsChanged(int oldViewRows)
{
    if (!GetView())
        return;
    int currentGridRows = (oldViewRows >= 0) ? oldViewRows : GetView()->GetNumberRows();
    int targetTableRows = GetNumberRows();
    if (targetTableRows > currentGridRows)
    {
        wxGridTableMessage msg(this, wxGRIDTABLE_NOTIFY_ROWS_APPENDED, targetTableRows - currentGridRows);
        GetView()->ProcessTableMessage(msg);
    }
    else if (targetTableRows < currentGridRows)
    {
        wxGridTableMessage msg(this, wxGRIDTABLE_NOTIFY_ROWS_DELETED, targetTableRows, currentGridRows - targetTableRows);
        GetView()->ProcessTableMessage(msg);
    }
    GetView()->ForceRefresh();
}

bool DataGridTable::compareRowIndices(size_t a, size_t b, int col, bool asc,
    const std::vector<const DataGridRowBuffer*>* snapshot) const
{
    const DataGridRowBuffer* bufA = snapshot
        ? (*snapshot)[a] : rowsM.getRowBuffer(static_cast<unsigned>(a));
    const DataGridRowBuffer* bufB = snapshot
        ? (*snapshot)[b] : rowsM.getRowBuffer(static_cast<unsigned>(b));

    bool nullA = !bufA || bufA->isFieldNull(static_cast<unsigned>(col));
    bool nullB = !bufB || bufB->isFieldNull(static_cast<unsigned>(col));
    if (nullA != nullB)
    {
        // In ascending sort, NULL values sort last
        // In descending sort, NULL values sort first
        return asc ? !nullA : nullA;
    }
    if (nullA && nullB)
        return false;

    int cmp = rowsM.compareCachedFieldValues(bufA, bufB,
        static_cast<unsigned>(col));
    return asc ? (cmp < 0) : (cmp > 0);
}

void DataGridTable::appendRowsToMapping(size_t startRow, size_t endRow)
{
    if (startRow >= endRow)
        return;

    rowsM.prepareForBackgroundFilter();
    CaseInsensitiveNeedle needle(currentFilterTextM);
    const size_t prevMappedSize = rowMappingM.size();

    for (size_t r = startRow; r < endRow; ++r)
    {
        const DataGridRowBuffer* buf = rowsM.getRowBuffer(static_cast<unsigned>(r));
        if (needle.empty() || rowsM.rowMatchesFilterCached(buf, needle))
            rowMappingM.push_back(r);
    }

    if (rowMappingM.size() > prevMappedSize
        && sortedColM >= 0 && sortedColM < GetNumberCols())
    {
        const int col = sortedColM;
        const bool asc = sortAscendingM;
        auto cmp = [this, col, asc](size_t a, size_t b) {
            return compareRowIndices(a, b, col, asc, nullptr);
        };
        auto deltaBegin = rowMappingM.begin() + static_cast<std::ptrdiff_t>(prevMappedSize);
        std::stable_sort(deltaBegin, rowMappingM.end(), cmp);
        if (prevMappedSize > 0)
            std::inplace_merge(rowMappingM.begin(), deltaBegin, rowMappingM.end(), cmp);
    }

    filterOrSortActiveM = (!needle.empty() || sortedColM >= 0);
}

void DataGridTable::updateRowMapping()
{
    rowsM.prepareForBackgroundFilter();
    size_t count = rowsM.getRowCount();
    rowMappingM.clear();

    CaseInsensitiveNeedle needle(currentFilterTextM);
    if (needle.empty())
    {
        rowMappingM.reserve(count);
        for (size_t r = 0; r < count; ++r)
            rowMappingM.push_back(r);
    }
    else
    {
        for (size_t r = 0; r < count; ++r)
        {
            const DataGridRowBuffer* buf = rowsM.getRowBuffer(static_cast<unsigned>(r));
            if (rowsM.rowMatchesFilterCached(buf, needle))
                rowMappingM.push_back(r);
        }
    }

    if (sortedColM >= 0 && sortedColM < GetNumberCols())
    {
        int col = sortedColM;
        bool asc = sortAscendingM;
        std::stable_sort(rowMappingM.begin(), rowMappingM.end(),
            [this, col, asc](size_t a, size_t b) {
                return compareRowIndices(a, b, col, asc, nullptr);
            });
    }

    filterOrSortActiveM = (!needle.empty() || sortedColM >= 0);
}

void DataGridTable::stopBackgroundFilter()
{
    filterTrackerM.cancelCurrent();
    if (backgroundFilterThreadM.joinable())
        backgroundFilterThreadM.join();
    filterInProgressM.store(false, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(filterResultMutexM);
        completedFilterM = CompletedFilterResult{};
    }
}

void DataGridTable::startFilterRowsAsync(const wxString& filterText)
{
    stopBackgroundFilter();
    currentFilterTextM = filterText;
    prefetchTrackerM.reset();

    const int numCols = GetNumberCols();
    const bool hasSort = (sortedColM >= 0 && sortedColM < numCols);
    if ((filterText.IsEmpty() && !hasSort) || rowsM.getRowCount() == 0)
    {
        rowMappingM.clear();
        filterOrSortActiveM = (!filterText.IsEmpty() || hasSort);
        notifyViewRowsChanged();
        if (GetView())
        {
            wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
            evt.SetExtraLong(rowsM.getRowCount());
            wxPostEvent(GetView(), evt);
        }
        return;
    }

    rowsM.prepareForBackgroundFilter();
    std::vector<const DataGridRowBuffer*> snapshot;
    rowsM.snapshotBuffers(snapshot);

    const uint64_t jobGen = filterTrackerM.startNewJob();
    const int sortedCol = sortedColM;
    const bool sortAsc = sortAscendingM;
    wxGrid* view = GetView();
    const int viewId = view ? view->GetId() : wxID_ANY;

    filterInProgressM.store(true, std::memory_order_relaxed);

    backgroundFilterThreadM = std::thread(
        [this, jobGen, filterText, sortedCol, sortAsc, numCols, view, viewId,
            snapshot = std::move(snapshot)]() mutable
        {
            auto shouldCancel = [this, jobGen]() {
                return filterTrackerM.isCancelled(jobGen);
            };

            CaseInsensitiveNeedle needle(filterText);
            std::vector<size_t> matches;
            if (needle.empty())
                matches.reserve(snapshot.size());

            bool completed = filterRowRangeCancellable(
                0,
                snapshot.size(),
                [this, &snapshot, &needle](size_t r) {
                    return needle.empty()
                        || rowsM.rowMatchesFilterCached(snapshot[r], needle);
                },
                shouldCancel,
                matches,
                256);

            if (!completed)
                return;

            if (sortedCol >= 0 && sortedCol < numCols && matches.size() > 1)
            {
                try
                {
                    size_t cmpCounter = 0;
                    std::stable_sort(matches.begin(), matches.end(),
                        [this, &snapshot, sortedCol, sortAsc, &shouldCancel, &cmpCounter](
                            size_t a, size_t b)
                        {
                            if (((++cmpCounter) & 0x3FF) == 0 && shouldCancel())
                                throw FilterSortCancelled{};
                            return compareRowIndices(a, b, sortedCol, sortAsc, &snapshot);
                        });
                }
                catch (const FilterSortCancelled&)
                {
                    return;
                }
                if (shouldCancel())
                    return;
            }

            {
                std::lock_guard<std::mutex> lock(filterResultMutexM);
                if (shouldCancel())
                    return;
                completedFilterM.generation = jobGen;
                completedFilterM.filterText = filterText;
                completedFilterM.sortedCol = sortedCol;
                completedFilterM.sortAsc = sortAsc;
                completedFilterM.scannedRows = snapshot.size();
                completedFilterM.mapping = std::move(matches);
                completedFilterM.ready = true;
            }

            if (view)
            {
                wxQueueEvent(view,
                    new wxCommandEvent(wxEVT_FRDG_FILTER_DONE, viewId));
            }
        });
}

bool DataGridTable::applyCompletedFilter()
{
    CompletedFilterResult res;
    {
        std::lock_guard<std::mutex> lock(filterResultMutexM);
        if (!completedFilterM.ready
            || completedFilterM.generation != filterTrackerM.currentGeneration())
        {
            return false;
        }
        res = std::move(completedFilterM);
        completedFilterM = CompletedFilterResult{};
    }

    if (backgroundFilterThreadM.joinable())
        backgroundFilterThreadM.join();
    filterInProgressM.store(false, std::memory_order_relaxed);

    rowMappingM = std::move(res.mapping);
    filterOrSortActiveM = (!currentFilterTextM.IsEmpty() || sortedColM >= 0);

    const size_t totalNow = rowsM.getRowCount();
    if (filterOrSortActiveM && totalNow > res.scannedRows)
        appendRowsToMapping(res.scannedRows, totalNow);

    notifyViewRowsChanged();

    if (GetView())
    {
        wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetView()->GetId());
        evt.SetExtraLong(rowsM.getRowCount());
        wxPostEvent(GetView(), evt);
    }
    return true;
}

void DataGridTable::filterRows(const wxString& filterText)
{
    stopBackgroundFilter();
    currentFilterTextM = filterText;
    prefetchTrackerM.reset();
    updateRowMapping();
    notifyViewRowsChanged();
}

void DataGridTable::sortColumn(int col, bool ascending)
{
    stopBackgroundFilter();
    sortedColM = col;
    sortAscendingM = ascending;
    updateRowMapping();
    notifyViewRowsChanged();

    if (GetView() && col >= 0 && col < GetNumberCols())
    {
        if (originalColLabelsM.size() < (size_t)GetNumberCols())
        {
            originalColLabelsM.resize(GetNumberCols());
            for (int c = 0; c < GetNumberCols(); ++c)
                originalColLabelsM[c] = rowsM.getRowFieldName(c);
        }

        for (int c = 0; c < GetNumberCols(); ++c)
        {
            if (c == sortedColM)
                GetView()->SetColLabelValue(c, originalColLabelsM[c] + (sortAscendingM ? " [▲]" : " [▼]"));
            else
                GetView()->SetColLabelValue(c, originalColLabelsM[c]);
        }
    }
}

void DataGridTable::toggleSortColumn(int col)
{
    if (sortedColM == col)
    {
        if (sortAscendingM)
            sortColumn(col, false);
        else
            clearFilterAndSort();
    }
    else
    {
        sortColumn(col, true);
    }
}

void DataGridTable::clearFilterAndSort()
{
    stopBackgroundFilter();
    currentFilterTextM.Clear();
    prefetchTrackerM.reset();
    sortedColM = -1;
    sortAscendingM = true;
    filterOrSortActiveM = false;
    rowMappingM.clear();
    notifyViewRowsChanged();

    if (GetView())
    {
        for (int c = 0; c < GetNumberCols(); ++c)
            GetView()->SetColLabelValue(c, rowsM.getRowFieldName(c));
    }
}

int DataGridTable::getFilteredRowCount()
{
    if (filterOrSortActiveM)
        return (int)rowMappingM.size();
    return rowsM.getRowCount();
}

int DataGridTable::getTotalRowCount()
{
    return rowsM.getRowCount();
}

