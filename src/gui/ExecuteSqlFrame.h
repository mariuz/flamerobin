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

#ifndef EXECUTESQLFRAME_H
#define EXECUTESQLFRAME_H

#include <wx/wx.h>
#include <wx/filename.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/notebook.h>
#include <wx/splitter.h>
#include <wx/stc/stc.h>
#include <wx/treectrl.h>

#include "core/Observer.h"
#include "core/StringUtils.h"
#include "engine/db/ITransaction.h"
#include "controls/DataGridTable.h"
#include "gui/BaseFrame.h"
#include "gui/EditBlobDialog.h"
#include "gui/FindDialog.h"
#include "gui/StatsOutputCtrl.h"
#include "sql/SqlExecutionWorker.h"
#include "sql/SqlStatement.h"
#include "statementHistory.h"
#include <atomic>
#include <functional>
#include "map"
#include <thread>
#include <unordered_map>

class CommandManager;
class Database;
class DataGrid;
class ExecuteSqlFrame;

class CompletionPopup;

class SqlEditor: public SearchableEditor
{
private:
    // created when it is used for the first time, owned by this window
    CompletionPopup* completionPopupM;
    bool hasActiveHighlightsM = false;

    void setup();
public:
    SqlEditor(wxWindow *parent, wxWindowID id);
    void markText(int start, int end);
    void highlightText(int start, int end);
    void clearHighlights();
    void setChars(bool firebirdIdentifierOnly);
    void setKeywords(int odsMajor, int odsMinor);
    void setFont();
    void setupStyles();

    bool hasSelection();

    // shows the completion list, words are separated by spaces and the first
    // lenEntered characters of the word are already in the text
    void showCompletionList(int lenEntered, const wxString& words);
    bool isCompletionListActive();
    void cancelCompletionList();

    void OnContextMenu(wxContextMenuEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnKillFocus(wxFocusEvent& event);
    DECLARE_EVENT_TABLE()
};

class ExecuteSqlFrame: public BaseFrame, public Observer
{
public:
    ExecuteSqlFrame(wxWindow* parent, int id, wxString title, DatabasePtr db,
        const wxPoint& pos = wxDefaultPosition,
        const wxSize& size = wxDefaultSize,
        long style = wxDEFAULT_FRAME_STYLE);

    bool loadSqlFile(const wxString& filename);
    bool setSql(wxString sql);


    void executeAllStatements(bool autoExecute = false);

    virtual bool Show(bool show = TRUE);
    virtual void SetTitle(const wxString& title) override;
    virtual void Raise() override;
    virtual bool Destroy() override;
    virtual ~ExecuteSqlFrame();

    Database* getDatabase() const;

    // SQL editor as a tab of the main window (discussion #841)
    bool isEmbedded() const { return embeddedM; }
    wxMenuBar* getEmbeddedMenuBar() const { return embeddedM ? menuBarM : nullptr; }
    // Called by the main window when the tab is selected
    void activateEmbedded();
    // Give the keyboard to the SQL editor once the window or tab is shown
    void focusSqlEditorLater();
    // An editor that was opened as a tab can move to its own window and
    // back; the toolbar and the status bar are part of its contents
    void moveToSeparateWindow();
    void moveToMainWindow();
    // The editor whose tab contains the window, or nullptr
    static ExecuteSqlFrame* fromWindow(wxWindow* window);
private:
    bool embeddedM = false;
    bool embeddedShownM = false;
    bool canMoveToTabM = false;
    void OnMenuMoveToWindow(wxCommandEvent& event);
    void OnMenuResetWindowLayout(wxCommandEvent& event);

    void setupStyles();

    virtual bool doCanClose();
    virtual void doBeforeDestroy();

    // query parsing and execution
    void prepareAndExecute(bool prepareOnly = false, bool fetchAll = false);
    bool parseStatements(const wxString& statements, bool autoExecute = false,
        bool prepareOnly = false, int selectionOffset = 0, bool fetchAll = false);
    bool execute(wxString sql, const wxString& terminator,
        bool prepareOnly = false, bool fetchAll = false);

    std::vector<SqlStatement> executedStatementsM;
    std::map<std::string, wxString> parameterSaveList;
    std::map<std::string, wxString> parameterSaveListOptionNull;
    wxFileName filenameM;
    wxDateTime filenameModificationTimeM;

    void compareCounts(std::map<int, fr::CountInfo>& one, std::map<int, fr::CountInfo>& two);
    std::vector<StatsTableActivityItem> collectTableActivity(
        std::map<int, fr::CountInfo>& one, std::map<int, fr::CountInfo>& two);

    void showProperties(wxString objectName);

    typedef enum { ttNormal, ttSql, ttError } TextType;
    void log(wxString s, TextType type = ttNormal);     // write messages to textbox
    void clearLogBeforeExecution();
    void flushLogView(bool force = false); // repaint visible log + plan views before a blocking call (#747)
    LogFlushThrottler logFlushThrottlerM;

    int sessionStatsRunCounterM = 0;
    int currentRunStatementIndexM = 0;
    int currentRunStatementTotalM = 1;
    bool executionRunStartedM = false;
    bool statementStatsBlockOpenM = false;
    SessionStatsHistoryIndex statsHistoryIndexM;
    void forEachStatsCtrl(const std::function<void(StatsOutputCtrl*)>& fn);
    StatsOutputCtrl* getActiveStatsCtrl() const;
    void updateStatsHistoryTabVisibility();
    void syncStatsHistoryWithStatementHistory(
        StatementHistory::Position pos, const wxString& sql);
    void clearStatsHistoryNavigationHighlight();
    void OnStatsExpandAll(wxCommandEvent& event);
    void OnStatsCollapseAll(wxCommandEvent& event);
    void OnStatsHistoryExpandAll(wxCommandEvent& event);
    void OnStatsHistoryCollapseAll(wxCommandEvent& event);
    void OnStatsHistoryClear(wxCommandEvent& event);

    void splitScreen();
    Database* databaseM;
    DatabasePtr databasePtrM;

    StatementHistory::Position historyPositionM;
    wxString localBuffer;

    
    bool highlightWordText; //enable word highlight feature.
    bool highlightWordUnderCaret = true; // use word under caret if no text is selected?
    bool highlightWordTextMatchCase = false; //use sensitive search?
    bool inHighlightUpdateM = false; // reentrancy guard for OnSqlEditUpdateUI
    wxString pendingHighlightWordM;
    wxString lastHighlightedWordM;
    int lastHighlightRangeStartM = -1;
    int lastHighlightRangeEndM = -1;
    bool inParseStatementsM = false; // reentrancy guard for parseStatements yields
    PersistentSqlWorker executionWorkerM;
    std::unordered_map<int, wxString> relationNameCacheM;
    std::atomic<bool> cancelExecutionM{false};
    bool isExecutingM = false;
    bool bgFetchUiActiveM = false;
    bool bgFetchCancelledM = false;
    wxString statusBeforeBgFetchM;
    bool isGridBackgroundFetching() const;
    bool closeRequestedM = false;
    SqlWorkerResult runOnWorkerThread(const std::function<void()>& task);
    void cancelExecution();
    bool abortRequestedM = false;
    void recoverAfterCancel();
    bool autoCommitM;
    bool inTransactionM;
    fr::ITransactionPtr transactionM;
    fr::IStatementPtr statementM;
    bool isTransactionStarted();
    fr::TransactionIsolationLevel transactionIsolationLevelM;
    fr::TransactionLockResolution transactionLockResolutionM;
    fr::TransactionAccessMode transactionAccessModeM;
    bool showStatisticsM;
    bool showProfilerM;
    void inTransaction(bool started);       // changes controls (enable/disable)
    bool commitTransaction();
    bool rollbackTransaction();

    void toggleBlockComment();
    void highlightOccurrences(const wxString& word);
    void autoComplete(bool force);
    void autoCompleteColumns(int pos, int len = 0);
    void OnSqlEditUpdateUI(wxStyledTextEvent& event);
    void OnSqlEditCharAdded(wxStyledTextEvent& event);      // autocomplete stuff
    void OnSqlEditChanged(wxStyledTextEvent& event);        // update title
    void OnSqlEditStartDrag(wxStyledTextEvent& event);      // enable click&remove selection
    wxString keywordsM;     // text used for autocomplete
    std::vector<wxString> sortedKeywordsM; // pre-sorted deduplicated autocomplete words
    void setKeywords();
    void buildMainMenu(CommandManager& cm);
    void buildToolbar(CommandManager& cm);

    bool doUpdateFocusedControlM = false;
    enum ViewMode { vmNotebook, vmEditor, vmLogCtrl, vmGrid, vmGridEditor };
    ViewMode viewModeM;
    void setViewMode(ViewMode mode);
    void setViewMode(bool splitView, ViewMode mode);
    void updateViewMode();

    bool updateEditorCaretPosM;
    bool updateFrameTitleM;
    void updateFrameTitle();

    bool profilerCheckedM;
    bool profilerAvailableM;

    // blob-editor, filter-debounce, and highlight-debounce timers
    enum {
        TIMER_ID_UPDATE_BLOB = 1,
        TIMER_ID_FILTER_DEBOUNCE = 2,
        TIMER_ID_HIGHLIGHT_DEBOUNCE = 3
    };
    wxTimer timerBlobEditorM;
    wxTimer timerFilterDebounceM;
    wxTimer timerHighlightDebounceM;
    // blob-editor dialog
    EditBlobDialog* editBlobDlgM;
    // blob-editor event
    void OnBlobEditorUpdate(wxTimerEvent& event);
    void OnHighlightDebounceTimer(wxTimerEvent& event);
    // blob-editor function to update blob-editor value
    void closeBlobEditor(bool saveBlobValue);
    void updateBlobEditor();

    // events
    void OnActivate(wxActivateEvent& event);
    void OnChildFocus(wxChildFocusEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnGridCellChange(wxGridEvent& event);
    void OnGridInvalidateAttributeCache(wxCommandEvent& event);
    void OnGridRowCountChanged(wxCommandEvent& event);
    void OnGridStatementExecuted(wxCommandEvent& event);
    void OnGridSum(wxCommandEvent& event);
    void OnGridLabelLeftDClick(wxGridEvent& event);
    void OnSplitterUnsplit(wxSplitterEvent& event);
    void OnIdle(wxIdleEvent& event);

    // menu events
    void OnMenuNew(wxCommandEvent& event);
    void OnMenuOpen(wxCommandEvent& event);
    void OnMenuSaveOrSaveAs(wxCommandEvent& event);
    void OnMenuClose(wxCommandEvent& event);

    void OnMenuUndo(wxCommandEvent& event);
    void OnMenuUpdateUndo(wxUpdateUIEvent& event);
    void OnMenuRedo(wxCommandEvent& event);
    void OnMenuUpdateRedo(wxUpdateUIEvent& event);
    void OnMenuCut(wxCommandEvent& event);
    void OnMenuUpdateCut(wxUpdateUIEvent& event);
    void OnMenuCopy(wxCommandEvent& event);
    void OnMenuCopyWithHeader(wxCommandEvent& event);
    void OnMenuUpdateCopy(wxUpdateUIEvent& event);
    void OnMenuPaste(wxCommandEvent& event);
    void OnMenuUpdatePaste(wxUpdateUIEvent& event);
    void OnMenuDelete(wxCommandEvent& event);
    void OnMenuUpdateDelete(wxUpdateUIEvent& event);
    void OnMenuSelectAll(wxCommandEvent& event);
    void OnMenuReplace(wxCommandEvent& event);

    void OnMenuSelectView(wxCommandEvent& event);
    void OnMenuUpdateSelectView(wxUpdateUIEvent& event);
    void OnMenuSplitView(wxCommandEvent& event);
    void OnMenuUpdateSplitView(wxUpdateUIEvent& event);
    void OnMenuToggleWrap(wxCommandEvent& event);

    void OnMenuHistoryNext(wxCommandEvent& event);
    void OnMenuUpdateHistoryNext(wxUpdateUIEvent& event);
    void OnMenuHistoryPrev(wxCommandEvent& event);
    void OnMenuUpdateHistoryPrev(wxUpdateUIEvent& event);
    void OnMenuHistorySearch(wxCommandEvent& event);

    void OnMenuExecute(wxCommandEvent& event);
    void OnMenuExecuteAndFetchAll(wxCommandEvent& event);
    void OnMenuCancel(wxCommandEvent& event);
    void OnMenuUpdateCancel(wxUpdateUIEvent& event);
    void OnMenuShowPlan(wxCommandEvent& event);
    void OnMenuExplain(wxCommandEvent& event);
    void OnMenuBatchImport(wxCommandEvent& event);
    void OnMenuShowStatistics(wxCommandEvent& event);
    void OnMenuUpdateShowStatistics(wxUpdateUIEvent& event);
    void OnMenuShowProfiler(wxCommandEvent& event);
    void OnMenuUpdateShowProfiler(wxUpdateUIEvent& event);
    void OnMenuExecuteSelection(wxCommandEvent& event);
    void OnMenuExecuteFromCursor(wxCommandEvent& event);
    void OnMenuFormatSql(wxCommandEvent& event);

    void OnMenuCommit(wxCommandEvent& event);
    void OnMenuRollback(wxCommandEvent& event);
    void OnMenuReconnect(wxCommandEvent& event);
    void OnMenuUpdateReconnect(wxUpdateUIEvent& event);
    void OnMenuUpdateWhenInTransaction(wxUpdateUIEvent& event);
    void OnMenuUpdateWhenExecutePossible(wxUpdateUIEvent& event);
    void OnMenuTransactionIsolationLevel(wxCommandEvent& event);
    void OnMenuUpdateTransactionIsolationLevel(wxUpdateUIEvent& event);
    void OnMenuTransactionLockResolution(wxCommandEvent& event);
    void OnMenuUpdateTransactionLockResolution(wxUpdateUIEvent& event);
    void OnMenuTransactionReadOnly(wxCommandEvent& event);
    void OnMenuUpdateTransactionReadOnly(wxUpdateUIEvent& event);

    void OnMenuGridInsertRow(wxCommandEvent& event);
    void OnMenuUpdateGridInsertRow(wxUpdateUIEvent& event);
    void OnMenuGridDeleteRow(wxCommandEvent& event);
    void OnMenuUpdateGridDeleteRow(wxUpdateUIEvent& event);
    void OnMenuGridSetFieldToNULL(wxCommandEvent& WXUNUSED(event));
    void OnMenuGridEditBlob(wxCommandEvent& event);
    void OnMenuGridImportBlob(wxCommandEvent& event);
    void OnMenuGridExportBlob(wxCommandEvent& event);
    void OnMenuUpdateGridCellIsBlob(wxUpdateUIEvent& event);
    void OnMenuGridCopyAsInList(wxCommandEvent& event);
    void OnMenuGridCopyAsInsert(wxCommandEvent& event);
    void OnMenuGridCopyAsUpdate(wxCommandEvent& event);
    void OnMenuGridCopyAsUpdateInsert(wxCommandEvent& event);
    void OnMenuGridSaveAsHtml(wxCommandEvent& event);
    void OnMenuGridSaveAsCsv(wxCommandEvent& event);
    void OnMenuGridSaveAsTsv(wxCommandEvent& event);
    void OnMenuGridSaveAsJson(wxCommandEvent& event);
    void OnMenuGridSaveAsXml(wxCommandEvent& event);
    void OnMenuGridSaveAsExcel(wxCommandEvent& event);
    void OnMenuGridSaveAsMarkdown(wxCommandEvent& event);
    void OnMenuGridExportData(wxCommandEvent& event);
    void OnMenuGridFetchAll(wxCommandEvent& event);
    void OnMenuGridCancelFetchAll(wxCommandEvent& event);
    void OnMenuGridAutofitColumns(wxCommandEvent& event);
    void OnMenuGridAutofitRows(wxCommandEvent& event);
    void OnMenuUpdateGridHasSelection(wxUpdateUIEvent& event);
    void OnMenuUpdateGridHasData(wxUpdateUIEvent& event);
    void OnMenuUpdateGridFetchAll(wxUpdateUIEvent& event);
    void OnMenuUpdateGridCancelFetchAll(wxUpdateUIEvent& event);
    void OnMenuUpdateGridCanSetFieldToNULL(wxUpdateUIEvent& event);

    void OnMenuFindSelectedObject(wxCommandEvent& event);

    void OnFilterTextChange(wxCommandEvent& event);
    void OnFilterTextEnter(wxCommandEvent& event);
    void OnFilterDebounceTimer(wxTimerEvent& event);
    void OnFilterClearClick(wxCommandEvent& event);
    void triggerGridFilterNow();
    void updateFilterCountLabel();

    void set_properties();
    void do_layout();

private:
    // observer stuff
    virtual void subjectRemoved(Subject* subject);
    virtual void update(Subject* subject);

protected:
    enum {
        ID_grid_data = 101,
        ID_stc_sql,
        ID_text_ctrl_filter,
        ID_button_clear_filter,
        ID_choice_connection_switcher
    };

    bool closeWhenTransactionDoneM;
    bool loadingM;
    int sashPositionM;

    wxPanel* panel_contents;
    wxPanel* panel_env_banner;
    wxStaticText* label_env_banner;
    void updateEnvironmentBanner();
    void updateTabEnvironment();
    void setStatusBarWidths();
    void updateConnectionStatus();
    void updateSecurityStatus();
    wxString wireCryptStatusM;

    wxChoice* choice_connection_switcher;
    std::vector<DatabasePtr> availableDatabasesM;
    void populateConnectionSwitcher();
    void OnConnectionSwitcherSelect(wxCommandEvent& event);

    wxSplitterWindow* splitter_window_1;
    SqlEditor* styled_text_ctrl_sql;
    wxNotebook* notebook_1;
    wxPanel* notebook_pane_1;
    wxPanel* notebook_pane_2;
    wxTextCtrl* text_ctrl_filter;
    wxStaticText* label_filter_count;
    wxButton* button_clear_filter;
    wxPanel* notebook_pane_3;
    void updateProfilerTabVisibility();
    wxPanel* notebook_pane_plan;
    wxTreeCtrl* tree_query_plan;
    void updateQueryPlanTree(const wxString& planText);
    DataGrid* grid_data;
    DataGrid* grid_profiler_psql;
    DataGrid* grid_profiler_rs;
    StatsOutputCtrl* styled_text_ctrl_stats;
    wxPanel* notebook_pane_stats_history = nullptr;
    StatsOutputCtrl* styled_text_ctrl_stats_history = nullptr;
    wxStaticText* label_stats_history_status = nullptr;

    wxStatusBar* statusbar_1;
    wxButton* button_status_cancel = nullptr;
    void positionStatusBarCancelButton();
    void OnStatusBarSize(wxSizeEvent& event);

    wxMenuBar* menuBarM;
    wxToolBar* toolBarM;

    virtual const wxString getName() const;
    virtual const wxString getStorageName() const;
    virtual void doReadConfigSettings(const wxString& prefix);
    virtual void doWriteConfigSettings(const wxString& prefix) const;
    virtual const wxRect getDefaultRect() const;

    DECLARE_EVENT_TABLE()
};

#endif // EXECUTESQLFRAME_H
