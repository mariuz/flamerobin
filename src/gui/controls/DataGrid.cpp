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

#include <wx/clipbrd.h>
#include <wx/fontdlg.h>
#include <wx/grid.h>
#include <wx/settings.h>
#include <wx/textbuf.h>
#include <wx/txtstrm.h>
#include <wx/wfstream.h>
#include <wx/intl.h>

#include "config/Config.h"
#include "core/FRError.h"
#include "core/StringUtils.h"
#include "gui/AdvancedMessageDialog.h"
#include "gui/CommandIds.h"
#include "gui/controls/DataGrid.h"
#include "gui/controls/DataGridTable.h"
#include "gui/FRLayoutConfig.h"
#include "metadata/database.h"
#include "metadata/table.h"

DataGrid::DataGrid(wxWindow* parent, wxWindowID id)
    : wxGrid(parent, id),
      timerM(this, TIMER_ID),
      fetchPollTimerM(this, FETCH_TIMER_ID),
      calculateSumM(true),
      idleConnectedM(false)
{
    // this is necessary for wxWidgets 3.0, otherwise grid will be as wide
    // as the sum of column widths
    SetMinSize(wxSize(100, 50));

    EnableEditing(true);
    SetColLabelValue(0, "");
    SetRowLabelSize(50);
    DisableDragRowSize();
    SetGridLineColour(*wxLIGHT_GREY);
    SetColLabelAlignment(wxALIGN_LEFT, wxALIGN_CENTRE);
    SetRowLabelAlignment(wxALIGN_RIGHT, wxALIGN_CENTRE);
    
    setupStyles();

    updateRowHeights();

    Connect(wxID_ANY, wxEVT_FRDG_BATCH_READY, wxCommandEventHandler(DataGrid::OnBatchReady));
    Connect(wxID_ANY, wxEVT_FRDG_FETCH_DONE, wxCommandEventHandler(DataGrid::OnFetchDone));
    Connect(wxID_ANY, wxEVT_FRDG_FILTER_DONE, wxCommandEventHandler(DataGrid::OnFilterDone));
}

DataGrid::~DataGrid()
{
    onTableCleared();
}

void DataGrid::enableIdleFetch()
{
    if (!idleConnectedM)
    {
        Connect(wxID_ANY, wxEVT_IDLE, wxIdleEventHandler(DataGrid::OnIdle));
        idleConnectedM = true;
    }
}

void DataGrid::disableIdleFetch()
{
    if (idleConnectedM)
    {
        Disconnect(wxID_ANY, wxEVT_IDLE, wxIdleEventHandler(DataGrid::OnIdle));
        idleConnectedM = false;
    }
}

void DataGrid::onTableCleared()
{
    timerM.Stop();
    fetchPollTimerM.Stop();
    cursorToEndTrackerM.clear();
    disableIdleFetch();
}

void DataGrid::completeBackgroundFetchUI()
{
    fetchPollTimerM.Stop();
    DataGridTable* table = getDataGridTable();
    if (!table)
    {
        cursorToEndTrackerM.clear();
        disableIdleFetch();
        return;
    }

    if (config().get("gridShowMultilineText", false))
        AutoSizeRows(false);
    AdjustScrollbars();
    if (!table->canFetchMoreRows())
        disableIdleFetch();

    if (cursorToEndTrackerM.consumeShouldMoveToEnd(GetNumberRows(), GetNumberCols()))
    {
        wxGridCellCoords endCell(GetNumberRows() - 1, GetNumberCols() - 1);
        SetCurrentCell(endCell);
        MakeCellVisible(endCell);
    }

    notifyRowCountChanged();
}

void DataGrid::notifyRowCountChanged()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;
    wxCommandEvent evt(wxEVT_FRDG_ROWCOUNT_CHANGED, GetId());
    evt.SetExtraLong(table->getTotalRowCount());
    wxPostEvent(this, evt);
}

void DataGrid::copyToClipboard(const wxString cbText)
{
    if (!wxTheClipboard->Open())
    {
        wxMessageBox(_("Cannot open clipboard"), _("Error"), wxOK|wxICON_EXCLAMATION);
        return;
    }

    if (!wxTheClipboard->SetData(new wxTextDataObject(cbText)))
        wxMessageBox(_("Cannot write to clipboard"), _("Error"), wxOK|wxICON_EXCLAMATION);
    wxTheClipboard->Close();
}

void DataGrid::extendSelection(int direction)
{
    // extend selection of cell selection blocks
    wxGridCellCoordsArray tlCells(GetSelectionBlockTopLeft());
    wxGridCellCoordsArray brCells(GetSelectionBlockBottomRight());
    wxASSERT(tlCells.GetCount() == brCells.GetCount());
    for (size_t i = 0; i < tlCells.GetCount(); ++i)
    {
        wxGridCellCoords tl = tlCells[i];
        wxGridCellCoords br = brCells[i];
        if (direction & wxHORIZONTAL)
        {
            for (int r = tl.GetRow(); r <= br.GetRow(); ++r)
                SelectRow(r, true);
        }
        if (direction & wxVERTICAL)
        {
            for (int c = tl.GetCol(); c <= br.GetCol(); ++c)
                SelectCol(c, true);
        }
    }

    // extend selection of single selected cells
    // if no other selection then extend selection of active cell
    wxGridCellCoordsArray selCells(GetSelectedCells());
    if (!tlCells.GetCount() && !brCells.GetCount() && !selCells.GetCount())
        selCells.Add(wxGridCellCoords(GetGridCursorRow(), GetGridCursorCol()));
    for (size_t i = 0; i < selCells.GetCount(); ++i)
    {
        wxGridCellCoords cc = selCells[i];
        if (direction & wxHORIZONTAL)
            SelectRow(cc.GetRow(), true);
        if (direction & wxVERTICAL)
            SelectCol(cc.GetCol(), true);
    }
}

void DataGrid::fetchData(bool readonly, bool startAsyncFetch)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    onTableCleared();

    wxBusyCursor bc;
    BeginBatch();
    ClearSelection();
    table->initialFetch(readonly);

    for (int i = 0; i < table->GetNumberCols(); i++)
    {
        wxGridCellAttr *ca = new wxGridCellAttr;
        ca->SetAlignment(
            (table->isNumericColumn(i)) ? wxALIGN_RIGHT : wxALIGN_LEFT,
            wxALIGN_TOP);
        if (readonly || table->isReadonlyColumn(i) || table->isBlobColumn(i))
        {
            ca->SetReadOnly(true);
            ca->SetBackgroundColour(frlayoutconfig().getReadonlyColour());
        }
        ca->SetOverflow(false);
        if (config().get("gridShowMultilineText", false) && !table->isNumericColumn(i))
        {
            ca->SetRenderer(new wxGridCellAutoWrapStringRenderer());
            if (!ca->IsReadOnly())
                ca->SetEditor(new wxGridCellAutoWrapStringEditor());
        }
        SetColAttr(i, ca);
    }
    // Gate the initial autofit on the same preference as the post-execute
    // autofit so the user can actually opt out. Default to true to match
    // existing behaviour (this call was previously unconditional).
    if (config().get("autofitColumnsOnExecute", true))
        autoSizeColumnsSampled();
    if (config().get("gridShowMultilineText", false))
        AutoSizeRows(false);

    if (GetNumberRows() > 0 && GetNumberCols() > 0)
    {
        SetGridCursor(0, 0);
        MakeCellVisible(0, 0);
    }
    EndBatch();

    AdjustScrollbars();
    ForceRefresh();

    // event handler is only needed if not all rows have already been
    // fetched
    if (startAsyncFetch && table->canFetchMoreRows())
    {
        if (table->getFetchAllRows())
            fetchAll();
        else
            enableIdleFetch();
    }

    Layout();
}

DataGridTable* DataGrid::getDataGridTable()
{
    DataGridTable* table = dynamic_cast<DataGridTable*>(GetTable());
    return table;
}

void DataGrid::notifyIfUnfetchedData()
{
    DataGridTable* table = getDataGridTable();
    if (table && table->canFetchMoreRows())
    {
        showInformationDialog(wxGetTopLevelParent(this),
            _("Not all records in the result set are copied to the clipboard."),
            _("The result set has unfetched data. Only the records that have already been fetched will be copied. Use the \"Fetch all data\" command in the popup menu first if you want to copy the complete data set."),
            AdvancedMessageDialogButtonsOk(), config(), "DIALOG_InfoClipboardCopyUnfetched",
            _("Do not show this information again"));
    }
}

void DataGrid::showPopupMenu(wxPoint cursorPos)
{
    SetFocus();

    wxMenu m;
    // TODO: merge this with ExecuteSqlFrame's menu
    m.Append(Cmds::DataGrid_FetchAll, _("Fetch all records"));
    m.Append(Cmds::DataGrid_CancelFetchAll, _("Stop fetching all records"));
    m.AppendSeparator();

    // Issue #228: best-fit columns to their content on demand. Also
    // available as an automatic step after query execution via the
    // "autofitColumnsOnExecute" Preference.
    m.Append(Cmds::DataGrid_AutofitColumns, _("Best fit all columns"));
    m.Append(Cmds::DataGrid_AutofitRows, _("Best fit all rows"));
    m.AppendSeparator();

    m.Append(wxID_COPY, _("Copy"));
    m.Append(Cmds::DataGrid_Copy_with_header, _("Copy with headers"));
    m.Append(Cmds::DataGrid_Copy_as_insert, _("Copy as INSERT statements"));
    m.Append(Cmds::DataGrid_Copy_as_update, _("Copy as UPDATE statements"));
    m.Append(Cmds::DataGrid_Copy_as_upins, _("Copy as UPDATE INSERT statements"));
    m.Append(Cmds::DataGrid_Copy_as_inList, _("Copy as IN list"));
    m.Append(Cmds::DataGrid_Export_data, _("Export data..."));
    m.Append(Cmds::DataGrid_Save_as_html, _("Save as HTML file..."));
    m.Append(Cmds::DataGrid_Save_as_csv, _("Save as CSV file..."));
    m.Append(Cmds::DataGrid_Save_as_tsv, _("Save as TSV file..."));
    m.Append(Cmds::DataGrid_Save_as_json, _("Save as JSON file..."));
    m.Append(Cmds::DataGrid_Save_as_xml, _("Save as XML file..."));
    m.Append(Cmds::DataGrid_Save_as_excel, _("Save as Excel XML file..."));
    m.Append(Cmds::DataGrid_Save_as_markdown, _("Save as Markdown table..."));
    m.AppendSeparator();

    m.Append(Cmds::DataGrid_EditBlob, _("Edit BLOB..."));
    m.Append(Cmds::DataGrid_ImportBlob, _("Import BLOB from file..."));
    m.Append(Cmds::DataGrid_ExportBlob, _("Save BLOB to file..."));
    m.AppendSeparator();

    m.Append(Cmds::DataGrid_SetFieldToNULL, _("Set field to NULL"));
    m.Append(Cmds::DataGrid_Delete_row, _("Delete row(s)"));
    m.AppendSeparator();

    PopupMenu(&m, cursorPos);
}

void DataGrid::updateRowHeights()
{
    // HACK alert: this is taken straight from wxWidgets grid.cpp...
#if defined(__WXGTK__)
    int extraHeight = 8;
#else
    int extraHeight = 4;
#endif

    wxScreenDC dc;
    // adjust height of grid header row (extra 3 pixels for border)
    dc.SetFont(GetLabelFont());
    SetColLabelSize(dc.GetCharHeight() + extraHeight + 3);

    // adjust height of rows (extra pixel for grid lines)
    // and make grid scroll by that amount
    dc.SetFont(GetDefaultCellFont());
    int h = dc.GetCharHeight() + extraHeight + 1;
    SetRowMinimalAcceptableHeight(h);
    SetDefaultRowSize(h, true);
    SetScrollLineY(h);
}

void DataGrid::refreshAndInvalidateAttributes()
{
    if (DataGridTable* table = getDataGridTable())
        table->refreshStyleCache();
    ClearAttrCache();
    Refresh();
}

namespace
{
GridSelectionHelper buildGridSelection(wxGrid* grid)
{
    const int numRows = grid->GetNumberRows();
    const int numCols = grid->GetNumberCols();

    wxArrayInt wxRows = grid->GetSelectedRows();
    std::vector<int> selRows(wxRows.begin(), wxRows.end());

    wxArrayInt wxCols = grid->GetSelectedCols();
    std::vector<int> selCols(wxCols.begin(), wxCols.end());

    wxGridCellCoordsArray blocksTL = grid->GetSelectionBlockTopLeft();
    wxGridCellCoordsArray blocksBR = grid->GetSelectionBlockBottomRight();
    const size_t blockCount = std::min(blocksTL.size(), blocksBR.size());
    std::vector<GridCellBlock> blocks;
    blocks.reserve(blockCount);
    for (size_t i = 0; i < blockCount; ++i)
    {
        blocks.push_back(GridCellBlock{
            blocksTL[i].GetRow(), blocksTL[i].GetCol(),
            blocksBR[i].GetRow(), blocksBR[i].GetCol()
        });
    }

    wxGridCellCoordsArray wxCells = grid->GetSelectedCells();
    std::vector<std::pair<int, int>> cells;
    cells.reserve(wxCells.size());
    for (size_t i = 0; i < wxCells.size(); ++i)
        cells.emplace_back(wxCells[i].GetRow(), wxCells[i].GetCol());

    return GridSelectionHelper(numRows, numCols, selRows, selCols, blocks, cells);
}
} // namespace

void DataGrid::copyToClipboard(bool headers)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    const GridSelectionHelper sel = buildGridSelection(this);
    bool all = true;
    bool any = false;
    {
        wxBusyCursor cr;
        wxString sRows;
        wxString sHeaders;
        bool bHeaders = headers;
        int64_t selectedCount = 0;
        const wxString eol = wxTextBuffer::GetEOL();

        sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
        {
            wxString sRow;
            wxString sHeader;
            bool first = true;
            for (const auto& interval : colIntervals)
            {
                for (int j = interval.first; j <= interval.second; ++j)
                {
                    // TODO: - align fields in columns ?
                    //       - fields with multiline strings don't really work...
                    if (!first)
                    {
                        sRow += "\t";
                        if (bHeaders)
                            sHeader += "\t";
                    }
                    first = false;
                    sRow += table->getCellValue(i, j);
                    if (bHeaders)
                        sHeader += table->GetColLabelValue(j);
                    any = true;
                    ++selectedCount;
                }
            }
            if (!first)
            {
                sRows += sRow + eol;
                if (bHeaders)
                {
                    sHeaders += sHeader + eol;
                    bHeaders = false;
                }
            }
            return true;
        });

        all = (selectedCount == sel.totalGridCells());
        if (!sRows.IsEmpty())
            copyToClipboard(sHeaders + sRows);
    }

    if (!any)   // no cells selected -> copy a single cell
    {
        copyToClipboard(table->getCellValue(GetGridCursorRow(),
            GetGridCursorCol()));
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::copyToClipboardAsInsert()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (!IsSelection()) // no selection -> select the current cell
    {
        SelectBlock(GetGridCursorRow(), GetGridCursorCol(),
            GetGridCursorRow(), GetGridCursorCol());
    }

    const GridSelectionHelper sel = buildGridSelection(this);
    bool all = true;
    {   // begin busy cursor
        wxBusyCursor cr;
        int sqlDialect = table->getDatabase()->getSqlDialect();

        // TODO: - using one table is not correct for JOINs or sub-SELECTs
        //       - should probably refuse to work if not from one table
        //       - should probably refuse to create INSERT for "[...]"
        //       - table&PK info is available in DataGridRows::statementTablesM
        Identifier tableId(table->getTableName(), sqlDialect);

        // load the (quoted if necessary) column names into an array
        wxArrayString columnNames;
        columnNames.Alloc(GetNumberCols());
        for (int i = 0; i < GetNumberCols(); i++)
        {
            Identifier colId(GetColLabelValue(i), sqlDialect);
            columnNames.Add(colId.getQuoted());
        }

        // NOTE: this has been reworked (compared to myDataGrid), because
        //       not all rows have necessarily the same fields selected
        {
            wxString sRows;
            int64_t selectedCount = 0;
            const wxString insertPrefix = "INSERT INTO " + tableId.getQuoted() + " (";
            const wxString eol = wxTextBuffer::GetEOL();

            sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
            {
                wxString sCols;
                wxString sValues;
                for (const auto& interval : colIntervals)
                {
                    for (int j = interval.first; j <= interval.second; ++j)
                    {
                        if (!sCols.IsEmpty())
                            sCols += ", ";
                        sCols += columnNames[j];
                        if (!sValues.IsEmpty())
                            sValues += ", ";
                        sValues += table->getCellValueForInsert(i, j);
                        ++selectedCount;
                    }
                }
                if (!sCols.IsEmpty())
                {
                    sRows += insertPrefix;
                    sRows += sCols;
                    sRows += ") VALUES (";
                    sRows += sValues;
                    sRows += ");";
                    sRows += eol;
                }
                return true;
            });

            all = (selectedCount == sel.totalGridCells());
            if (!sRows.IsEmpty())
                copyToClipboard(sRows);
        }
    }   // end busy cursor
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::copyToClipboardAsInList()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (!IsSelection()) // no selection -> select the current cell
    {
        SelectBlock(GetGridCursorRow(), GetGridCursorCol(),
            GetGridCursorRow(), GetGridCursorCol());
    }

    const GridSelectionHelper sel = buildGridSelection(this);
    bool all = true;
    {   // begin busy cursor
        wxBusyCursor cr;

        wxString s, sLine;
        int64_t selectedCount = 0;
        const wxString eol = wxTextBuffer::GetEOL();

        sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
        {
            for (const auto& interval : colIntervals)
            {
                for (int j = interval.first; j <= interval.second; ++j)
                {
                    if (!sLine.IsEmpty())
                        sLine += ", ";
                    wxString v(table->getCellValueForInsert(i, j));
                    if (sLine.Length() + v.Length() > 80)   // new line
                    {
                        s += sLine + eol;
                        sLine = v;
                    }
                    else
                        sLine += v;
                    ++selectedCount;
                }
            }
            return true;
        });

        all = (selectedCount == sel.totalGridCells());
        s += sLine;   // add the last line
        if (!s.IsEmpty())
            copyToClipboard(s);
    }   // end busy cursor
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::copyToClipboardAsUpdate()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (!IsSelection()) // no selection -> select the current cell
    {
        SelectBlock(GetGridCursorRow(), GetGridCursorCol(),
            GetGridCursorRow(), GetGridCursorCol());
    }

    const GridSelectionHelper sel = buildGridSelection(this);
    bool all = true;
    {   // begin busy cursor
        wxBusyCursor cr;
        int sqlDialect = table->getDatabase()->getSqlDialect();
        // TODO: - using one table is not correct for JOINs or sub-SELECTs
        //       - should probably refuse to work if not from one table
        //       - should probably refuse to create UPDATE for "[...]"
        //       - we have this info in DataGridRows::statementTablesM
        Identifier tableId(table->getTableName(), sqlDialect);

        // load the (quoted if necessary) column names into an array
        wxArrayString columnNames;
        columnNames.Alloc(GetNumberCols());
        for (int i = 0; i < GetNumberCols(); i++)
        {
            Identifier colId(GetColLabelValue(i), sqlDialect);
            columnNames.Add(colId.getQuoted());
        }

        if (!sel.empty())
        {
            // Hoist table and PK column index lookup out of the per-row loop
            Table* t = 0;
            Database* db = table->getDatabase();
            if (db)
                t = dynamic_cast<Table*>(db->findRelation(tableId));
            if (!t)
            {
                wxMessageBox(wxString::Format(
                    _("Table %s cannot be found in database."),
                    tableId.get().c_str()),
                    _("Error"), wxOK | wxICON_ERROR);
                return;
            }

            std::vector<std::pair<wxString, int>> pkCols;
            PrimaryKeyConstraint* pkc = t->getPrimaryKey();
            if (pkc)
            {
                for (ColumnConstraint::const_iterator ci = pkc->begin();
                    ci != pkc->end(); ++ci)
                {
                    bool found = false;
                    for (int k = 0; k < GetNumberCols(); k++)
                    {
                        if ((*ci) == GetColLabelValue(k))
                        {
                            pkCols.emplace_back(*ci, k);
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        pkCols.clear();    // as if PK doesn't exist
                        break;
                    }
                }
            }

            wxString sRows;
            int64_t selectedCount = 0;
            const wxString updatePrefix = "UPDATE " + tableId.getQuoted() + " SET ";
            const wxString eol = wxTextBuffer::GetEOL();

            sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
            {
                wxString str;
                for (const auto& interval : colIntervals)
                {
                    for (int j = interval.first; j <= interval.second; ++j)
                    {
                        if (!str.IsEmpty())
                            str += ", ";
                        str += eol + columnNames[j]
                            + " = " + table->getCellValueForInsert(i, j);
                        ++selectedCount;
                    }
                }
                if (!str.IsEmpty())
                {
                    wxString where;
                    for (const auto& pkCol : pkCols)
                    {
                        if (!where.IsEmpty())
                            where += " AND ";
                        where += pkCol.first + " = "
                            + table->getCellValueForInsert(i, pkCol.second);
                    }
                    // TODO: if (pkCols.empty())   // WHERE all_cols = all_vals

                    sRows += updatePrefix
                        + str + eol + "WHERE " + where
                        + ";" + eol;
                }
                return true;
            });

            all = (selectedCount == sel.totalGridCells());
            if (!sRows.IsEmpty())
                copyToClipboard(sRows);
        }
        else
        {
            all = (sel.totalGridCells() == 0);
        }
    }   // end busy cursor
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::copyToClipboardAsUpdateInsert()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (!IsSelection()) // no selection -> select the current cell
    {
        SelectBlock(GetGridCursorRow(), GetGridCursorCol(),
            GetGridCursorRow(), GetGridCursorCol());
    }

    const GridSelectionHelper sel = buildGridSelection(this);
    bool all = true;
    {   // begin busy cursor
        wxBusyCursor cr;
        int sqlDialect = table->getDatabase()->getSqlDialect();

        // TODO: - using one table is not correct for JOINs or sub-SELECTs
        //       - should probably refuse to work if not from one table
        //       - should probably refuse to create INSERT for "[...]"
        //       - table&PK info is available in DataGridRows::statementTablesM
        Identifier tableId(table->getTableName(), sqlDialect);

        // load the (quoted if necessary) column names into an array
        wxArrayString columnNames;
        columnNames.Alloc(GetNumberCols());
        for (int i = 0; i < GetNumberCols(); i++)
        {
            Identifier colId(GetColLabelValue(i), sqlDialect);
            columnNames.Add(colId.getQuoted());
        }

        {
            wxString sRows;
            wxString swhere;

            // find primary key (otherwise use all values)
            Table* t = 0;
            Database* db = table->getDatabase();
            if (db)
            {
                t = dynamic_cast<Table*>(
                    db->findRelation(tableId));
            }

            if (!t)
            {
                wxMessageBox(wxString::Format(
                    _("Table %s cannot be found in database."),
                    tableId.get().c_str()),
                    _("Error"), wxOK | wxICON_ERROR);
                return;
            }

            PrimaryKeyConstraint* pkc = t->getPrimaryKey();
            // check if all PK components are available
            if (pkc)
            {
                for (ColumnConstraint::const_iterator ci = pkc->begin();
                    ci != pkc->end(); ++ci)
                {
                    bool found = false;
                    for (int k = 0; k < GetNumberCols(); k++)
                    {
                        if ((*ci) == GetColLabelValue(k))
                        {
                            if (!swhere.IsEmpty())
                                swhere += " , ";
                            swhere += (*ci);

                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        pkc = 0;    // as if PK doesn't exists
                        break;
                    }
                }
            }

            int64_t selectedCount = 0;
            const wxString prefix = "UPDATE OR INSERT INTO " + tableId.getQuoted() + " (";
            const wxString suffix = ") MATCHING (" + swhere + ") ;" + wxTextBuffer::GetEOL();

            sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
            {
                wxString sCols;
                wxString sValues;
                for (const auto& interval : colIntervals)
                {
                    for (int j = interval.first; j <= interval.second; ++j)
                    {
                        if (!sCols.IsEmpty())
                            sCols += ", ";
                        sCols += columnNames[j];
                        if (!sValues.IsEmpty())
                            sValues += ", ";
                        sValues += table->getCellValueForInsert(i, j);
                        ++selectedCount;
                    }
                }

                if (!sCols.IsEmpty())
                {
                    sRows += prefix + sCols + ") VALUES ( " + sValues + suffix;
                }
                return true;
            });

            all = (selectedCount == sel.totalGridCells());
            if (!sRows.IsEmpty())
                copyToClipboard(sRows);
        }
    }   // end busy cursor
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsCSV(const wxString& fileName,
    const wxChar& fieldDelimiter, const wxChar& textDelimiter)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (fileName.empty())
        return;

    bool all = true;
    {
        wxBusyCursor cr;
        // find all columns that have at least one cell selected
        std::vector<bool> selCols(getColumnsWithSelectedCells());
        if (std::find(selCols.begin(), selCols.end(), false) != selCols.end())
            all = false;

        // write CSV file
        wxFileOutputStream fos(fileName);
        if (!fos.Ok()) // TODO: report error
            return;
        wxTextOutputStream outStr(fos);

        // wxTextOutputStream (which is used to write the CSV file) will
        // convert '\n' to the proper EOL sequence while writing the stream
        const wxString sEOL("\n");
        const wxString sFieldDelim(fieldDelimiter);
        const wxString sTextDelim =
            (textDelimiter != '\0') ? wxString(textDelimiter) : wxString("");

        wxString sHeader;
        for (size_t col = 0; col < selCols.size(); col++)
        {
            if (!sHeader.empty())
                sHeader += sFieldDelim;
            sHeader += sTextDelim + GetColLabelValue(col) + sTextDelim;
        }
        if (!sHeader.empty())
            outStr.WriteString(sHeader + sEOL);

        // find all rows that have at least one cell selected
        std::vector<bool> selRows(getRowsWithSelectedCells());
        if (std::find(selRows.begin(), selRows.end(), false) != selRows.end())
            all = false;
        for (size_t row = 0; row < selRows.size(); row++)
        {
            // export only selected rows
            if (!selRows[row])
                continue;
            wxString sRow;
            for (size_t col = 0; col < selCols.size(); col++)
            {
                if (selCols[col])
                {
                    if (!sRow.empty())
                        sRow += sFieldDelim;
                    sRow += table->getCellValueForCSV(row, col, textDelimiter);
                }
            }
            if (!sRow.empty())
                outStr.WriteString(sRow + sEOL);
        }
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsJSON(const wxString& fileName)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (fileName.empty())
        return;

    bool all = true;
    {
        wxBusyCursor cr;
        std::vector<bool> selCols(getColumnsWithSelectedCells());
        if (std::find(selCols.begin(), selCols.end(), false) != selCols.end())
            all = false;

        wxFileOutputStream fos(fileName);
        if (!fos.Ok())
            return;
        wxTextOutputStream outStr(fos);

        // Escape JSON helper
        auto escapeJson = [](const wxString& str) -> wxString {
            wxString res = str;
            res.Replace("\\", "\\\\");
            res.Replace("\"", "\\\"");
            res.Replace("\n", "\\n");
            res.Replace("\r", "\\r");
            res.Replace("\t", "\\t");
            return res;
        };

        outStr.WriteString("[\n");

        std::vector<bool> selRows(getRowsWithSelectedCells());
        if (std::find(selRows.begin(), selRows.end(), false) != selRows.end())
            all = false;

        bool firstRow = true;
        for (size_t row = 0; row < selRows.size(); row++)
        {
            if (!selRows[row])
                continue;

            if (!firstRow)
                outStr.WriteString(",\n");
            firstRow = false;

            outStr.WriteString("  {\n");
            bool firstCol = true;
            for (size_t col = 0; col < selCols.size(); col++)
            {
                if (selCols[col])
                {
                    if (!firstCol)
                        outStr.WriteString(",\n");
                    firstCol = false;

                    wxString colName = GetColLabelValue(col);
                    wxString cellValue = table->GetValue(row, col);

                    outStr.WriteString(wxString::Format(
                        "    \"%s\": \"%s\"",
                        escapeJson(colName).c_str(),
                        escapeJson(cellValue).c_str()
                    ));
                }
            }
            outStr.WriteString("\n  }");
        }
        outStr.WriteString("\n]\n");
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsXML(const wxString& fileName)
{
    DataGridTable* table = getDataGridTable();
    if (!table || fileName.empty())
        return;

    bool all = true;
    {
        wxBusyCursor cr;
        std::vector<bool> selCols(getColumnsWithSelectedCells());
        if (std::find(selCols.begin(), selCols.end(), false) != selCols.end())
            all = false;

        wxFileOutputStream fos(fileName);
        if (!fos.Ok())
            return;
        wxTextOutputStream outStr(fos);

        auto escapeXml = [](const wxString& str) -> wxString {
            wxString res = str;
            res.Replace("&", "&amp;");
            res.Replace("<", "&lt;");
            res.Replace(">", "&gt;");
            res.Replace("\"", "&quot;");
            res.Replace("'", "&apos;");
            return res;
        };

        auto sanitizeTag = [](const wxString& str) -> wxString {
            wxString res;
            for (size_t i = 0; i < str.length(); ++i)
            {
                wxUniChar ch = str[i];
                if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_')
                    res += ch;
                else if (ch >= '0' && ch <= '9')
                {
                    if (res.empty())
                        res += "_";
                    res += ch;
                }
                else
                    res += "_";
            }
            if (res.empty())
                res = "col";
            return res;
        };

        outStr.WriteString("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
        outStr.WriteString("<table xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">\n");

        std::vector<bool> selRows(getRowsWithSelectedCells());
        if (std::find(selRows.begin(), selRows.end(), false) != selRows.end())
            all = false;

        for (size_t row = 0; row < selRows.size(); row++)
        {
            if (!selRows[row])
                continue;

            outStr.WriteString("  <row>\n");
            for (size_t col = 0; col < selCols.size(); col++)
            {
                if (selCols[col])
                {
                    wxString colName = sanitizeTag(GetColLabelValue(col));
                    if (table->isNullCell(row, col))
                    {
                        outStr.WriteString(wxString::Format("    <%s xsi:nil=\"true\"/>\n", colName.c_str()));
                    }
                    else
                    {
                        wxString cellValue = table->GetValue(row, col);
                        outStr.WriteString(wxString::Format(
                            "    <%s>%s</%s>\n",
                            colName.c_str(),
                            escapeXml(cellValue).c_str(),
                            colName.c_str()
                        ));
                    }
                }
            }
            outStr.WriteString("  </row>\n");
        }
        outStr.WriteString("</table>\n");
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsExcel(const wxString& fileName)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    if (fileName.empty())
        return;

    bool all = true;
    {
        wxBusyCursor cr;
        std::vector<bool> selCols(getColumnsWithSelectedCells());
        if (std::find(selCols.begin(), selCols.end(), false) != selCols.end())
            all = false;

        wxFileOutputStream fos(fileName);
        if (!fos.Ok())
            return;
        wxTextOutputStream outStr(fos);

        // Escape XML helper
        auto escapeXml = [](const wxString& str) -> wxString {
            wxString res = str;
            res.Replace("&", "&amp;");
            res.Replace("<", "&lt;");
            res.Replace(">", "&gt;");
            res.Replace("\"", "&quot;");
            res.Replace("'", "&apos;");
            return res;
        };

        outStr.WriteString(
            "<?xml version=\"1.0\"?>\n"
            "<?mso-application progid=\"Excel.Sheet\"?>\n"
            "<Workbook xmlns=\"urn:schemas-microsoft-com:office:spreadsheet\"\n"
            " xmlns:o=\"urn:schemas-microsoft-com:office:office\"\n"
            " xmlns:x=\"urn:schemas-microsoft-com:office:excel\"\n"
            " xmlns:ss=\"urn:schemas-microsoft-com:office:spreadsheet\"\n"
            " xmlns:html=\"http://www.w3.org/TR/REC-html40\">\n"
            " <Worksheet ss:Name=\"Query Results\">\n"
            "  <Table>\n"
        );

        // Header row
        outStr.WriteString("   <Row>\n");
        for (size_t col = 0; col < selCols.size(); col++)
        {
            if (selCols[col])
            {
                outStr.WriteString(wxString::Format(
                    "    <Cell><Data ss:Type=\"String\">%s</Data></Cell>\n",
                    escapeXml(GetColLabelValue(col)).c_str()
                ));
            }
        }
        outStr.WriteString("   </Row>\n");

        std::vector<bool> selRows(getRowsWithSelectedCells());
        if (std::find(selRows.begin(), selRows.end(), false) != selRows.end())
            all = false;

        for (size_t row = 0; row < selRows.size(); row++)
        {
            if (!selRows[row])
                continue;

            outStr.WriteString("   <Row>\n");
            for (size_t col = 0; col < selCols.size(); col++)
            {
                if (selCols[col])
                {
                    wxString cellValue = table->GetValue(row, col);
                    // Determine if numeric for Excel
                    bool isNumeric = false;
                    double dummy;
                    if (cellValue.ToDouble(&dummy))
                        isNumeric = true;

                    outStr.WriteString(wxString::Format(
                        "    <Cell><Data ss:Type=\"%s\">%s</Data></Cell>\n",
                        isNumeric ? "Number" : "String",
                        escapeXml(cellValue).c_str()
                    ));
                }
            }
            outStr.WriteString("   </Row>\n");
        }

        outStr.WriteString(
            "  </Table>\n"
            " </Worksheet>\n"
            "</Workbook>\n"
        );
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsTSV(const wxString& fileName)
{
    saveAsCSV(fileName, '\t', '"');
}

void DataGrid::saveAsMarkdown(const wxString& fileName)
{
    DataGridTable* table = getDataGridTable();
    if (!table || fileName.empty())
        return;

    bool all = true;
    {
        wxBusyCursor cr;
        std::vector<bool> selCols(getColumnsWithSelectedCells());
        if (std::find(selCols.begin(), selCols.end(), false) != selCols.end())
            all = false;

        wxFileOutputStream fos(fileName);
        if (!fos.Ok())
            return;
        wxTextOutputStream outStr(fos);

        auto escapeMd = [](const wxString& str) -> wxString {
            wxString res = str;
            res.Replace("|", "\\|");
            res.Replace("\r\n", "<br>");
            res.Replace("\n", "<br>");
            return res;
        };

        // Header line
        wxString sHeader = "| ";
        wxString sSep = "| ";
        for (size_t col = 0; col < selCols.size(); col++)
        {
            if (selCols[col])
            {
                sHeader += escapeMd(GetColLabelValue(col)) + " | ";
                sSep += "--- | ";
            }
        }
        outStr.WriteString(sHeader + "\n");
        outStr.WriteString(sSep + "\n");

        std::vector<bool> selRows(getRowsWithSelectedCells());
        if (std::find(selRows.begin(), selRows.end(), false) != selRows.end())
            all = false;

        for (size_t row = 0; row < selRows.size(); row++)
        {
            if (!selRows[row])
                continue;

            wxString sRow = "| ";
            for (size_t col = 0; col < selCols.size(); col++)
            {
                if (selCols[col])
                {
                    sRow += escapeMd(table->GetValue(row, col)) + " | ";
                }
            }
            outStr.WriteString(sRow + "\n");
        }
    }
    if (all)
        notifyIfUnfetchedData();
}

void DataGrid::saveAsHTML()
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as"),
        wxEmptyString, wxEmptyString, "*.html",
        _("HTML files (*.html)|*.html|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (fname.empty())
        return;

    // find all columns that have at least one cell selected
    std::vector<bool> selCols(getColumnsWithSelectedCells());

    // write HTML file
    wxFileOutputStream fos(fname);
    if (!fos.Ok()) // TODO: report error
        return;
    wxTextOutputStream outStr(fos);

    outStr.WriteString(
        "<html><head><META \
            HTTP-EQUIV=\"Content-Type\" content=\"text/html; charset=");
    outStr.WriteString(getHtmlCharset());
    outStr.WriteString("\"></head>\
        <body bgcolor=white>\
        <table bgcolor=black cellspacing=1 cellpadding=3 border=0>\
            <tr>\n");
    // write table header
    outStr.WriteString("<tr>");
    int cols = GetNumberCols();
    for (int i = 0; i < cols; i++)
    {
        if (selCols[i])
        {
            outStr.WriteString("<td nowrap><font color=white><b>");
            outStr.WriteString(GetColLabelValue(i));
            outStr.WriteString("</b></font></td>");
        }
    }
    outStr.WriteString("</tr>\n");

    DataGridTable* table = getDataGridTable();
    // write table data
    int rows = GetNumberRows();
    for (int i = 0; i < rows; i++)
    {
        std::vector<bool> selCells(getSelectedCellsInRow(i));
        if (std::count(selCells.begin(), selCells.end(), true) == 0)
            continue;

        outStr.WriteString("<tr bgcolor=white>");
        // write data for selected grid cells only
        for (int j = 0; j < cols; j++)
        {
            if (!selCols[j])
                continue;
            if (!selCells[j])
                outStr.WriteString("<td bgcolor=silver>");
            else if (table->isNullCell(i, j))
                outStr.WriteString("<td><font color=red>NULL</font>");
            else
            {
                outStr.WriteString("<td");
                int halign, valign;
                GetCellAlignment(i, j, &halign, &valign);
                if (halign == wxALIGN_RIGHT)
                    outStr.WriteString(" align=right");
                outStr.WriteString(" nowrap>");
                outStr.WriteString(escapeHtmlChars(table->getCellValue(i, j)));
            }
            outStr.WriteString("</td>");
        }
        outStr.WriteString("</tr>\n");
    }
    outStr.WriteString("</table></body></html>\n");
}

void DataGrid::fetchAll()
{
    DataGridTable* table = getDataGridTable();
    if (table)
    {
        table->setFetchAllRecords(true);
        if (!table->isBackgroundFetching() && table->canFetchMoreRows())
            table->startBackgroundFetch();
        if (table->isBackgroundFetching())
        {
            fetchPollTimerM.Start(100);
            enableIdleFetch();
            notifyRowCountChanged();
        }
        else
        {
            table->processPendingBatches();
            completeBackgroundFetchUI();
        }
    }
}

void DataGrid::cancelFetchAll()
{
    fetchPollTimerM.Stop();
    cursorToEndTrackerM.clear();
    disableIdleFetch();
    DataGridTable* table = getDataGridTable();
    if (table)
    {
        table->setFetchAllRecords(false);
        table->stopBackgroundFetch(true);
        notifyRowCountChanged();
    }
}

std::vector<bool> DataGrid::getColumnsWithSelectedCells()
{
    // fully selected rows cause all columns to have selected cells
    if (GetSelectedRows().size() > 0)
        return std::vector<bool>(GetNumberCols(), true);

    std::vector<bool> ret(GetNumberCols(), false);
    // first mark all completely selected columns
    wxArrayInt cols(GetSelectedCols());
    for (size_t i = 0; i < cols.size(); i++)
        ret[cols[i]] = true;

    // now mark all columns contained in selected blocks
    wxGridCellCoordsArray blocksTL(GetSelectionBlockTopLeft());
    wxGridCellCoordsArray blocksBR(GetSelectionBlockBottomRight());
    for (size_t i = 0; i < blocksTL.size(); i++)
    {
        const wxGridCellCoords& tl = blocksTL[i];
        const wxGridCellCoords& br = blocksBR[i];
        for (int c = tl.GetCol(); c <= br.GetCol(); c++)
            ret[c] = true;
    }

    // now mark all columns of selected single cells
    wxGridCellCoordsArray cells(GetSelectedCells());
    for (size_t i = 0; i < cells.size(); i++)
    {
        const wxGridCellCoords& c = cells[i];
        ret[c.GetCol()] = true;
    }

    return ret;
}

std::vector<bool> DataGrid::getRowsWithSelectedCells()
{
    // fully selected columns cause all rows to have selected cells
    if (GetSelectedCols().size() > 0)
        return std::vector<bool>(GetNumberRows(), true);

    std::vector<bool> ret(GetNumberRows(), false);
    // first mark all completely selected rows
    wxArrayInt rows(GetSelectedRows());
    for (size_t i = 0; i < rows.size(); i++)
        ret[rows[i]] = true;

    // now mark all rows contained in selected blocks
    wxGridCellCoordsArray blocksTL(GetSelectionBlockTopLeft());
    wxGridCellCoordsArray blocksBR(GetSelectionBlockBottomRight());
    for (size_t i = 0; i < blocksTL.size(); i++)
    {
        const wxGridCellCoords& tl = blocksTL[i];
        const wxGridCellCoords& br = blocksBR[i];
        for (int r = tl.GetRow(); r <= br.GetRow(); r++)
            ret[r] = true;
    }

    // now mark all columns of selected single cells
    wxGridCellCoordsArray cells(GetSelectedCells());
    for (size_t i = 0; i < cells.size(); i++)
    {
        const wxGridCellCoords& c = cells[i];
        ret[c.GetRow()] = true;
    }

    return ret;
}

std::vector<bool> DataGrid::getSelectedCellsInRow(int row)
{
    // check whether row is fully selected
    wxArrayInt rows(GetSelectedRows());
    for (size_t i = 0; i < rows.size(); i++)
    {
        if (rows[i] == row)
            return std::vector<bool>(GetNumberCols(), true);
    }

    std::vector<bool> ret(GetNumberCols(), false);
    // first mark cells of all completely selected columns
    wxArrayInt cols(GetSelectedCols());
    for (size_t i = 0; i < cols.size(); i++)
        ret[cols[i]] = true;

    // now mark all columns contained in selected blocks
    wxGridCellCoordsArray blocksTL(GetSelectionBlockTopLeft());
    wxGridCellCoordsArray blocksBR(GetSelectionBlockBottomRight());
    for (size_t i = 0; i < blocksTL.size(); i++)
    {
        const wxGridCellCoords& tl = blocksTL[i];
        const wxGridCellCoords& br = blocksBR[i];
        if (tl.GetRow() <= row && row <= br.GetRow())
        {
            for (int c = tl.GetCol(); c <= br.GetCol(); c++)
                ret[c] = true;
        }
    }

    // now mark all selected single cells
    wxGridCellCoordsArray cells(GetSelectedCells());
    for (size_t i = 0; i < cells.size(); i++)
    {
        const wxGridCellCoords& c = cells[i];
        if (c.GetRow() == row)
            ret[c.GetCol()] = true;
    }

    return ret;
}

wxGridCellCoordsArray DataGrid::getSelectedCells()
{
    wxGridCellCoordsArray result;
    result = wxGrid::GetSelectedCells();

    // add rows in selection blocks that span all columns
    wxGridCellCoordsArray tlCells(wxGrid::GetSelectionBlockTopLeft());
    wxGridCellCoordsArray brCells(wxGrid::GetSelectionBlockBottomRight());
    wxASSERT(tlCells.GetCount() == brCells.GetCount());
    for (size_t i = 0; i < tlCells.GetCount(); ++i)
    {
        wxGridCellCoords tl = tlCells[i];
        wxGridCellCoords br = brCells[i];
        for (int iCol = tl.GetCol(); iCol <= br.GetCol(); iCol++)
        for (int iRow = tl.GetRow(); iRow <= br.GetRow(); iRow++)
        {
            result.Add(wxGridCellCoords(iRow,iCol));
        }
    }

    if (result.size() == 0)
        result.Add(wxGridCellCoords(wxGrid::GetGridCursorRow(),wxGrid::GetGridCursorCol()));

    return result;
}

BEGIN_EVENT_TABLE(DataGrid, wxGrid)
    EVT_CONTEXT_MENU(DataGrid::OnContextMenu)
    EVT_GRID_CELL_LEFT_DCLICK(DataGrid::OnGridCellLeftDClick)
    EVT_GRID_CELL_RIGHT_CLICK(DataGrid::OnGridCellRightClick)
    EVT_GRID_LABEL_LEFT_CLICK(DataGrid::OnGridLabelLeftClick)
    EVT_GRID_LABEL_RIGHT_CLICK(DataGrid::OnGridLabelRightClick)
    EVT_GRID_EDITOR_CREATED(DataGrid::OnEditorCreated)
    EVT_GRID_SELECT_CELL(DataGrid::OnGridCellSelected)
    EVT_GRID_RANGE_SELECT(DataGrid::OnGridRangeSelected)
    //  EVT_GRID_EDITOR_HIDDEN( DataGrid::OnEditorHidden )
    EVT_KEY_DOWN(DataGrid::OnKeyDown)
    EVT_TIMER(DataGrid::TIMER_ID, DataGrid::OnTimer)
    EVT_TIMER(DataGrid::FETCH_TIMER_ID, DataGrid::OnFetchPollTimer)
    EVT_SCROLLWIN(DataGrid::OnScrollWin)
#ifdef __WXGTK__
    EVT_MOUSEWHEEL(DataGrid::OnMouseWheel)
    EVT_SCROLLWIN_THUMBRELEASE(DataGrid::OnThumbRelease)
#endif
END_EVENT_TABLE()

void DataGrid::OnGridCellLeftDClick(wxGridEvent& event)
{
    DataGridTable* table = getDataGridTable();
    if (table)
    {
        int col = event.GetCol();
        int row = event.GetRow();
        if (col >= 0 && row >= 0)
        {
            if (table->isBlobColumn(col))
            {
                wxCommandEvent cmdEvent(wxEVT_COMMAND_MENU_SELECTED, Cmds::DataGrid_EditBlob);
                GetEventHandler()->ProcessEvent(cmdEvent);
                return;
            }
        }
    }
    event.Skip();
}

void DataGrid::autoSizeColumnsSampled(int maxSampleRows)
{
    const int numCols = GetNumberCols();
    const int numRows = GetNumberRows();
    if (numCols <= 0)
        return;

    if (maxSampleRows <= 0 || numRows <= maxSampleRows)
    {
        AutoSizeColumns(false);
        return;
    }

    DataGridTable* table = getDataGridTable();
    if (!table)
    {
        AutoSizeColumns(false);
        return;
    }

    // Collect a bounded set of sample rows: the first maxSampleRows rows
    // plus currently visible viewport rows (if scrolled past the initial window).
    int firstVisibleRow = -1;
    int lastVisibleRow = -1;
    if (wxWindow* gridWin = GetGridWindow())
    {
        wxSize clientSize = gridWin->GetClientSize();
        if (clientSize.GetHeight() > 0)
        {
            int topY = 0;
            int bottomY = 0;
            CalcUnscrolledPosition(0, 0, nullptr, &topY);
            CalcUnscrolledPosition(0, clientSize.GetHeight() - 1, nullptr, &bottomY);
            firstVisibleRow = YToRow(topY, true);
            lastVisibleRow = YToRow(bottomY, true);
            if (firstVisibleRow < maxSampleRows)
                firstVisibleRow = maxSampleRows;
            if (lastVisibleRow >= numRows)
                lastVisibleRow = numRows - 1;
            if (lastVisibleRow - firstVisibleRow > maxSampleRows)
                lastVisibleRow = firstVisibleRow + maxSampleRows;
        }
    }

    const int minColWidth = std::max(GetColMinimalAcceptableWidth(), 24);
    const int maxColWidth = 400;
    const int cellPadding = 16;
    const int headerPadding = 24;

    wxClientDC dc(this);
    const wxFont labelFont = GetLabelFont();
    const wxFont cellFont = GetDefaultCellFont();

    auto measureTextWidth = [&](const wxString& text, int limit) -> int
    {
        if (text.empty())
            return 0;
        // Avoid measuring huge strings that will certainly exceed the cap.
        if (text.length() > 256 && text.Find('\n') == wxNOT_FOUND)
            return limit;

        int maxW = 0;
        size_t pos = 0;
        const size_t len = text.length();
        while (pos < len)
        {
            size_t nl = text.find('\n', pos);
            wxString line = (nl == wxString::npos)
                ? text.Mid(pos) : text.Mid(pos, nl - pos);
            if (line.length() > 256)
                return limit;
            wxCoord w = 0, h = 0;
            dc.GetTextExtent(line, &w, &h);
            if (w > maxW)
            {
                maxW = w;
                if (maxW >= limit)
                    return limit;
            }
            if (nl == wxString::npos)
                break;
            pos = nl + 1;
        }
        return maxW;
    };

    BeginBatch();
    for (int col = 0; col < numCols; ++col)
    {
        dc.SetFont(labelFont);
        int width = measureTextWidth(GetColLabelValue(col), maxColWidth)
            + headerPadding;

        if (width < maxColWidth)
        {
            dc.SetFont(cellFont);
            const int headEnd = std::min(numRows, maxSampleRows);
            for (int row = 0; row < headEnd && width < maxColWidth; ++row)
            {
                int cellW = measureTextWidth(table->GetValue(row, col),
                    maxColWidth - cellPadding) + cellPadding;
                if (cellW > width)
                    width = cellW;
            }
            if (firstVisibleRow >= maxSampleRows
                && lastVisibleRow >= firstVisibleRow
                && width < maxColWidth)
            {
                for (int row = firstVisibleRow;
                    row <= lastVisibleRow && width < maxColWidth; ++row)
                {
                    int cellW = measureTextWidth(table->GetValue(row, col),
                        maxColWidth - cellPadding) + cellPadding;
                    if (cellW > width)
                        width = cellW;
                }
            }
        }

        if (width < minColWidth)
            width = minColWidth;
        else if (width > maxColWidth)
            width = maxColWidth;

        SetColSize(col, width);
    }
    EndBatch();
}

void DataGrid::autofitRows()
{
    DataGridTable* table = getDataGridTable();
    if (!table)
        return;

    config().setValue("gridShowMultilineText", true);
    for (int i = 0; i < table->GetNumberCols(); i++)
    {
        if (!table->isNumericColumn(i))
        {
            wxGridCellAttr* ca = new wxGridCellAttr;
            ca->SetAlignment(wxALIGN_LEFT, wxALIGN_TOP);
            if (table->isReadonlyColumn(i) || table->isBlobColumn(i))
            {
                ca->SetReadOnly(true);
                ca->SetBackgroundColour(frlayoutconfig().getReadonlyColour());
            }
            ca->SetOverflow(false);
            ca->SetRenderer(new wxGridCellAutoWrapStringRenderer());
            if (!ca->IsReadOnly())
                ca->SetEditor(new wxGridCellAutoWrapStringEditor());
            SetColAttr(i, ca);
        }
    }
    AutoSizeRows(false);
    Refresh();
}

void DataGrid::OnGridLabelLeftClick(wxGridEvent& event)
{
    if (IsCellEditControlEnabled())
    {
        HideCellEditControl();
        SaveEditControlValue();
        DisableCellEditControl();
    }

    int col = event.GetCol();
    int row = event.GetRow();
    if (row == -1 && col >= 0)
    {
        DataGridTable* table = getDataGridTable();
        if (table)
        {
            table->toggleSortColumn(col);
            AdjustScrollbars();
            ForceRefresh();
        }
    }
    event.Skip();
}

void DataGrid::OnGridCellSelected(wxGridEvent& event)
{
    timerM.Start(500, wxTIMER_ONE_SHOT);
    event.Skip();
}

void DataGrid::OnGridRangeSelected(wxGridRangeSelectEvent& event)
{
    timerM.Start(500, wxTIMER_ONE_SHOT);
    event.Skip();
}

DEFINE_EVENT_TYPE(wxEVT_FRDG_SUM)
void DataGrid::OnTimer(wxTimerEvent& WXUNUSED(event))
{
    // calculate sum for all selected fields and show in status bar
    DataGridTable* table = getDataGridTable();
    if (!table || !calculateSumM)
        return;

    const int numCols = GetNumberCols();
    if (numCols <= 0 || GetNumberRows() <= 0)
        return;

    const GridSelectionHelper sel = buildGridSelection(this);
    if (sel.empty())
        return;

    std::vector<bool> numericCols(static_cast<size_t>(numCols), false);
    bool anyNumericCol = false;
    for (int j = 0; j < numCols; ++j)
    {
        if (table->isNumericColumn(j))
        {
            numericCols[static_cast<size_t>(j)] = true;
            anyNumericCol = true;
        }
    }
    if (!anyNumericCol)
        return;

    double sum = 0;
    bool any = false;
    bool alert = true;
    bool aborted = false;
    size_t visited = 0;
    wxStopWatch sw;

    sel.forEachSelectedRow([&](int i, const std::vector<std::pair<int, int>>& colIntervals)
    {
        for (const auto& interval : colIntervals)
        {
            for (int j = interval.first; j <= interval.second; ++j)
            {
                if (!numericCols[static_cast<size_t>(j)])
                    continue;
                double d;
                wxString val = table->getCellValue(i, j);
                if (val.ToDouble(&d))
                {
                    sum += d;
                    any = true;
                }
                if (alert && (++visited & 4095) == 0 && sw.Time() > 4000)
                {
                    AdvancedMessageDialogButtonsYesNoCancel amb(_("&Abort"),
                        _("&Disable for this grid"), _("&Continue"));
                    int res = showQuestionDialog(this,
                        _("Calculating the sum takes too long"),
                        _("FlameRobin automatically calculates the sum of selected numeric values. However, the current calculation seems to be taking too long. Would you like to abort it?"),
                        amb, config(), "DIALOG_DisableGridSum",
                        _("Do not ask this question again"));
                    if (res == wxNO)
                        calculateSumM = false;
                    if (res == wxYES || res == wxNO)
                    {
                        aborted = true;
                        return false;
                    }
                    alert = false;
                }
            }
        }
        return true;
    });

    if (aborted)
        return;

    if (any)
    {
        // used in frame to update status bar
        wxCommandEvent evt(wxEVT_FRDG_SUM, GetId());
        wxString ss = wxString::Format("Sum: %f", sum);
        // strip trailing zeroes
        ss.Truncate(1 + ss.find_last_not_of("0"));
        ss.Truncate(1 + ss.find_last_not_of("."));
        evt.SetString(ss);
        wxPostEvent(this, evt);
    }
}

void DataGrid::OnEditorCreated(wxGridEditorCreatedEvent& event)
{
    wxTextCtrl *editor = dynamic_cast<wxTextCtrl *>(event.GetControl());
    if (!editor)
        return;

    editor->Connect(wxEVT_KEY_DOWN,
        wxKeyEventHandler(DataGrid::OnEditorKeyDown),
        0, this);
}

void DataGrid::OnEditorKeyDown(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_DELETE || event.GetKeyCode() == WXK_BACK)
    {
        wxTextCtrl* editor = dynamic_cast<wxTextCtrl *>(
            event.GetEventObject());
        DataGridTable* table = getDataGridTable();
        if (editor && table && editor->GetValue().empty())
        {
            table->setNullFlag(true);
            editor->SetValue("[null]");
            editor->SetSelection(-1,-1);
            return; // prevent control from deleting [null]
        }
    }
    event.Skip();
}

void DataGrid::OnContextMenu(wxContextMenuEvent& event)
{
    if (IsCellEditControlEnabled())
    {
        event.Skip();
        return;
    }

    // this doesn't work properly when cell editor is active
    //  showPopMenu(event.GetPosition());
    showPopupMenu(ScreenToClient(::wxGetMousePosition()));
}

void DataGrid::OnGridCellRightClick(wxGridEvent& event)
{
    if (IsCellEditControlEnabled())
    {
        event.Skip();
        return;
    }
    showPopupMenu(event.GetPosition());
}

void DataGrid::OnGridLabelRightClick(wxGridEvent& WXUNUSED(event))
{
    showPopupMenu(ScreenToClient(::wxGetMousePosition()));
}

/*
void DataGrid::OnGridSelectCell(wxGridEvent& event)
{
    DataGridTable* table = getDataGridTable();
    if (table)
        table->saveEditorChanges(event.GetRow());
    event.Skip();
}*/

void DataGrid::OnFetchPollTimer(wxTimerEvent& WXUNUSED(event))
{
    DataGridTable* table = getDataGridTable();
    if (!table)
    {
        fetchPollTimerM.Stop();
        disableIdleFetch();
        return;
    }

    table->processPendingBatches();
    if (!table->isBackgroundFetching())
    {
        completeBackgroundFetchUI();
    }
    else
    {
        AdjustScrollbars();
    }
}

void DataGrid::OnBatchReady(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* table = getDataGridTable();
    if (table)
    {
        table->processPendingBatches();
        AdjustScrollbars();
    }
}

void DataGrid::OnFetchDone(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* table = getDataGridTable();
    if (table)
    {
        table->processPendingBatches();
        if (!table->isBackgroundFetching())
        {
            completeBackgroundFetchUI();
        }
        else
        {
            AdjustScrollbars();
        }
    }
}

void DataGrid::OnFilterDone(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* table = getDataGridTable();
    if (table && table->applyCompletedFilter())
    {
        if (config().get("gridShowMultilineText", false))
            AutoSizeRows(false);
        AdjustScrollbars();
    }
}

void DataGrid::updatePrefetchFromViewport()
{
    if (!IsShownOnScreen())
        return;

    DataGridTable* table = getDataGridTable();
    if (!table || !table->canFetchMoreRows() || table->getFetchAllRows())
        return;

    int numRows = GetNumberRows();
    if (numRows <= 0)
        return;

    wxWindow* gridWin = GetGridWindow();
    if (!gridWin)
        return;

    wxSize clientSize = gridWin->GetClientSize();
    if (clientSize.GetHeight() <= 0)
        return;

    int topUnscrolledY = 0;
    int bottomUnscrolledY = 0;
    CalcUnscrolledPosition(0, 0, nullptr, &topUnscrolledY);
    CalcUnscrolledPosition(0, clientSize.GetHeight() - 1, nullptr, &bottomUnscrolledY);

    int firstVisibleRow = YToRow(topUnscrolledY, true);
    int lastVisibleRow = YToRow(bottomUnscrolledY, true);
    if (lastVisibleRow < 0)
        return;

    table->updatePrefetchTargetForViewport(
        firstVisibleRow, lastVisibleRow, GetGridCursorRow());
}

void DataGrid::OnIdle(wxIdleEvent& event)
{
    DataGridTable* table = getDataGridTable();
    if (!table)
    {
        fetchPollTimerM.Stop();
        disableIdleFetch();
        return;
    }

    if (table->isBackgroundFetching())
    {
        table->processPendingBatches();
        AdjustScrollbars();
        return;
    }

    if (table->hasPendingBatches())
    {
        table->processPendingBatches();
        AdjustScrollbars();
    }

    if (!table->canFetchMoreRows())
    {
        if (fetchPollTimerM.IsRunning() || cursorToEndTrackerM.isPending())
            completeBackgroundFetchUI();
        else
            disableIdleFetch();
        return;
    }

    if (table->getFetchAllRows())
    {
        fetchAll();
        return;
    }

    updatePrefetchFromViewport();

    if (table->needsMoreRowsFetched())
    {
        table->fetch();
        if (table->needsMoreRowsFetched())
        {
            event.RequestMore();
        }
        else
        {
            if (GridCellFormats::get().showMultilineText())
                AutoSizeRows(false);
        }
        AdjustScrollbars();
    }
}

void DataGrid::OnKeyDown(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_SPACE)
    {
        if (event.GetModifiers() == wxMOD_CONTROL)
        {
            extendSelection(wxVERTICAL);
            return;
        }
        if (event.GetModifiers() == wxMOD_SHIFT)
        {
            extendSelection(wxHORIZONTAL);
            return;
        }
    }

    int keyCode = event.GetKeyCode();
    bool isHome = (keyCode == WXK_HOME || keyCode == WXK_NUMPAD_HOME);
    bool isEnd = (keyCode == WXK_END || keyCode == WXK_NUMPAD_END);

    if ((isHome || isEnd) && !event.ControlDown())
    {
        wxGridCellCoords c(GetGridCursorRow(),
            isEnd ? GetNumberCols() - 1 : 0);
        SetCurrentCell(c);
        MakeCellVisible(c);
        return;
    }

    if (isEnd && event.ControlDown())
    {
        DataGridTable* table = getDataGridTable();
        if (table && (table->canFetchMoreRows() || table->isBackgroundFetching()
            || table->hasPendingBatches()))
        {
            if (GetNumberRows() > 0 && GetNumberCols() > 0)
            {
                wxGridCellCoords curEnd(GetNumberRows() - 1, GetNumberCols() - 1);
                SetCurrentCell(curEnd);
                MakeCellVisible(curEnd);
            }
            cursorToEndTrackerM.requestMoveToEnd();
            fetchAll();
            return;
        }
    }

    event.Skip();
}

void DataGrid::OnMouseWheel(wxMouseEvent& event)
{
    int wheelrotation = event.GetWheelRotation();
    int x, y;
    GetViewStart(&x, &y);
    if (wheelrotation < 0)
        y += 5;
    else
        y -= 5;
    Scroll(x,y);
    AdjustScrollbars();
}

void DataGrid::OnScrollWin(wxScrollWinEvent& event)
{
    wxWakeUpIdle();
    event.Skip();
}

void DataGrid::OnThumbRelease(wxScrollWinEvent& event)
{
    wxIdleEvent dummy;
    OnIdle(dummy);
    event.Skip();
}

void DataGrid::setupStyles()
{
    if (DataGridTable* table = getDataGridTable())
        table->refreshStyleCache();

    SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
    SetForegroundColour(stylerManager().getDefaultStyle()->getfgColor());

    SetSelectionBackground(stylerManager().getStyleByName("Selected text colour")->getbgColor());
    //SetSelectionForeground(stylerManager().getDefaultStyle()->getfgColor());


    SetDefaultCellBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
    SetDefaultCellTextColour(stylerManager().getDefaultStyle()->getfgColor());

    SetCellHighlightColour(stylerManager().getDefaultStyle()->getfgColor());


    // Use the active theme's font. FRStyleManager::assignWordStyle (and
    // FRStyle::getFont) now lift theme font sizes below the system
    // default GUI font size up to that minimum, so themes like
    // DarkModeDefault that set fontSize="10" no longer produce
    // unreadable grid cells on Retina displays. Users with explicit
    // larger fonts in their theme still get exactly what they asked
    // for — the previous wxSYS_DEFAULT_GUI_FONT bypass was a
    // regression for that case.
    SetDefaultCellFont(stylerManager().getDefaultStyle()->getFont());
    SetLabelFont(stylerManager().getDefaultStyle()->getFont());

    updateRowHeights();
    ForceRefresh();
}
