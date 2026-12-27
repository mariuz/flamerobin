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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/clipbrd.h>
#include <wx/dir.h>
#include <wx/display.h>
#include <wx/dnd.h>
#include <wx/arrstr.h>
#include <wx/weakref.h>

#include "config/Config.h"
#include "config/DatabaseConfig.h"
#include "core/ArtProvider.h"
#include "core/CodeTemplateProcessor.h"
#include "core/FRError.h"
#include "core/Subject.h"
#include "core/URIProcessor.h"
#include "engine/db/DatabaseBackend.h"
#include "engine/BenchmarkResults.h"
#include "engine/db/DatabaseFactory.h"
#include "frutils.h"
#include "gui/AboutBox.h"
#include "gui/AdvancedMessageDialog.h"
#include "gui/AdvancedSearchFrame.h"
#include "gui/BackupFrame.h"
#include "gui/BackupSchedulerDialog.h"
#include "gui/BenchmarkDialog.h"
#include "gui/CommandIds.h"
#include "gui/ContextMenuMetadataItemVisitor.h"
#include "gui/controls/DBHTreeControl.h"
#include "gui/DataExportDialog.h"
#include "gui/DataGeneratorFrame.h"
#include "gui/DataImportDialog.h"
#include "gui/DatabaseRegistrationDialog.h"
#include "gui/EnvironmentMarker.h"
#include "gui/EventWatcherFrame.h"
#include "gui/ExecuteSql.h"
#include "gui/EmbeddedContents.h"
#include "gui/ExecuteSqlFrame.h"
#include "gui/IsqlLauncher.h"
#include "gui/MainFrame.h"
#include "MasterPassword.h"
#include "gui/SchemaCompareDialog.h"
#include "gui/SessionMonitorFrame.h"
#include "gui/DatabaseMaintenanceDialog.h"
#include "gui/VectorInstallerWizard.h"
#include "gui/ExecuteRoutineDialog.h"
#include "metadata/RoutineHelper.h"
#include "gui/MaintenanceFrame.h"
#include "gui/MetadataItemPropertiesFrame.h"
#include "gui/PreferencesDialog.h"
#include "gui/ProgressDialog.h"
#include "gui/ReplicationStatusFrame.h"
#include "gui/RestoreFrame.h"
#include "gui/SchemaVisualizationFrame.h"
#include "gui/ServerRegistrationDialog.h"
#include "gui/CreateDockerFirebirdDialog.h"
#include "gui/SimpleHtmlFrame.h"
#include "gui/ShutdownFrame.h"
#include "gui/StartupFrame.h"
#include "gui/SystemPrivilegeMatrixDialog.h"
#include "gui/TreeActivateAction.h"
#include "gui/UpdateChecker.h"
#include "main.h"
#include <set>
#include "metadata/column.h"
#include "metadata/constraints.h"
#include "metadata/CreateDDLVisitor.h"
#include "metadata/domain.h"
#include "metadata/generator.h"
#include "metadata/function.h"
#include "metadata/MetadataItemCreateStatementVisitor.h"
#include "metadata/MetadataTemplateManager.h"
#include "metadata/package.h"
#include "metadata/parameter.h"
#include "metadata/procedure.h"
#include "metadata/root.h"
#include "metadata/server.h"
#include "metadata/table.h"
#include "metadata/trigger.h"
#include "metadata/view.h"
#include "metadata/User.h"


bool checkValidDatabase(DatabasePtr database)
{
    if (database)
        return true;
    wxMessageBox(_("Operation can not be performed - no database assigned"),
        _("Internal Error"), wxOK | wxICON_ERROR);
    return false;
}

bool checkValidServer(ServerPtr server)
{
    if (server)
        return true;
    wxMessageBox(_("Operation can not be performed - no server assigned"),
        _("Internal Error"), wxOK | wxICON_ERROR);
    return false;
}

DatabasePtr getDatabase(MetadataItem* mi)
{
    if (mi)
        return mi->getDatabase();
    return DatabasePtr();
}

ServerPtr getServer(MetadataItem* mi)
{
    if (mi)
    {
        if (Server* s = dynamic_cast<Server*>(mi))
            return s->shared_from_this();
        if (DatabasePtr db = mi->getDatabase())
            return db->getServer();
    }
    return ServerPtr();
}

//! helper class to enable drag and drop of database files to the tree ctrl
#if wxUSE_DRAG_AND_DROP
class DnDDatabaseFile : public wxFileDropTarget
{
private:
    MainFrame* frameM;
public:
    DnDDatabaseFile(MainFrame* frame) { frameM = frame; }
    virtual bool OnDropFiles(wxCoord, wxCoord, const wxArrayString& filenames)
    {
        for (size_t i = 0; i < filenames.GetCount(); i++)
            frameM->openUnregisteredDatabase(filenames[i]);
        return true;
    }
};
#endif

MainFrame::MainFrame(wxWindow* parent, int id, const wxString& title,
        const wxPoint& pos, const wxSize& size, long style)
    : BaseFrame(parent, id, title, pos, size, style, "FlameRobin_main"),
        rootM(new Root()), benchmarkResultsM(new fr::BenchmarkResultStore()),
        databaseMenuFixedItemsM(0)
{
    wxArtProvider::Push(new ArtProvider);
    // 0: separate windows, 1: SQL editors as tabs, 2: dockable panes
    int windowLayout = 0;
    if (!config().getValue("WindowLayout", windowLayout))
        windowLayout = config().get("SQLEditorsAsTabs", false) ? 1 : 0;
    sqlTabsM = windowLayout >= 1;
    dockableM = windowLayout >= 2;

    mainPanelM = new wxPanel(this);
    treeMainM = new DBHTreeControl(mainPanelM, wxDefaultPosition,
        wxDefaultSize,
#if defined __WXGTK20__ || defined __WXMAC__
        wxTR_NO_LINES |
#endif
        wxTR_HAS_BUTTONS | wxBORDER_THEME);

    wxArrayString choices;  // load from config?

    searchPanelM = new wxPanel(mainPanelM, -1, wxDefaultPosition, wxDefaultSize,
        wxTAB_TRAVERSAL | wxBORDER_THEME);
    long comboStyle =  wxCB_DROPDOWN | wxTE_PROCESS_ENTER;
#ifndef __WXMAC__ 
    // Not supported on OSX/Cocoa presently 
    comboStyle |= wxCB_SORT;
#endif 
    searchBoxM = new wxComboBox(searchPanelM, ID_search_box, wxEmptyString,
        wxDefaultPosition, wxDefaultSize, choices, comboStyle);
    timerSearchDebounceM.SetOwner(this, ID_timer_search_debounce);
    button_prev = new wxBitmapButton(searchPanelM, ID_button_prev,
        wxArtProvider::GetBitmapBundle(wxART_GO_BACK, wxART_BUTTON));
    button_next = new wxBitmapButton(searchPanelM, ID_button_next,
        wxArtProvider::GetBitmapBundle(wxART_GO_FORWARD, wxART_BUTTON));
    button_advanced = new wxBitmapButton(searchPanelM, ID_button_advanced,
        wxArtProvider::GetBitmapBundle(wxART_FIND, wxART_BUTTON));
    button_advanced->SetToolTip(_("Advanced metadata search"));
    button_prev->SetToolTip(_("Previous match"));
    button_next->SetToolTip(_("Next match"));

    buildMainMenu();
    SetStatusBarPane(-1);   // disable automatic fill
    set_properties();
    do_layout();
    treeMainM->SetFocus();
#if wxUSE_DRAG_AND_DROP
    treeMainM->SetDropTarget(new DnDDatabaseFile(this));
#endif
    if (!config().get("showSearchBar", true))
    {
        searchPanelSizerM->Show(searchPanelM, false, true);    // recursive
        searchPanelSizerM->Layout();
    }

    bool autoUpdate = false;
    if (config().getValue("checkForUpdates", autoUpdate) && autoUpdate)
    {
        UpdateChecker::check(this, true);
    }
}

void MainFrame::buildMainMenu()
{
    menuBarM = new wxMenuBar();

    databaseMenuM = new wxMenu();
    databaseMenuM->Append(Cmds::Menu_RegisterDatabase, _("R&egister existing database..."));
    databaseMenuM->Append(Cmds::Menu_CreateDatabase, _("Create &new database..."));
    databaseMenuM->Append(Cmds::Menu_RestoreIntoNew, _("Restore bac&kup into new database..."));
    // the benchmark needs no registered database
    databaseMenuM->Append(Cmds::Menu_BenchmarkTest, _("Performance &Benchmark && Diagnosis..."));
    databaseMenuM->AppendSeparator();
    // the items above stay, OnMainMenuOpen() rebuilds the ones below
    databaseMenuFixedItemsM = databaseMenuM->GetMenuItemCount();
    menuBarM->Append(databaseMenuM, _("&Database"));

#ifdef __WXMAC__
    wxMenu* editMenu = new wxMenu();
    editMenu->Append(wxID_CUT, _("Cu&t"));
    editMenu->Append(wxID_COPY, _("&Copy"));
    editMenu->Append(wxID_PASTE, _("&Paste"));
    editMenu->Append(wxID_CLEAR, _("&Delete"));
    menuBarM->Append(editMenu, _("&Edit"));
#endif

    wxMenu* viewMenu = new wxMenu();
    viewMenu->AppendCheckItem(Cmds::Menu_ToggleStatusBar, _("&Status bar"));
    viewMenu->AppendCheckItem(Cmds::Menu_ToggleSearchBar, _("S&earch bar"));
    viewMenu->AppendSeparator();
    viewMenu->AppendCheckItem(Cmds::Menu_ToggleHideServers,
        _("Hide servers &without connected databases"));
    viewMenu->AppendCheckItem(Cmds::Menu_ToggleHideDatabases,
        _("&Hide disconnected databases"));
    viewMenu->AppendSeparator();
    viewMenu->Append(Cmds::Menu_ClearMasterPassword, _("Clear cached &master password"));
    viewMenu->AppendSeparator();
    if (dockableM)
    {
        viewMenu->Append(Cmds::Menu_ResetWindowLayout,
            _("Reset &window layout"));
        viewMenu->AppendSeparator();
    }
    viewMenu->Append(wxID_PREFERENCES, _("P&references..."));
    menuBarM->Append(viewMenu, _("&View"));
//    frameManager().setWindowMenu(viewMenu);

    wxMenu* serverMenu = new wxMenu();
    serverMenu->Append(Cmds::Menu_RegisterServer, _("&Register server..."));
    serverMenu->Append(Cmds::Menu_UnRegisterServer, _("&Unregister server"));
    serverMenu->Append(Cmds::Menu_ServerProperties, _("Server registration &info"));
    serverMenu->AppendSeparator();
    serverMenu->Append(Cmds::Menu_GetServerVersion, _("Retrieve server &version"));
    serverMenu->Append(Cmds::Menu_ManageUsers, _("&Manage users"));
    menuBarM->Append(serverMenu, _("&Server"));


    objectMenuM = new wxMenu();
    wxMenu* newMenu = new wxMenu();
    newMenu->Append(Cmds::Menu_CreateCollation, _("&Collation"));
    newMenu->Append(Cmds::Menu_CreateDBTrigger, _("D&B Trigger"));
    newMenu->Append(Cmds::Menu_CreateDDLTrigger, _("DD&L Trigger"));
    newMenu->Append(Cmds::Menu_CreateDMLTrigger, _("DML Tr&igger"));
    newMenu->Append(Cmds::Menu_CreateDomain, _("&Domain"));
    newMenu->Append(Cmds::Menu_CreateException, _("&Exception"));
    newMenu->Append(Cmds::Menu_CreateFunction, _("&Function"));
    newMenu->Append(Cmds::Menu_CreateGenerator, _("&Sequence"));
    newMenu->Append(Cmds::Menu_CreateGTTTable, _("Global &Temporary"));
    newMenu->Append(Cmds::Menu_CreateIndex, _("&Index"));
    newMenu->Append(Cmds::Menu_CreatePackage, _("P&ackage"));
    newMenu->Append(Cmds::Menu_CreateProcedure, _("&Procedure"));
    newMenu->Append(Cmds::Menu_CreateRole, _("&Role"));
    newMenu->Append(Cmds::Menu_CreateTable, _("&Table"));
    newMenu->Append(Cmds::Menu_CreateUDF, _("&UDF"));
    newMenu->Append(Cmds::Menu_CreateUser, _("U&ser"));
    newMenu->Append(Cmds::Menu_CreateView, _("&View"));
    // removed accelerator from "New", any of them potentially conflicts
    // with one of the commands in the object menu
    objectMenuM->Append(Cmds::Menu_NewObject, _("New"), newMenu);
    menuBarM->Append(objectMenuM, _("&Object"));

    wxMenu* helpMenu = new wxMenu();
    helpMenu->Append(Cmds::Menu_Manual, _("&Manual"));
    helpMenu->Append(Cmds::Menu_RelNotes, _("&What's new"));
    helpMenu->Append(Cmds::Menu_License, _("&License"));
    helpMenu->AppendSeparator();
    helpMenu->Append(Cmds::Menu_URLHomePage, _("FlameRobin &home page"));
    helpMenu->Append(Cmds::Menu_URLProjectPage, _("Github &project page"));
    helpMenu->Append(Cmds::Menu_URLFeatureRequest, _("Github &feature requests"));
    helpMenu->Append(Cmds::Menu_URLBugReport, _("Github &bug reports"));
    helpMenu->Append(Cmds::Menu_URLMcpGuide, _("AI && MCP &integration guide"));
    helpMenu->Append(Cmds::Menu_CheckForUpdates, _("&Check for updates..."));
#ifndef __WXMAC__
    helpMenu->AppendSeparator();
#endif
    helpMenu->Append(wxID_ABOUT, _("&About"));
    menuBarM->Append(helpMenu, _("&Help"));
    SetMenuBar(menuBarM);

    // update checkboxes without triggering redundant disk writes on startup
    if (config().get("HideDisconnectedServers", false))
        config().setValue("HideDisconnectedServers", false);
    if (config().get("HideDisconnectedDatabases", false))
        config().setValue("HideDisconnectedDatabases", false);
    if (config().get("showStatusBar", true))
    {
        CreateStatusBar();
        viewMenu->Check(Cmds::Menu_ToggleStatusBar, true);
        GetStatusBar()->SetStatusText(_("[No database selected]"));
    }
    if (config().get("showSearchBar", true))
        viewMenu->Check(Cmds::Menu_ToggleSearchBar, true);
}

void MainFrame::showDocsHtmlFile(const wxString& fileName)
{
    wxFileName fullFileName(config().getDocsPath(), fileName);
    showHtmlFile(this, fullFileName);
}

void MainFrame::showUrl(const wxString& url)
{
    if (!wxLaunchDefaultBrowser(url))
        wxLogError(_T("Failed to open URL \"%s\""), url.c_str());
}

void MainFrame::set_properties()
{
    SetTitle(_("FlameRobin Database Admin"));

    if (!rootM->load())
    {
        wxString confile = config().getDBHFileName();
        if (confile.Length() > 20)
            confile = "\n" + confile + "\n";  // break into several lines if path is long
        else
            confile = " " + confile + " ";
        wxString msg;
        msg.Printf(_("The configuration file:%sdoes not exist or can not be opened.\n\nThis is normal for first time users.\n\nYou may now register new servers and databases."),
            confile.c_str());
        wxMessageBox(msg, _("Configuration file not found"), wxOK|wxICON_INFORMATION);

        ServerPtr s(new Server());
        s->setName_("Localhost");
        s->setHostname("localhost");
        rootM->addServer(s);
        rootM->save();
    }
    wxTreeItemId rootNode = treeMainM->addRootNode(rootM.get());
    treeMainM->Expand(rootNode);

    // make the first server active
    wxTreeItemIdValue cookie;
    wxTreeItemId firstServer = treeMainM->GetFirstChild(rootNode, cookie);
    if (firstServer.IsOk())
    {
        treeMainM->SelectItem(firstServer);
    }

    SetIcon(wxArtProvider::GetIcon(ART_FlameRobin, wxART_FRAME_ICON));
}

void MainFrame::do_layout()
{
    wxSizer* sizerCB = new wxBoxSizer(wxVERTICAL);
    sizerCB->AddStretchSpacer(1);
    sizerCB->Add(searchBoxM, 0, wxEXPAND);
    sizerCB->AddStretchSpacer(1);

    wxSizer* sizerSearch = new wxBoxSizer(wxHORIZONTAL);
    sizerSearch->Add(sizerCB, 1, wxEXPAND);
    sizerSearch->Add(button_prev);
    sizerSearch->Add(button_next);
    sizerSearch->Add(button_advanced);
    searchPanelM->SetSizer(sizerSearch);

    searchPanelSizerM = new wxBoxSizer(wxVERTICAL);
    searchPanelSizerM->Add(treeMainM, 1, wxEXPAND);
    searchPanelSizerM->Add(searchPanelM, 0, wxEXPAND);
    mainPanelM->SetSizer(searchPanelSizerM);

    if (sqlTabsM)
    {
        // the tree on the left, SQL editors as tabs (discussion #841)
        sqlTabsNotebookM = new wxAuiNotebook(this, wxID_ANY,
            wxDefaultPosition, wxDefaultSize,
            wxAUI_NB_DEFAULT_STYLE | wxAUI_NB_WINDOWLIST_BUTTON
            | wxAUI_NB_CLOSE_ON_ALL_TABS | wxNO_BORDER);
        sqlTabsNotebookM->Bind(wxEVT_AUINOTEBOOK_PAGE_CLOSE,
            &MainFrame::OnSqlTabClose, this);
        sqlTabsNotebookM->Bind(wxEVT_AUINOTEBOOK_PAGE_CHANGED,
            &MainFrame::OnSqlTabChanged, this);
        sqlTabsNotebookM->Bind(wxEVT_AUINOTEBOOK_TAB_RIGHT_UP,
            &MainFrame::OnSqlTabRightUp, this);
        Bind(wxEVT_CHILD_FOCUS, &MainFrame::OnChildFocusChanged, this);
        // a floating tree has its own top-level frame, where propagation stops
        mainPanelM->Bind(wxEVT_CHILD_FOCUS,
            &MainFrame::OnChildFocusChanged, this);
        Bind(wxEVT_ACTIVATE, &MainFrame::OnActivateMain, this);

        auiManagerM.SetManagedWindow(this);
        // wxAUI sizes a dock by the minimum size of its panes, so start
        // with the wanted width as minimum and lower it afterwards
        const wxSize treeSize(FromDIP(wxSize(280, 300)));
        // the tree can't be closed: with the focus in an SQL editor the
        // menu bar is the editor's, so it couldn't be shown again. With
        // dockable panes it can be moved to any side or floated.
        auiManagerM.AddPane(mainPanelM, wxAuiPaneInfo().Name("tree")
            .Caption(_("Databases")).Left().Layer(1).BestSize(treeSize)
            .MinSize(treeSize).CloseButton(false)
            .Floatable(dockableM).Movable(dockableM)
            .FloatingSize(FromDIP(wxSize(300, 500))));
        auiManagerM.AddPane(sqlTabsNotebookM, wxAuiPaneInfo().Name("editors")
            .CenterPane().PaneBorder(false));
        auiManagerM.Update();
        auiManagerM.GetPane("tree").MinSize(FromDIP(wxSize(120, 100)));
        auiManagerM.Update();
        if (dockableM)
        {
            defaultPerspectiveM = auiManagerM.SavePerspective();
            Bind(wxEVT_AUI_PANE_CLOSE, &MainFrame::OnPaneClose, this);
        }
        return;
    }

    wxBoxSizer* sizerAll = new wxBoxSizer(wxVERTICAL);
    sizerAll->Add(mainPanelM, 1, wxEXPAND, 0);
    SetAutoLayout(true);
    SetSizer(sizerAll);
    Layout();
}

bool MainFrame::showsSqlEditorsAsTabs() const
{
    return sqlTabsNotebookM != nullptr;
}

void MainFrame::addSqlEditor(ExecuteSqlFrame* editor, wxWindow* contents)
{
    if (!sqlTabsNotebookM)
        return;
    contents->Reparent(sqlTabsNotebookM);
    sqlTabsNotebookM->AddPage(contents, editor->GetTitle(), true);
    // give the tab its size now: some callers execute statements right
    // away, and the split between editor and results depends on the size
    sqlTabsNotebookM->SendSizeEvent();
    contents->Layout();
    useMenuBarOf(editor);
}

void MainFrame::removeSqlEditor(ExecuteSqlFrame* editor, wxWindow* contents)
{
    if (menuEditorM == editor)
        useMenuBarOf(nullptr);
    if (!sqlTabsNotebookM)
        return;
    int page = sqlTabsNotebookM->GetPageIndex(contents);
    if (page != wxNOT_FOUND)
        sqlTabsNotebookM->RemovePage(page);
    // the editor of the tab that is selected now
    if (ExecuteSqlFrame* selected = getSelectedSqlEditor())
    {
        if (selected != editor && sqlTabsNotebookM->IsDescendant(FindFocus()))
            useMenuBarOf(selected);
    }
}

void MainFrame::selectSqlEditor(wxWindow* contents)
{
    if (!sqlTabsNotebookM)
        return;
    int page = sqlTabsNotebookM->GetPageIndex(contents);
    if (page != wxNOT_FOUND)
        sqlTabsNotebookM->SetSelection(page);
}

void MainFrame::advanceSqlEditor(bool forward)
{
    if (!sqlTabsNotebookM || sqlTabsNotebookM->GetPageCount() < 2)
        return;
    sqlTabsNotebookM->AdvanceSelection(forward);
    if (ExecuteSqlFrame* editor = getSelectedSqlEditor())
        editor->focusSqlEditorLater();
}

void MainFrame::setSqlEditorTitle(wxWindow* contents, const wxString& label,
    const wxString& tooltip)
{
    if (!sqlTabsNotebookM)
        return;
    int page = sqlTabsNotebookM->GetPageIndex(contents);
    if (page == wxNOT_FOUND)
        return;
    if (sqlTabsNotebookM->GetPageText(page) != label)
        sqlTabsNotebookM->SetPageText(page, label);
    if (sqlTabsNotebookM->GetPageToolTip(page) != tooltip)
        sqlTabsNotebookM->SetPageToolTip(page, tooltip);
}

void MainFrame::setSqlEditorEnvironment(wxWindow* contents,
    const wxString& profile)
{
    if (!sqlTabsNotebookM)
        return;
    int page = sqlTabsNotebookM->GetPageIndex(contents);
    if (page != wxNOT_FOUND)
        sqlTabsNotebookM->SetPageBitmap(page, getEnvironmentTabIcon(
            config().get("ShowEnvironmentInTabs", true) ? profile : wxString()));
}

bool MainFrame::hasDockablePanes() const
{
    return dockableM && sqlTabsNotebookM != nullptr;
}

void MainFrame::OnSqlTabRightUp(wxAuiNotebookEvent& event)
{
    int page = event.GetSelection();
    if (!sqlTabsNotebookM || page < 0
        || static_cast<size_t>(page) >= sqlTabsNotebookM->GetPageCount())
    {
        return;
    }
    ExecuteSqlFrame* editor = ExecuteSqlFrame::fromWindow(
        sqlTabsNotebookM->GetPage(page));
    if (!editor)
        return;
    enum { ID_MoveToWindow = wxID_HIGHEST + 1, ID_Close };
    wxMenu menu;
    menu.Append(ID_MoveToWindow, _("Move to separate &window"));
    menu.AppendSeparator();
    menu.Append(ID_Close, _("&Close"));
    // not while the notebook still handles the click on the tab
    wxWeakRef<ExecuteSqlFrame> ref(editor);
    switch (GetPopupMenuSelectionFromUser(menu))
    {
        case ID_MoveToWindow:
            CallAfter([ref]()
                {
                    if (ref && !ref->isDestroyed())
                        ref->moveToSeparateWindow();
                });
            break;
        case ID_Close:
            CallAfter([ref]()
                {
                    if (ref && !ref->isDestroyed())
                        ref->Close();
                });
            break;
    }
}

// Property pages in dockable panes (discussion #841): one pane for each
// database, on the right at first. A new pane opens where the last one was,
// docked or floating, so that it can stay on another monitor.

bool MainFrame::showsPropertiesInPanes() const
{
    return hasDockablePanes();
}

wxAuiPaneInfo MainFrame::getDefaultPropertiesPaneInfo() const
{
    const wxSize size(FromDIP(wxSize(400, 400)));
    return wxAuiPaneInfo().Right().Layer(0).Row(0).BestSize(size)
        .FloatingSize(FromDIP(wxSize(520, 560))).CloseButton(true)
        .MaximizeButton(true).DestroyOnClose(false);
}

bool MainFrame::isPropertiesPane(const wxAuiPaneInfo& pane) const
{
    return pane.IsOk() && pane.name.StartsWith("properties");
}

void MainFrame::rememberPropertiesPane(const wxAuiPaneInfo& pane)
{
    wxAuiPaneInfo info(pane);
    // the width of the dock, which wxAUI doesn't keep in the pane info
    if (info.IsDocked() && info.rect.width > 0 && info.rect.height > 0)
        info.BestSize(info.rect.GetSize());
    propertiesPaneInfoM = auiManagerM.SavePaneInfo(info);
}

void MainFrame::keepPaneOnScreen(wxAuiPaneInfo& pane) const
{
    // a floating pane stays on its monitor, unless that is gone
    if (!pane.IsFloating() || pane.floating_pos == wxDefaultPosition)
        return;
    wxSize size = pane.floating_size;
    if (size.x <= 0 || size.y <= 0)
        size = FromDIP(wxSize(300, 300));
    wxRect rc(pane.floating_pos, size);
    for (unsigned i = 0; i < wxDisplay::GetCount(); ++i)
    {
        wxDisplay dsp(i);
        if (dsp.IsOk() && rc.Intersects(dsp.GetClientArea()))
        {
            wxRect ca = dsp.GetClientArea();
            if (rc.y < ca.y)
                rc.y = ca.y;
            if (rc.x + rc.width < ca.x + 50)
                rc.x = ca.x;
            if (rc.x > ca.GetRight() - 50)
                rc.x = ca.GetRight() - rc.width;
            if (rc.y > ca.GetBottom() - 50)
                rc.y = ca.GetBottom() - rc.height;
            pane.FloatingPosition(rc.GetPosition());
            return;
        }
    }
    pane.Dock();
}

void MainFrame::addPropertiesPane(wxWindow* contents, const wxString& caption)
{
    if (!hasDockablePanes())
        return;
    wxAuiPaneInfoArray& panes = auiManagerM.GetAllPanes();
    for (size_t i = panes.size(); i > 0; --i)
    {
        if (isPropertiesPane(panes[i - 1]) && panes[i - 1].IsShown())
        {
            rememberPropertiesPane(panes[i - 1]);
            break;
        }
    }
    contents->Reparent(this);
    // a floating pane has its own top-level frame, where propagation stops
    contents->Bind(wxEVT_CHILD_FOCUS, &MainFrame::OnChildFocusChanged, this);
    wxAuiPaneInfo info(getDefaultPropertiesPaneInfo());
    if (!propertiesPaneInfoM.empty())
        auiManagerM.LoadPaneInfo(propertiesPaneInfoM, info);
    info.Name(wxString::Format("properties%d", ++propertiesPaneCountM))
        .Caption(caption).CloseButton(true).DestroyOnClose(false).Show();
    keepPaneOnScreen(info);
    // wxAUI sizes a new dock by the minimum size of its panes, so start
    // with the wanted width (or height) as minimum and lower it afterwards
    const wxSize minSize(FromDIP(wxSize(150, 100)));
    wxSize startSize(minSize);
    if (info.IsDocked())
    {
        if (info.dock_direction == wxAUI_DOCK_LEFT
            || info.dock_direction == wxAUI_DOCK_RIGHT)
        {
            startSize.x = std::max(minSize.x, info.best_size.x);
        }
        else
            startSize.y = std::max(minSize.y, info.best_size.y);
    }
    info.MinSize(startSize);
    auiManagerM.AddPane(contents, info);
    auiManagerM.Update();
    auiManagerM.GetPane(contents).MinSize(minSize);
    auiManagerM.Update();
}

void MainFrame::removePropertiesPane(wxWindow* contents)
{
    contents->Unbind(wxEVT_CHILD_FOCUS, &MainFrame::OnChildFocusChanged, this);
    wxAuiPaneInfo& pane = auiManagerM.GetPane(contents);
    if (!pane.IsOk())
        return;
    rememberPropertiesPane(pane);
    auiManagerM.DetachPane(contents);
    auiManagerM.Update();
}

void MainFrame::showPropertiesPane(wxWindow* contents)
{
    wxAuiPaneInfo& pane = auiManagerM.GetPane(contents);
    if (!pane.IsOk())
        return;
    if (!pane.IsShown())
    {
        pane.Show();
        auiManagerM.Update();
    }
    if (pane.IsFloating() && pane.frame)
        pane.frame->Raise();
    else
        Raise();
}

void MainFrame::setPropertiesPaneCaption(wxWindow* contents,
    const wxString& caption)
{
    wxAuiPaneInfo& pane = auiManagerM.GetPane(contents);
    if (!pane.IsOk() || pane.caption == caption)
        return;
    pane.Caption(caption);
    if (pane.IsFloating() && pane.frame)
        pane.frame->SetTitle(caption);
    auiManagerM.Update();
}

void MainFrame::OnPaneClose(wxAuiManagerEvent& event)
{
    wxAuiPaneInfo* pane = event.GetPane();
    if (!pane || !isPropertiesPane(*pane))
    {
        event.Skip();
        return;
    }
    // closing the pane closes its property pages; the frame removes the
    // pane when it is destroyed, but not while wxAUI handles this event
    event.Veto();
    EmbeddedContents* contents = dynamic_cast<EmbeddedContents*>(pane->window);
    if (!contents)
        return;
    wxWeakRef<wxFrame> owner(contents->getOwnerFrame());
    CallAfter([owner]()
        {
            if (owner)
                owner->Close();
        });
}

// After loading a saved layout: the tree and the editors are always shown,
// and the settings that this version doesn't let the user change are set
void MainFrame::fixPanesAfterLoad()
{
    wxAuiPaneInfo& tree = auiManagerM.GetPane("tree");
    tree.Caption(_("Databases")).CloseButton(false)
        .Floatable(true).Movable(true).Show();
    keepPaneOnScreen(tree);
    auiManagerM.GetPane("editors").CenterPane().PaneBorder(false).Show();
}

void MainFrame::resetWindowLayout()
{
    if (!hasDockablePanes() || defaultPerspectiveM.empty())
        return;
    auiManagerM.LoadPerspective(defaultPerspectiveM, false);
    fixPanesAfterLoad();
    // loading the layout hides the panes it doesn't know
    propertiesPaneInfoM.clear();
    const wxSize minSize(FromDIP(wxSize(150, 100)));
    const wxAuiPaneInfo defaultInfo(getDefaultPropertiesPaneInfo());
    const wxSize startSize(std::max(minSize.x, defaultInfo.best_size.x),
        minSize.y);
    int position = 0;
    wxAuiPaneInfoArray& panes = auiManagerM.GetAllPanes();
    for (size_t i = 0; i < panes.size(); ++i)
    {
        if (!isPropertiesPane(panes[i]))
            continue;
        panes[i].Right().Layer(0).Row(0).Position(position++)
            .BestSize(defaultInfo.best_size).MinSize(startSize).Dock().Show();
    }
    auiManagerM.Update();
    if (position > 0)
    {
        for (size_t i = 0; i < panes.size(); ++i)
        {
            if (isPropertiesPane(panes[i]))
                panes[i].MinSize(minSize);
        }
        auiManagerM.Update();
    }
}

void MainFrame::OnMenuResetWindowLayout(wxCommandEvent& WXUNUSED(event))
{
    resetWindowLayout();
}

void MainFrame::doReadConfigSettings(const wxString& prefix)
{
    BaseFrame::doReadConfigSettings(prefix);
    if (!hasDockablePanes())
        return;
    wxString perspective;
    if (config().getValue(prefix + Config::pathSeparator + "perspective",
        perspective) && !perspective.empty())
    {
        auiManagerM.LoadPerspective(perspective, false);
        fixPanesAfterLoad();
        auiManagerM.Update();
    }
    config().getValue(prefix + Config::pathSeparator + "propertiesPane",
        propertiesPaneInfoM);
}

void MainFrame::doWriteConfigSettings(const wxString& prefix) const
{
    BaseFrame::doWriteConfigSettings(prefix);
    if (!hasDockablePanes())
        return;
    MainFrame* self = const_cast<MainFrame*>(this);
    // an open property pane is the latest place for the next one
    wxAuiPaneInfoArray& panes = self->auiManagerM.GetAllPanes();
    for (size_t i = panes.size(); i > 0; --i)
    {
        if (isPropertiesPane(panes[i - 1]) && panes[i - 1].IsShown())
        {
            self->rememberPropertiesPane(panes[i - 1]);
            break;
        }
    }
    config().setValue(prefix + Config::pathSeparator + "perspective",
        self->auiManagerM.SavePerspective());
    config().setValue(prefix + Config::pathSeparator + "propertiesPane",
        propertiesPaneInfoM);
}

ExecuteSqlFrame* MainFrame::getSelectedSqlEditor() const
{
    if (!sqlTabsNotebookM)
        return nullptr;
    int page = sqlTabsNotebookM->GetSelection();
    if (page == wxNOT_FOUND)
        return nullptr;
    return ExecuteSqlFrame::fromWindow(sqlTabsNotebookM->GetPage(page));
}

// The menu bar shows the main menus while the tree has the focus, and the
// menus of an SQL editor while its tab has the focus. So all commands and
// shortcuts work as in the separate window.
void MainFrame::useMenuBarOf(ExecuteSqlFrame* editor)
{
    if (editor == menuEditorM)
        return;
    wxMenuBar* menuBar = editor ? editor->getEmbeddedMenuBar() : menuBarM;
    if (!menuBar)
        return;
    menuEditorM = editor;
    SetMenuBar(menuBar);
}

void MainFrame::OnSqlTabClose(wxAuiNotebookEvent& event)
{
    // the editor asks to save changes and removes the tab when it closes,
    // not while the notebook still handles the click on the tab
    event.Veto();
    int page = event.GetSelection();
    if (!sqlTabsNotebookM || page < 0
        || static_cast<size_t>(page) >= sqlTabsNotebookM->GetPageCount())
    {
        return;
    }
    if (ExecuteSqlFrame* editor = ExecuteSqlFrame::fromWindow(
        sqlTabsNotebookM->GetPage(page)))
    {
        wxWeakRef<ExecuteSqlFrame> ref(editor);
        CallAfter([ref]()
            {
                if (ref && !ref->isDestroyed())
                    ref->Close();
            });
    }
}

void MainFrame::OnSqlTabChanged(wxAuiNotebookEvent& event)
{
    if (ExecuteSqlFrame* editor = getSelectedSqlEditor())
    {
        useMenuBarOf(editor);
        editor->activateEmbedded();
    }
    event.Skip();
}

void MainFrame::OnChildFocusChanged(wxChildFocusEvent& event)
{
    wxWindow* focus = FindFocus();
    if (focus && sqlTabsNotebookM->IsDescendant(focus))
    {
        ExecuteSqlFrame* editor = ExecuteSqlFrame::fromWindow(focus);
        useMenuBarOf(editor ? editor : getSelectedSqlEditor());
    }
    else if (focus)
    {
        EmbeddedContents* contents = EmbeddedContents::fromWindow(focus);
        if (focus == mainPanelM || mainPanelM->IsDescendant(focus)
            || (contents && contents->isEmbedded()))
        {
            useMenuBarOf(nullptr);
        }
    }
    event.Skip();
}

void MainFrame::OnActivateMain(wxActivateEvent& event)
{
    if (event.GetActive())
    {
        if (ExecuteSqlFrame* editor = getSelectedSqlEditor())
            editor->activateEmbedded();
    }
    event.Skip();
}

bool MainFrame::TryBefore(wxEvent& event)
{
    // commands of the editor's menu bar go to the editor, as they went to its
    // own window before; events from its controls already went there. Menu
    // events come from a wxMenu or, for some shortcuts, from the frame.
    if (menuEditorM && (event.GetEventType() == wxEVT_MENU
        || event.GetEventType() == wxEVT_UPDATE_UI))
    {
        wxWindow* source = wxDynamicCast(event.GetEventObject(), wxWindow);
        if (!source || source == this)
        {
            if (menuEditorM->GetEventHandler()->ProcessEventLocally(event))
                return true;
        }
    }
    return BaseFrame::TryBefore(event);
}

const wxRect MainFrame::getDefaultRect() const
{
    if (dockableM)
        return wxRect(-1, -1, 1280, 760);
    if (sqlTabsM)
        return wxRect(-1, -1, 1100, 720);
    return wxRect(-1, -1, 360, 480);
}

DBHTreeControl* MainFrame::getTreeCtrl()
{
    return treeMainM;
}

BEGIN_EVENT_TABLE(MainFrame, wxFrame)
EVT_MENU(Cmds::Menu_RegisterServer, MainFrame::OnMenuRegisterServer)
EVT_MENU(Cmds::Menu_CreateDockerFirebird, MainFrame::OnMenuCreateDockerFirebird)
EVT_MENU(wxID_EXIT, MainFrame::OnMenuQuit)
EVT_MENU(wxID_ABOUT, MainFrame::OnMenuAbout)
EVT_MENU(Cmds::Menu_Manual, MainFrame::OnMenuManual)
EVT_MENU(Cmds::Menu_RelNotes, MainFrame::OnMenuRelNotes)
EVT_MENU(Cmds::Menu_License, MainFrame::OnMenuLicense)
EVT_MENU(Cmds::Menu_URLHomePage, MainFrame::OnMenuURLHomePage)
EVT_MENU(Cmds::Menu_URLProjectPage, MainFrame::OnMenuURLProjectPage)
EVT_MENU(Cmds::Menu_URLFeatureRequest, MainFrame::OnMenuURLFeatureRequest)
EVT_MENU(Cmds::Menu_URLBugReport, MainFrame::OnMenuURLBugReport)
EVT_MENU(Cmds::Menu_URLMcpGuide, MainFrame::OnMenuURLMcpGuide)
EVT_MENU(Cmds::Menu_CheckForUpdates, MainFrame::OnMenuCheckForUpdates)
EVT_MENU(wxID_PREFERENCES, MainFrame::OnMenuConfigure)
EVT_MENU(Cmds::Menu_RegisterDatabase, MainFrame::OnMenuRegisterDatabase)
EVT_UPDATE_UI(Cmds::Menu_RegisterDatabase, MainFrame::OnMenuUpdateIfServerSelected)
EVT_MENU(Cmds::Menu_CreateDatabase, MainFrame::OnMenuCreateDatabase)
EVT_UPDATE_UI(Cmds::Menu_CreateDatabase, MainFrame::OnMenuUpdateIfServerSelected)
    EVT_MENU(Cmds::Menu_RestoreIntoNew, MainFrame::OnMenuRestoreIntoNewDatabase)
    EVT_UPDATE_UI(Cmds::Menu_RestoreIntoNew, MainFrame::OnMenuUpdateIfServerSelected)
    EVT_MENU(Cmds::Menu_CompareSchemas, MainFrame::OnMenuCompareSchemas)
    EVT_MENU(Cmds::Menu_SessionMonitor, MainFrame::OnMenuSessionMonitor)
    EVT_MENU(Cmds::Menu_DatabaseMaintenanceDashboard, MainFrame::OnMenuDatabaseMaintenanceDashboard)
    EVT_MENU(Cmds::Menu_VectorInstallerWizard, MainFrame::OnMenuVectorInstallerWizard)
    EVT_MENU(Cmds::Menu_SystemPrivilegeMatrix, MainFrame::OnMenuSystemPrivilegeMatrix)
    EVT_MENU(Cmds::Menu_BackupScheduler, MainFrame::OnMenuBackupScheduler)
    EVT_MENU(Cmds::Menu_BenchmarkTest, MainFrame::OnMenuBenchmarkTest)
    EVT_MENU(Cmds::Menu_CopyCallSignature, MainFrame::OnMenuCopyCallSignature)
    EVT_MENU(Cmds::Menu_GenerateExecuteTemplate, MainFrame::OnMenuGenerateExecuteTemplate)
    EVT_MENU(Cmds::Menu_InteractiveExecuteRoutine, MainFrame::OnMenuInteractiveExecuteRoutine)
EVT_MENU(Cmds::Menu_ManageUsers, MainFrame::OnMenuManageUsers)
EVT_UPDATE_UI(Cmds::Menu_ManageUsers, MainFrame::OnMenuUpdateIfServerSelected)
EVT_MENU(Cmds::Menu_UnRegisterServer, MainFrame::OnMenuUnRegisterServer)
EVT_UPDATE_UI(Cmds::Menu_UnRegisterServer, MainFrame::OnMenuUpdateUnRegisterServer)
EVT_MENU(Cmds::Menu_ServerProperties, MainFrame::OnMenuServerProperties)
EVT_UPDATE_UI(Cmds::Menu_ServerProperties, MainFrame::OnMenuUpdateIfServerSelected)

EVT_MENU(Cmds::Menu_UnRegisterDatabase, MainFrame::OnMenuUnRegisterDatabase)
EVT_UPDATE_UI(Cmds::Menu_UnRegisterDatabase, MainFrame::OnMenuUpdateIfDatabaseNotConnected)
EVT_MENU(Cmds::Menu_GetServerVersion, MainFrame::OnMenuGetServerVersion)
EVT_UPDATE_UI(Cmds::Menu_GetServerVersion, MainFrame::OnMenuUpdateIfServerSelected)
EVT_MENU(Cmds::Menu_MonitorEvents, MainFrame::OnMenuMonitorEvents)
EVT_UPDATE_UI(Cmds::Menu_MonitorEvents, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_GenerateData, MainFrame::OnMenuGenerateData)
EVT_UPDATE_UI(Cmds::Menu_GenerateData, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_CloneDatabase, MainFrame::OnMenuCloneDatabase)
EVT_UPDATE_UI(Cmds::Menu_CloneDatabase, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_MoveDatabaseToServer, MainFrame::OnMenuMoveDatabaseToServer)
EVT_UPDATE_UI(Cmds::Menu_MoveDatabaseToServer, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_DatabaseRegistrationInfo, MainFrame::OnMenuDatabaseRegistrationInfo)
EVT_UPDATE_UI(Cmds::Menu_DatabaseRegistrationInfo, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_Backup, MainFrame::OnMenuBackup)
EVT_UPDATE_UI(Cmds::Menu_Backup, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_IsqlTerminal, MainFrame::OnMenuIsqlTerminal)
EVT_UPDATE_UI(Cmds::Menu_IsqlTerminal, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_SetReplicaMode, MainFrame::OnMenuSetReplicaMode)
EVT_UPDATE_UI(Cmds::Menu_SetReplicaMode, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_ReplicationStatus, MainFrame::OnMenuReplicationStatus)
EVT_UPDATE_UI(Cmds::Menu_ReplicationStatus, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_VisualizeSchema, MainFrame::OnMenuVisualizeSchema)
EVT_UPDATE_UI(Cmds::Menu_VisualizeSchema, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_ClearMasterPassword, MainFrame::OnMenuClearMasterPassword)
EVT_MENU(Cmds::Menu_ResetWindowLayout, MainFrame::OnMenuResetWindowLayout)
EVT_UPDATE_UI(Cmds::Menu_ClearMasterPassword, MainFrame::OnMenuUpdateIfMasterPasswordCached)
EVT_MENU(Cmds::Menu_Maintenance, MainFrame::OnMenuMaintenance)
EVT_UPDATE_UI(Cmds::Menu_Maintenance, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_Restore, MainFrame::OnMenuRestore)EVT_UPDATE_UI(Cmds::Menu_Restore, MainFrame::OnMenuUpdateIfDatabaseNotConnected)
EVT_MENU(Cmds::Menu_Connect, MainFrame::OnMenuConnect)
EVT_UPDATE_UI(Cmds::Menu_Connect, MainFrame::OnMenuUpdateIfDatabaseNotConnected)
EVT_MENU(Cmds::Menu_ConnectAs, MainFrame::OnMenuConnectAs)
EVT_UPDATE_UI(Cmds::Menu_ConnectAs, MainFrame::OnMenuUpdateIfDatabaseNotConnected)
EVT_MENU(Cmds::Menu_Disconnect, MainFrame::OnMenuDisconnect)
EVT_UPDATE_UI(Cmds::Menu_Disconnect, MainFrame::OnMenuUpdateIfDatabaseConnected)
EVT_MENU(Cmds::Menu_Reconnect, MainFrame::OnMenuReconnect)
EVT_UPDATE_UI(Cmds::Menu_Reconnect, MainFrame::OnMenuUpdateIfDatabaseSelected)

EVT_MENU(Cmds::Menu_RecreateDatabase, MainFrame::OnMenuRecreateDatabase)
EVT_UPDATE_UI(Cmds::Menu_RecreateDatabase, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_DropDatabase, MainFrame::OnMenuDropDatabase)
EVT_UPDATE_UI(Cmds::Menu_DropDatabase, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_ExecuteStatements, MainFrame::OnMenuExecuteStatements)
EVT_UPDATE_UI(Cmds::Menu_ExecuteStatements, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_UPDATE_UI(Cmds::Menu_NewObject, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
EVT_MENU(Cmds::Menu_DatabasePreferences, MainFrame::OnMenuDatabasePreferences)
EVT_UPDATE_UI(Cmds::Menu_DatabasePreferences, MainFrame::OnMenuUpdateIfDatabaseSelected)
EVT_MENU(Cmds::Menu_DatabaseProperties, MainFrame::OnMenuDatabaseProperties)
EVT_UPDATE_UI(Cmds::Menu_DatabaseProperties, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)

EVT_MENU(Cmds::Menu_ShutdownDatabase, MainFrame::OnMenuShutdownDatabase)
EVT_UPDATE_UI(Cmds::Menu_ShutdownDatabase, MainFrame::OnMenuUpdateIfDatabaseNotConnected)

EVT_MENU(Cmds::Menu_StartupDatabase, MainFrame::OnMenuStartupDatabase)
EVT_UPDATE_UI(Cmds::Menu_StartupDatabase, MainFrame::OnMenuUpdateIfDatabaseNotConnected)

    EVT_MENU(Cmds::Menu_BrowseData, MainFrame::OnMenuBrowseData)
    EVT_MENU(Cmds::Menu_ExportData, MainFrame::OnMenuExportData)
    EVT_MENU(Cmds::Menu_ImportData, MainFrame::OnMenuImportData)
    EVT_MENU(Cmds::Menu_AddColumn, MainFrame::OnMenuAddColumn)
    EVT_MENU(Cmds::Menu_ExecuteProcedure, MainFrame::OnMenuExecuteProcedure)
    EVT_MENU(Cmds::Menu_ExecuteFunction, MainFrame::OnMenuExecuteFunction)

    EVT_MENU(Cmds::Menu_ScriptAsSelect, MainFrame::OnMenuScriptAsSelect)
    EVT_MENU(Cmds::Menu_ScriptAsInsert, MainFrame::OnMenuScriptAsInsert)
    EVT_MENU(Cmds::Menu_ScriptAsUpdate, MainFrame::OnMenuScriptAsUpdate)
    EVT_MENU(Cmds::Menu_ScriptAsDelete, MainFrame::OnMenuScriptAsDelete)
    EVT_MENU(Cmds::Menu_ScriptAsMerge, MainFrame::OnMenuScriptAsMerge)
    EVT_MENU(Cmds::Menu_ScriptAsCreate, MainFrame::OnMenuScriptAsCreate)
    EVT_MENU(Cmds::Menu_ScriptAsAlter, MainFrame::OnMenuScriptAsAlter)
    EVT_MENU(Cmds::Menu_ScriptAsDrop, MainFrame::OnMenuScriptAsDrop)
    EVT_MENU(Cmds::Menu_ScriptAsExecute, MainFrame::OnMenuScriptAsExecute)

    EVT_MENU(Cmds::Menu_ShowAllGeneratorValues, MainFrame::OnMenuShowAllGeneratorValues)
    EVT_UPDATE_UI(Cmds::Menu_ShowAllGeneratorValues, MainFrame::OnMenuUpdateIfMetadataItemHasChildren)
    EVT_MENU(Cmds::Menu_ShowGeneratorValue, MainFrame::OnMenuShowGeneratorValue)
    EVT_MENU(Cmds::Menu_SetGeneratorValue, MainFrame::OnMenuSetGeneratorValue)

    EVT_MENU(Cmds::Menu_ShowAllStatisticsValue, MainFrame::OnMenuShowAllStatisticsValues)
    EVT_UPDATE_UI(Cmds::Menu_ShowAllStatisticsValue, MainFrame::OnMenuUpdateIfMetadataItemHasChildren)
    EVT_MENU(Cmds::Menu_ShowStatisticsValue, MainFrame::OnMenuShowStatisticsValue)
    EVT_MENU(Cmds::Menu_SetStatisticsValue, MainFrame::OnMenuSetStatisticsValue)



    EVT_MENU(Cmds::Menu_CreateObject, MainFrame::OnMenuCreateObject)
    EVT_MENU(Cmds::Menu_CreateCSVExternalTable, MainFrame::OnMenuCreateCSVExternalTable)
    EVT_MENU(Cmds::Menu_AlterObject, MainFrame::OnMenuAlterObject)
    EVT_MENU(Cmds::Menu_DropObject, MainFrame::OnMenuDropObject)
    EVT_MENU(Cmds::Menu_ObjectProperties, MainFrame::OnMenuObjectProperties)
    EVT_UPDATE_UI(Cmds::Menu_ObjectProperties, MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect)
    EVT_MENU(Cmds::Menu_ObjectRefresh, MainFrame::OnMenuObjectRefresh)
    EVT_UPDATE_UI(Cmds::Menu_ObjectRefresh, MainFrame::OnMenuUpdateIfDatabaseConnected)
    EVT_MENU(Cmds::Menu_RebuildObject, MainFrame::OnMenRebuildObject)
    EVT_MENU(Cmds::Menu_ActiveObject, MainFrame::OnMenActiveObject)
    EVT_MENU(Cmds::Menu_InactiveObject, MainFrame::OnMenInactiveObject)
    EVT_MENU(Cmds::Menu_SetSqlSecurity, MainFrame::OnMenuSetSqlSecurity)

    EVT_MENU(Cmds::Menu_ToggleStatusBar, MainFrame::OnMenuToggleStatusBar)
    EVT_MENU(Cmds::Menu_ToggleSearchBar, MainFrame::OnMenuToggleSearchBar)
    EVT_MENU(Cmds::Menu_ToggleHideServers, MainFrame::OnMenuToggleHideServers)
    EVT_MENU(Cmds::Menu_ToggleHideDatabases, MainFrame::OnMenuToggleHideDatabases)

    EVT_TEXT_ENTER(MainFrame::ID_search_box, MainFrame::OnSearchBoxEnter)
    EVT_TEXT(MainFrame::ID_search_box, MainFrame::OnSearchTextChange)
    EVT_TIMER(MainFrame::ID_timer_search_debounce, MainFrame::OnSearchDebounceTimer)
    EVT_BUTTON(MainFrame::ID_button_advanced, MainFrame::OnButtonSearchClick)
    EVT_BUTTON(MainFrame::ID_button_prev, MainFrame::OnButtonPrevClick)
    EVT_BUTTON(MainFrame::ID_button_next, MainFrame::OnButtonNextClick)

    EVT_MENU(Cmds::Menu_CreateCollation,  MainFrame::OnMenuCreateCollation)
    EVT_MENU(Cmds::Menu_CreateDBTrigger,  MainFrame::OnMenuCreateDBTrigger)
    EVT_MENU(Cmds::Menu_CreateDDLTrigger, MainFrame::OnMenuCreateDDLTrigger)
    EVT_MENU(Cmds::Menu_CreateDMLTrigger, MainFrame::OnMenuCreateDMLTrigger)
    EVT_MENU(Cmds::Menu_CreateDomain,     MainFrame::OnMenuCreateDomain)
    EVT_MENU(Cmds::Menu_CreateException,  MainFrame::OnMenuCreateException)
    EVT_MENU(Cmds::Menu_CreateFunction,   MainFrame::OnMenuCreateFunction)
    EVT_MENU(Cmds::Menu_CreateGenerator,  MainFrame::OnMenuCreateGenerator)
    EVT_MENU(Cmds::Menu_CreateGTTTable,   MainFrame::OnMenuCreateGTTTable)
    EVT_MENU(Cmds::Menu_CreateIndex,      MainFrame::OnMenuCreateIndex)
    EVT_MENU(Cmds::Menu_CreatePackage,    MainFrame::OnMenuCreatePackage)
    EVT_MENU(Cmds::Menu_CreateProcedure,  MainFrame::OnMenuCreateProcedure)
    EVT_MENU(Cmds::Menu_CreateRole,       MainFrame::OnMenuCreateRole)
    EVT_MENU(Cmds::Menu_CreateTable,      MainFrame::OnMenuCreateTable)
    EVT_MENU(Cmds::Menu_CreateUDF,        MainFrame::OnMenuCreateUDF)
    EVT_MENU(Cmds::Menu_CreateUser,       MainFrame::OnMenuCreateUser)
    EVT_MENU(Cmds::Menu_CreateView,       MainFrame::OnMenuCreateView)

    EVT_MENU_RANGE(Cmds::Menu_TemplateFirst, Cmds::Menu_TemplateLast,
        MainFrame::OnMenuGenerateCode)

    EVT_MENU_OPEN(MainFrame::OnMainMenuOpen)
    EVT_TREE_SEL_CHANGED(DBHTreeControl::ID_tree_ctrl, MainFrame::OnTreeSelectionChanged)
    EVT_TREE_ITEM_ACTIVATED(DBHTreeControl::ID_tree_ctrl, MainFrame::OnTreeItemActivate)

    EVT_SET_FOCUS(MainFrame::OnSetFocus)
END_EVENT_TABLE()

void MainFrame::OnMainMenuOpen(wxMenuEvent& event)
{
    #ifndef __WXGTK__
    if (event.IsPopup())    // on gtk all menus are treated as popup apparently
    {
        event.Skip();
        return;
    }
    #endif

    MetadataItem* m = treeMainM->getSelectedMetadataItem();
    if (!m)
    {
        event.Skip();
        return;
    }

    if (m->getType() == ntUnknown)
    {
        event.Skip();
        return;
    }

    if (event.GetMenu() == objectMenuM)
    {
        // rebuild object menu
        while (objectMenuM->GetMenuItemCount() > 2)
            objectMenuM->Destroy(objectMenuM->FindItemByPosition(2));
        if (objectMenuM->GetMenuItemCount() == 1)
            objectMenuM->AppendSeparator();

        // object has to be subitem of database
        DatabasePtr db = m->getDatabase();
        if (db && db.get() != m)
        {
            MainObjectMenuMetadataItemVisitor visitor(objectMenuM);
            m->acceptVisitor(&visitor);
        }
        if (objectMenuM->GetMenuItemCount() == 2)   // separator
            objectMenuM->Destroy(objectMenuM->FindItemByPosition(1));
    }
    else if (event.GetMenu() == databaseMenuM)
    {
        // rebuild database menu
        while (databaseMenuM->GetMenuItemCount() > databaseMenuFixedItemsM)
        {
            databaseMenuM->Destroy(
                databaseMenuM->FindItemByPosition(databaseMenuFixedItemsM));
        }
        // current object has to be subitem of database
        DatabasePtr db = m->getDatabase();
        if (db && db.get())
        {
            ContextMenuMetadataItemVisitor cmvd(databaseMenuM);
            db.get()->acceptVisitor(&cmvd);
            databaseMenuM->AppendSeparator();
        }
        databaseMenuM->Append(wxID_EXIT, _("&Quit"));
    }

    event.Skip();
}

void MainFrame::updateStatusbarText()
{
    if (wxStatusBar* sb = GetStatusBar())
    {
        if (DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem()))
            sb->SetStatusText(db->getConnectionInfoString());
        else
            sb->SetStatusText(_("[No database selected]"));
    }
}

void MainFrame::OnTreeSelectionChanged(wxTreeEvent& WXUNUSED(event))
{
    updateStatusbarText();

    /* currently disabled until we decide on the new AUI interface for it
    // switch notebook to show the "Items" page
    int pg = notebookM->GetPageIndex(labelPanelM);
    if (pg == wxNOT_FOUND)  // Create it?
    {
        return;
    }
    notebookM->SetSelection(pg);

    // TODO: listctrl should show what tree shows, but it should also contain
    //       info about metadata items, provide context menu and double-click
    //       action for each of them and Observe the items for removal,
    //       changes and adding new ones.
    //       i.e. we need a special, separate class for this
    wxListCtrl *lc = labelPanelM->getListCtrl();
    lc->SetImageList(treeMainM->GetImageList(), wxIMAGE_LIST_SMALL);
    lc->ClearAll();
    wxTreeItemId t = treeMainM->GetSelection();
    if (!t.IsOk())
        return;
    for (wxTreeItemId id = treeMainM->GetLastChild(t); id.IsOk();
        id = treeMainM->GetPrevSibling(id))
    {
        lc->InsertItem(0, treeMainM->GetItemText(id),
            treeMainM->GetItemImage(id));
    }

    wxString path;
    while (t.IsOk())
    {
        if (!path.IsEmpty())
            path = " > ") + path;
        path = treeMainM->GetItemText(t) + path;
        t = treeMainM->GetItemParent(t);
    }
    labelPanelM->setLabel(path);
    */
}

//! handle double-click on item (or press Enter)
void MainFrame::OnTreeItemActivate(wxTreeEvent& event)
{
    wxTreeItemId item = treeMainM->GetSelection();
    if (!item.IsOk())
        return;

    MetadataItem* m = treeMainM->getSelectedMetadataItem();
    if (!m)
        return;

    NodeType nt = m->getType();

    int treeActivateAction = defaultTreeActivateSetting;
    config().getValue("OnTreeActivate", treeActivateAction);

    switch (resolveTreeActivateOutcome(nt, treeActivateAction))
    {
        case TreeActivateOutcome::LoadChildrenAndToggle:
            m->ensureChildrenLoaded();
            break;
        case TreeActivateOutcome::BrowseData:
            {
                wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED,
                    Cmds::Menu_BrowseData);
                AddPendingEvent(evt);
            }
            return;
        case TreeActivateOutcome::ExecuteProcedure:
        case TreeActivateOutcome::ExecuteFunction:
            {
                wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED,
                    (nt == ntProcedure)
                        ? Cmds::Menu_ExecuteProcedure
                        : Cmds::Menu_ExecuteFunction);
                AddPendingEvent(evt);
            }
            return;
        case TreeActivateOutcome::FallbackToNodeType:
            switch (nt)
            {
                case ntDatabase:
                    if (!dynamic_cast<Database *>(m)->isConnected())
                    {
                        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED,
                            Cmds::Menu_Connect);
                        AddPendingEvent(evt);
                        return;
                    }
                    break;
                case ntGenerator:
                    showGeneratorValue(dynamic_cast<Generator*>(m));
                    break;
                case ntCollation:
                case ntSysCollation:
                case ntColumn:
                case ntTable:
                case ntSysTable:
                case ntGTT:
                case ntView:
                case ntPackage:
                case ntSysPackage:
                case ntProcedure:
                case ntDomain:
                case ntSysDomain:
                case ntFunction:
                case ntFunctionSQL:
                case ntUDF:
                case ntDBTrigger:
                case ntDDLTrigger:
                case ntDMLTrigger:
                case ntException:
                case ntPublication:
                case ntRole:
                case ntSysRole:
                case ntUser:
                case ntUsers:
                case ntIndex:
                    {
                        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED,
                            Cmds::Menu_ObjectProperties);
                        AddPendingEvent(evt);
                    }
                    return;
                default:
                    break;
            }
            break;
    }

#ifdef __WXGTK__
    (void)event;
    bool toggle = true;
    config().getValue("ToggleNodeOnTreeActivate", toggle);
    if (toggle)
    {
        if (treeMainM->IsExpanded(item))
            treeMainM->Collapse(item);
        else
            treeMainM->Expand(item);
    }
#else
    // Windows tree control automatically toggles expansion when skipped
    event.Skip();
#endif
}

MainFrame::~MainFrame()
{
    timerSearchDebounceM.Stop();
    if (sqlTabsNotebookM)
        auiManagerM.UnInit();
    // the editors close before, but if one still shows its menu bar, attach
    // the main one again, so that each is deleted by its own frame
    if (menuEditorM)
        useMenuBarOf(nullptr);
}

bool MainFrame::doCanClose()
{
    std::vector<BaseFrame*> frames(BaseFrame::getFrames());
    for (std::vector<BaseFrame*>::iterator it = frames.begin();
        it != frames.end(); it++)
    {
        if ((*it) != this && !(*it)->Close())
            return false;
    }
    return true;
}

void MainFrame::doBeforeDestroy()
{
    // Save the size and position of every open frame before any of them
    // are destroyed or database connections are torn down.
    BaseFrame::saveAllFrameSettings();

    Raise();
    //frameManager().setWindowMenu(0);    // tell it not to update menus anymore

    // the next few lines fix the (threading?) problem on some Linux distributions
    // which leave FlameRobin running if there were connected databases upon exit.
    // also, some other versions might crash (on Debian 64bit for example).
    // apparently, doing disconnect before exiting makes it work properly, and
    // on some distros, the wxSafeYield call is needed as well
    // as it doesn't hurt for others, we can leave it all here, at least until
    // Firebird packagers for various distros figure out how to properly use NPTL
    treeMainM->Freeze();
    rootM->disconnectAllDatabases();
    wxSafeYield();
    treeMainM->Thaw();

#if defined(__WXMSW__) || defined(__WXGTK__)
    // Flush() is only implemented on MSW and GTK platforms in wxWidgets
    // According to wxWidgets documentation, calling it on unsupported platforms causes assertion failure
    wxTheClipboard->Flush();
#endif
}

void MainFrame::OnMenuQuit(wxCommandEvent& WXUNUSED(event))
{
    Close();
}

void MainFrame::OnMenuAbout(wxCommandEvent& WXUNUSED(event))
{
    showAboutBox(this);
}

void MainFrame::OnMenuManual(wxCommandEvent& WXUNUSED(event))
{
    showDocsHtmlFile("fr_manual.html");
}

void MainFrame::OnMenuRelNotes(wxCommandEvent& WXUNUSED(event))
{
    showDocsHtmlFile("fr_whatsnew.html");
}

void MainFrame::OnMenuLicense(wxCommandEvent& WXUNUSED(event))
{
    showDocsHtmlFile("fr_license.html");
}

void MainFrame::OnMenuURLHomePage(wxCommandEvent& WXUNUSED(event))
{
    showUrl("http://www.flamerobin.org");
}

void MainFrame::OnMenuURLProjectPage(wxCommandEvent& WXUNUSED(event))
{
    showUrl("https://github.com/mariuz/flamerobin");
}

void MainFrame::OnMenuURLFeatureRequest(wxCommandEvent& WXUNUSED(event))
{
    showUrl("https://github.com/mariuz/flamerobin/issues");
}

void MainFrame::OnMenuURLBugReport(wxCommandEvent& WXUNUSED(event))
{
    showUrl("https://github.com/mariuz/flamerobin/issues");
}

void MainFrame::OnMenuURLMcpGuide(wxCommandEvent& WXUNUSED(event))
{
    showUrl("https://github.com/mariuz/flamerobin/blob/master/docs/mcp_howto.md");
}

void MainFrame::OnMenuCheckForUpdates(wxCommandEvent& WXUNUSED(event))
{
    UpdateChecker::check(this);
}

void MainFrame::OnMenuConfigure(wxCommandEvent& WXUNUSED(event))
{
    PreferencesDialog pd(this, _("Preferences"), config(),
        wxFileName(config().getConfDefsPath(), "fr_settings.confdef"));
    if (pd.isOk() && pd.loadFromTargetConfig())
    {
        static int pdSelection = 0;
        pd.selectPage(pdSelection);
        pd.ShowModal();
        pdSelection = pd.getSelectedPage();
    }
}

void MainFrame::OnMenuDatabaseProperties(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase())
        return;

    MetadataItemPropertiesFrame::showPropertyPage(db.get());
}

void MainFrame::OnMenuExecuteFunction(wxCommandEvent& event)
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (dynamic_cast<Function*>(item))
    {
        OnMenuInteractiveExecuteRoutine(event);
    }
    else
    {
        executeSysTemplate("execute_function", item, this);
    }
}

void MainFrame::OnMenActiveObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    URI uri;
    if (dynamic_cast<Trigger*>(mi))
    {
        uri.parseURI("fr://activate_trigger");
    }
    else
    if (dynamic_cast<Index*>(mi))
    {
        uri.parseURI("fr://index_action");
        uri.addParam("type=TOGGLE_ACTIVE");
    }
    uri.addParam(wxString::Format("parent_window=%p", this));
    uri.addParam(wxString::Format("object_handle=%lu", mi->getHandle()));
    getURIProcessor().handleURI(uri);
    return;
}

void MainFrame::OnMenInactiveObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    URI uri;
    if (dynamic_cast<Trigger*>(mi))
    {
        uri.parseURI("fr://deactivate_trigger");
    }else
    if (dynamic_cast<Index*>(mi))
    {
        uri.parseURI("fr://index_action");
        uri.addParam("type=TOGGLE_ACTIVE");
    }
    uri.addParam(wxString::Format("parent_window=%p", this));
    uri.addParam(wxString::Format("object_handle=%lu", mi->getHandle()));
    getURIProcessor().handleURI(uri);
    return;
}

void MainFrame::OnMenuSetSqlSecurity(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    if (!mi)
        return;

    DatabasePtr db = mi->getDatabase();
    if (!db || !tryAutoConnectDatabase())
        return;

    wxString currentSecurity = mi->getSqlSecurity();
    if (currentSecurity.IsEmpty())
        currentSecurity = _("DEFAULT (Database Default)");

    wxArrayString choices;
    choices.Add(_("DEFINER"));
    choices.Add(_("INVOKER"));
    choices.Add(_("DEFAULT (Use Database Default)"));

    wxSingleChoiceDialog dialog(this, _("Select SQL Security for ") + mi->getName_(),
        _("SQL Security"), choices);
    
    if (currentSecurity.Contains("DEFINER"))
        dialog.SetSelection(0);
    else if (currentSecurity.Contains("INVOKER"))
        dialog.SetSelection(1);
    else
        dialog.SetSelection(2);

    if (dialog.ShowModal() == wxID_OK)
    {
        int sel = dialog.GetSelection();
        wxString sql;
        wxString typeName;
        
        if (dynamic_cast<Database*>(mi)) typeName = "DATABASE";
        else if (dynamic_cast<Table*>(mi)) typeName = "TABLE";
        else if (dynamic_cast<View*>(mi)) typeName = "VIEW";
        else if (dynamic_cast<Procedure*>(mi)) typeName = "PROCEDURE";
        else if (dynamic_cast<FunctionSQL*>(mi)) typeName = "FUNCTION";
        else if (dynamic_cast<Package*>(mi)) typeName = "PACKAGE";
        else if (dynamic_cast<Trigger*>(mi)) typeName = "TRIGGER";

        if (typeName.IsEmpty())
            return;

        if (typeName == "DATABASE")
        {
             if (sel == 2) return; // Database doesn't have "DEFAULT" SQL Security
             sql = wxString::Format("ALTER DATABASE SET SQL SECURITY %s", (sel == 0 ? "DEFINER" : "INVOKER"));
        }
        else
        {
            if (sel == 2)
                sql = wxString::Format("ALTER %s %s DROP SQL SECURITY", typeName, mi->getQuotedName());
            else
                sql = wxString::Format("ALTER %s %s SET SQL SECURITY %s", typeName, mi->getQuotedName(), (sel == 0 ? "DEFINER" : "INVOKER"));
        }

        execSql(this, _("Setting SQL Security"), db, sql, true);
        mi->invalidate();
        mi->notifyObservers();
    }
}

void MainFrame::OnMenuShowAllStatisticsValues(wxCommandEvent& WXUNUSED(event))
{
}

void MainFrame::OnMenuShowStatisticsValue(wxCommandEvent& WXUNUSED(event))
{
}

void MainFrame::OnMenuSetStatisticsValue(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    if (dynamic_cast<Index*>(mi))
    {
        URI uri("fr://index_action");
        uri.addParam(wxString::Format("parent_window=%p", this));
        uri.addParam(wxString::Format("object_handle=%lu", mi->getHandle()));
        uri.addParam("type=RECOMPUTE");
        getURIProcessor().handleURI(uri);
        return;
    }
}

void MainFrame::OnMenuShutdownDatabase(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    
    ShutdownFrame* rf = ShutdownFrame::findFrameFor(db);
    if (rf)
    {
        rf->Raise();
        return;
    }
    rf = new ShutdownFrame(this, db);
    rf->Show();
}

void MainFrame::OnMenuStartupDatabase(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    StartupFrame* rf = StartupFrame::findFrameFor(db);
    if (rf)
    {
        rf->Raise();
        return;
    }
    rf = new StartupFrame(this, db);
    rf->Show();

}

void MainFrame::OnMenuSetReplicaMode(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    wxArrayString choices;
    choices.Add(_("None (Disabled)"));
    choices.Add(_("Read-Only"));
    choices.Add(_("Read-Write"));

    wxSingleChoiceDialog dialog(this, _("Select replication mode:"),
        _("Set Replication Mode"), choices);
    if (dialog.ShowModal() != wxID_OK)
        return;

    int mode = dialog.GetSelection();
    
    try 
    {
        fr::IDatabasePtr idb = db->getDALDatabase();
        if (!idb)
            throw std::runtime_error("Cannot access internal database object");
            
        fr::IServicePtr svc = fr::DatabaseFactory::createService(idb->getBackendType());
        svc->setConnectionString(std::string(db->getServer()->getConnectionString().utf8_str()));
        svc->setCredentials(std::string(db->getUsername().utf8_str()), 
            std::string(db->getRawPassword().utf8_str()));
        
        svc->setReplicaMode(std::string(db->getPath().utf8_str()), mode);
        
        wxString output;
        std::string line;
        while (!(line = svc->getNextLine()).empty())
            output += wxString::FromUTF8(line.c_str()) + "\n";
            
        wxMessageBox(output.IsEmpty() ? _("Replica mode set successfully") : output, 
            _("Success"), wxOK | wxICON_INFORMATION);
    }
    catch (const std::exception& e)
    {
        wxMessageBox(wxString::FromUTF8(e.what()), _("Error"), wxOK | wxICON_ERROR);
    }
}

void MainFrame::OnMenuReplicationStatus(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    fr::ReplicationStatusFrame* rf = fr::ReplicationStatusFrame::findFrameFor(db);
    if (rf)
    {
        rf->Raise();
        return;
    }
    rf = new fr::ReplicationStatusFrame(this, db);
    rf->Show();
}

void MainFrame::OnMenuVisualizeSchema(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (checkValidDatabase(db) && tryAutoConnectDatabase(db))
    {
        SchemaVisualizationFrame::showFrame(this, db);
    }
}

void MainFrame::OnMenuClearMasterPassword(wxCommandEvent& WXUNUSED(event))
{
    MasterPassword::reset();
    wxMessageBox(_("Cached master password has been cleared."),
        _("Master Password"), wxOK | wxICON_INFORMATION, this);
}


void MainFrame::OnMenuDatabasePreferences(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(d))
        return;
    DatabaseConfig dc(d.get(), config());
    PreferencesDialog pd(this,
        wxString::Format(_("%s Preferences"), d->getName_().c_str()), dc,
        wxFileName(config().getConfDefsPath(), "db_settings.confdef"));
    if (pd.isOk() && pd.loadFromTargetConfig())
    {
        pd.selectPage(0);
        if (pd.ShowModal() == wxID_OK)
            d->notifyObservers();
    }
}

void MainFrame::OnMenuGenerateCode(wxCommandEvent& event)
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    if (!mi)
        return;
    DatabasePtr database = getDatabase(mi);
    if (!checkValidDatabase(database))
        return;
    if (!tryAutoConnectDatabase(database))
        return;

    MetadataTemplateManager tm(mi);

    int i = (int)Cmds::Menu_TemplateFirst;
    for (TemplateDescriptorList::const_iterator it = tm.descriptorsBegin();
        it != tm.descriptorsEnd(); ++it, ++i)
    {
        if (i == event.GetId())
        {
            executeCodeTemplate((*it)->getTemplateFileName(), mi, database);
            break;
        }
    }
}

void MainFrame::OnMenuExecuteProcedure(wxCommandEvent& event)
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (dynamic_cast<Procedure*>(item))
    {
        OnMenuInteractiveExecuteRoutine(event);
    }
    else
    {
        executeSysTemplate("execute_procedure", item, this);
    }
}

void MainFrame::OnMenuBrowseData(wxCommandEvent& WXUNUSED(event))
{
    executeSysTemplate("browse_data",
        treeMainM->getSelectedMetadataItem(), this);
}

void MainFrame::OnMenuExportData(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    Relation* rel = dynamic_cast<Relation*>(item);
    if (!rel)
        return;

    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    DataExportDialog dlg(this, db.get(), rel);
    dlg.ShowModal();
}

void MainFrame::OnMenuImportData(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    Table* table = dynamic_cast<Table*>(item);
    if (!table || table->isSystem())
        return;

    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    DataImportDialog dlg(this, db.get(), table);
    dlg.ShowModal();
}

void MainFrame::OnMenuScriptAsSelect(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    wxString sql = "SELECT FIRST 100 ";
    Relation* rel = dynamic_cast<Relation*>(item);
    if (rel)
    {
        rel->ensureChildrenLoaded();
        wxString cols;
        for (const auto& col : *rel)
        {
            if (!cols.IsEmpty())
                cols += ", ";
            cols += col->getQuotedName();
        }
        if (!cols.IsEmpty())
            sql += cols;
        else
            sql += "*";
    }
    else
    {
        sql += "*";
    }
    sql += "\nFROM " + item->getQuotedName() + ";\n";

    showSql(this, wxString::Format(_("SELECT - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsInsert(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    Relation* rel = dynamic_cast<Relation*>(item);
    wxString colList, valList;
    if (rel)
    {
        rel->ensureChildrenLoaded();
        for (const auto& col : *rel)
        {
            if (col->getComputedSource().empty())
            {
                if (!colList.IsEmpty())
                {
                    colList += ",\n  ";
                    valList += ",\n  ";
                }
                else
                {
                    colList += "\n  ";
                    valList += "\n  ";
                }
                colList += col->getQuotedName();
                valList += ":" + col->getName_();
            }
        }
    }

    wxString sql;
    if (!colList.IsEmpty())
    {
        sql = "INSERT INTO " + item->getQuotedName() + " (" + colList + "\n)\nVALUES (" + valList + "\n);\n";
    }
    else
    {
        sql = "INSERT INTO " + item->getQuotedName() + " VALUES (...);\n";
    }

    showSql(this, wxString::Format(_("INSERT - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsUpdate(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    Table* tab = dynamic_cast<Table*>(item);
    Relation* rel = dynamic_cast<Relation*>(item);

    wxString setList, whereList;
    std::set<wxString> pkCols;
    if (tab)
    {
        if (PrimaryKeyConstraint* pk = tab->getPrimaryKey())
        {
            for (const auto& colName : *pk)
                pkCols.insert(colName);
        }
    }

    if (rel)
    {
        rel->ensureChildrenLoaded();
        for (const auto& col : *rel)
        {
            if (col->getComputedSource().empty())
            {
                if (pkCols.count(col->getName_()))
                {
                    if (!whereList.IsEmpty())
                        whereList += "\n  AND ";
                    else
                        whereList += "\n  ";
                    whereList += col->getQuotedName() + " = :" + col->getName_();
                }
                else
                {
                    if (!setList.IsEmpty())
                        setList += ",\n  ";
                    else
                        setList += "\n  ";
                    setList += col->getQuotedName() + " = :" + col->getName_();
                }
            }
        }
    }

    if (setList.IsEmpty())
        setList = "\n  /* specify SET columns */";

    if (whereList.IsEmpty())
        whereList = "\n  /* specify WHERE condition */";

    wxString sql = "UPDATE " + item->getQuotedName() + "\nSET " + setList + "\nWHERE " + whereList + ";\n";

    showSql(this, wxString::Format(_("UPDATE - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsDelete(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    Table* tab = dynamic_cast<Table*>(item);
    wxString whereList;
    if (tab)
    {
        if (PrimaryKeyConstraint* pk = tab->getPrimaryKey())
        {
            for (const auto& colName : *pk)
            {
                if (!whereList.IsEmpty())
                    whereList += "\n  AND ";
                else
                    whereList += "\n  ";
                Identifier id(colName, tab->getDatabase() ? tab->getDatabase()->getSqlDialect() : 3);
                whereList += id.getQuoted() + " = :" + colName;
            }
        }
    }

    if (whereList.IsEmpty())
        whereList = "\n  /* specify WHERE condition */";

    wxString sql = "DELETE FROM " + item->getQuotedName() + "\nWHERE " + whereList + ";\n";

    showSql(this, wxString::Format(_("DELETE - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsMerge(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    Table* tab = dynamic_cast<Table*>(item);
    Relation* rel = dynamic_cast<Relation*>(item);

    std::set<wxString> pkCols;
    if (tab)
    {
        if (PrimaryKeyConstraint* pk = tab->getPrimaryKey())
        {
            for (const auto& colName : *pk)
                pkCols.insert(colName);
        }
    }

    wxString onClause, updateSet, insertCols, insertVals;
    if (rel)
    {
        rel->ensureChildrenLoaded();
        for (const auto& col : *rel)
        {
            if (col->getComputedSource().empty())
            {
                if (pkCols.count(col->getName_()))
                {
                    if (!onClause.IsEmpty())
                        onClause += " AND ";
                    onClause += "target." + col->getQuotedName() + " = source." + col->getQuotedName();
                }
                else
                {
                    if (!updateSet.IsEmpty())
                        updateSet += ",\n    ";
                    else
                        updateSet += "\n    ";
                    updateSet += "target." + col->getQuotedName() + " = source." + col->getQuotedName();
                }

                if (!insertCols.IsEmpty())
                {
                    insertCols += ", ";
                    insertVals += ", ";
                }
                insertCols += col->getQuotedName();
                insertVals += "source." + col->getQuotedName();
            }
        }
    }

    if (onClause.IsEmpty())
        onClause = "target./* pk_col */ = source./* pk_col */";

    wxString sql = "MERGE INTO " + item->getQuotedName() + " AS target\n"
        "USING (<source_query>) AS source\n"
        "ON (" + onClause + ")\n"
        "WHEN MATCHED THEN\n"
        "  UPDATE SET " + (updateSet.IsEmpty() ? wxString("target./* col */ = source./* col */") : updateSet) + "\n"
        "WHEN NOT MATCHED THEN\n"
        "  INSERT (" + insertCols + ")\n"
        "  VALUES (" + insertVals + ");\n";

    showSql(this, wxString::Format(_("MERGE - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsCreate(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    CreateDDLVisitor v;
    item->acceptVisitor(&v);
    wxString sql = v.getSql();
    if (sql.IsEmpty())
        sql = "/* Unable to generate CREATE DDL for " + item->getName_() + " */\n";

    showSql(this, wxString::Format(_("CREATE DDL - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsAlter(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    wxString sql;
    if (Procedure* p = dynamic_cast<Procedure*>(item))
        sql = p->getAlterSql();
    else if (FunctionSQL* f = dynamic_cast<FunctionSQL*>(item))
        sql = f->getAlterSql();
    else if (Package* pkg = dynamic_cast<Package*>(item))
        sql = pkg->getAlterSql();
    else if (Trigger* tr = dynamic_cast<Trigger*>(item))
        sql = tr->getAlterSql();
    else if (Table* tab = dynamic_cast<Table*>(item))
        sql = "ALTER TABLE " + tab->getQuotedName() + "\n  /* ADD column_name data_type */;\n";
    else if (View* v = dynamic_cast<View*>(item))
        sql = v->getAlterSql();
    else if (Domain* d = dynamic_cast<Domain*>(item))
        sql = "ALTER DOMAIN " + d->getQuotedName() + "\n  /* SET DEFAULT value | DROP DEFAULT */;\n";
    else
        sql = "ALTER " + item->getTypeName() + " " + item->getQuotedName() + " ...;\n";

    showSql(this, wxString::Format(_("ALTER - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsDrop(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    wxString typeName = item->getTypeName().Upper();
    if (typeName == "TABLEGTT")
        typeName = "TABLE";

    wxString sql = "DROP " + typeName + " " + item->getQuotedName() + ";\n";
    showSql(this, wxString::Format(_("DROP - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuScriptAsExecute(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;
    DatabasePtr db = getDatabase(item);
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;

    wxString sql;
    if (Procedure* p = dynamic_cast<Procedure*>(item))
    {
        p->ensureChildrenLoaded();
        wxString inParams, outParams;
        bool hasOutput = false;
        for (const auto& param : *p)
        {
            if (!param->isOutputParameter())
            {
                if (!inParams.IsEmpty())
                    inParams += ", ";
                inParams += ":" + param->getName_();
            }
            else
            {
                hasOutput = true;
                if (!outParams.IsEmpty())
                    outParams += ", ";
                outParams += param->getQuotedName();
            }
        }

        if (hasOutput)
        {
            sql = "SELECT " + (outParams.IsEmpty() ? wxString("*") : outParams) + "\nFROM " + p->getQuotedName() + "(" + inParams + ");\n";
        }
        else
        {
            sql = "EXECUTE PROCEDURE " + p->getQuotedName() + "(" + inParams + ");\n";
        }
    }
    else if (FunctionSQL* f = dynamic_cast<FunctionSQL*>(item))
    {
        f->ensureChildrenLoaded();
        wxString inParams;
        for (const auto& param : *f)
        {
            if (!param->isOutputParameter())
            {
                if (!inParams.IsEmpty())
                    inParams += ", ";
                inParams += ":" + param->getName_();
            }
        }
        sql = "SELECT " + f->getQuotedName() + "(" + inParams + ")\nFROM RDB$DATABASE;\n";
    }
    else
    {
        sql = "/* Execute script for " + item->getName_() + " */\n";
    }

    showSql(this, wxString::Format(_("EXECUTE - %s"), item->getName_().c_str()), db, sql);
}

void MainFrame::OnMenuRegisterDatabase(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    DatabasePtr db(new Database());
    db->setServer(s);

    DatabaseRegistrationDialog drd(this, _("Register Existing Database"));
    drd.setDatabase(db);
    if (drd.ShowModal() == wxID_OK)
    {
        s->addDatabase(db);
        rootM->save();
        treeMainM->selectMetadataItem(db.get());
    }
}

void MainFrame::OnMenuRestoreIntoNewDatabase(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    DatabasePtr db(new Database());
    db->setServer(s);

    DatabaseRegistrationDialog drd(this, _("New database parameters"));
    drd.setDatabase(db);
    if (drd.ShowModal() != wxID_OK)
        return;

    s->addDatabase(db);
    rootM->save();
    treeMainM->selectMetadataItem(db.get());
    RestoreFrame* f = new RestoreFrame(this, db);
    f->Show();
}

void MainFrame::OnMenuCloneDatabase(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(d))
        return;

    DatabasePtr db(new Database());
    db->setServer(s);
    db->setName_(d->getName_()+_(" clone"));
    db->getAuthenticationMode().setMode(d->getAuthenticationMode().getMode());
    db->setPath(d->getPath());
    db->setUsername(d->getUsername());
    db->setEncryptedPassword(d->getDecryptedPassword());
    db->setConnectionCharset(d->getConnectionCharset());
    db->setRole(d->getRole());
    db->setCryptKeyData(d->getCryptKeyData());
    db->setEnvironmentProfile(d->getEnvironmentProfile());

    DatabaseRegistrationDialog drd(this, _("Clone Registration Info"));
    drd.setDatabase(db);
    if (drd.ShowModal() == wxID_OK)
    {
        s->addDatabase(db);
        rootM->save();
        treeMainM->selectMetadataItem(db.get());
    }
}

void MainFrame::OnMenuMoveDatabaseToServer(wxCommandEvent& WXUNUSED(event))
{
    // Issue #450: re-home a registered database under a different server,
    // so users do not have to manually re-register identical databases on
    // each newly-added server.
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(d))
        return;
    if (d->isConnected())
    {
        wxMessageBox(_("Disconnect the database before moving its registration."),
            _("Cannot move connected database"), wxOK | wxICON_WARNING);
        return;
    }

    ServerPtr currentServer = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(currentServer))
        return;

    // Build the picker list of all OTHER registered servers.
    ServerPtrs allServers = rootM->getServers();
    wxArrayString serverNames;
    std::vector<ServerPtr> serverChoices;
    for (ServerPtrs::const_iterator it = allServers.begin();
        it != allServers.end(); ++it)
    {
        if (*it == currentServer)
            continue;
        serverNames.Add((*it)->getName_() + " (" + (*it)->getHostname() + ")");
        serverChoices.push_back(*it);
    }
    if (serverChoices.empty())
    {
        wxMessageBox(_("There are no other registered servers to move this "
            "database to. Register another server first."),
            _("No target server available"), wxOK | wxICON_INFORMATION);
        return;
    }

    int idx = ::wxGetSingleChoiceIndex(
        wxString::Format(_("Move \"%s\" to which server?"), d->getName_()),
        _("Move registration to server"), serverNames, this);
    if (idx == -1)
        return;     // user cancelled

    ServerPtr target = serverChoices[idx];
    // Batch the tree refreshes around the move. removeDatabase /
    // addDatabase notifications are emitted by the Server objects (not
    // by Root), so SubjectLockers on both source and target servers are
    // what actually defer the tree rebuilds. Locking Root in addition
    // covers the save() call.
    {
        SubjectLocker lockRoot(rootM.get());
        SubjectLocker lockSource(currentServer.get());
        SubjectLocker lockTarget(target.get());
        currentServer->removeDatabase(d);
        target->addDatabase(d);
        rootM->save();
    }
    treeMainM->selectMetadataItem(d.get());
}

void MainFrame::OnMenuDatabaseRegistrationInfo(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(d))
        return;

    DatabaseRegistrationDialog drd(this, _("Database Registration Info"));
    drd.setDatabase(d);
    if (drd.ShowModal() == wxID_OK)
    {
        rootM->save();
        updateStatusbarText();
    }
}

void MainFrame::OnMenuCreateDatabase(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    DatabasePtr db(new Database());
    db->setServer(s);

    DatabaseRegistrationDialog drd(this, _("Create New Database"), true);
    drd.setDatabase(db);
    if (drd.ShowModal() == wxID_OK)
    {
        s->addDatabase(db);
        rootM->save();
        treeMainM->selectMetadataItem(db.get());
    }
}

void MainFrame::OnMenuManageUsers(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    ProgressDialog pd(this, _("Connecting to Server..."), 1);
    pd.doShow();
    fr::IServicePtr svc = getDALService(s.get(), &pd, true); // true = need SYSDBA password
    if (svc)
        MetadataItemPropertiesFrame::showPropertyPage(s.get());
}

void MainFrame::OnMenuUnRegisterServer(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    int res = showQuestionDialog(this, _("Do you really want to unregister this server?"),
        _("The registration information for the server and all its registered databases will be deleted. This operation can not be undone."),
        AdvancedMessageDialogButtonsOkCancel(_("Unregister")));
    if (res == wxOK)
    {
        rootM->removeServer(s);
        rootM->save();
    }
}

void MainFrame::OnMenuServerProperties(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    ServerRegistrationDialog srd(this, _("Server Registration Info"), s);
    if (srd.ShowModal() == wxID_OK)
        rootM->save();
}

void MainFrame::OnMenuRegisterServer(wxCommandEvent& WXUNUSED(event))
{
    ServerRegistrationDialog srd(this, _("Register New Server"));
    if (srd.ShowModal() == wxID_OK)
    {
        ServerPtr s = srd.getServer();
        rootM->addServer(s);
        rootM->save();
        treeMainM->selectMetadataItem(s.get());
    }
}

void MainFrame::OnMenuCreateDockerFirebird(wxCommandEvent& WXUNUSED(event))
{
    CreateDockerFirebirdDialog cdfd(this);
    if (cdfd.ShowModal() == wxID_OK)
    {
        if (cdfd.getAutoRegister())
        {
            ServerPtr s(new Server());
            s->setName_(cdfd.getContainerName());
            s->setHostname("localhost");
            s->setPort(cdfd.getHostPort());
            s->setServiceCredentials("SYSDBA", cdfd.getPassword());
            s->setServiceSysdbaPassword(cdfd.getPassword());

            rootM->addServer(s);
            rootM->save();
            treeMainM->selectMetadataItem(s.get());
        }
    }
}

void MainFrame::OnMenuUnRegisterDatabase(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(d))
        return;
    // command should never be enabled when database is connected
    wxCHECK_RET(!d->isConnected(),
        "Can not unregister connected database");

    int res = showQuestionDialog(this, _("Do you really want to unregister this database?"),
        _("The registration information for the database will be deleted. This operation can not be undone."),
        AdvancedMessageDialogButtonsOkCancel(_("Unregister")));
    if (res == wxOK)
        unregisterDatabase(d);
}

void MainFrame::unregisterDatabase(DatabasePtr database)
{
    wxCHECK_RET(database,
        "Cannot unregister unassigned database");

    ServerPtr server = database->getServer();
    wxCHECK_RET(server,
        "Cannot unregister database without server");

    server->removeDatabase(database);
    rootM->save();
}

void MainFrame::OnMenuGetServerVersion(wxCommandEvent& WXUNUSED(event))
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    if (!checkValidServer(s))
        return;

    std::string version;
    try
    {
        // progress dialog will get closed in case of fatal exception or when
        // retieving is complete
        ProgressDialog pd(this, _("Retrieving server version"), 1);
        pd.doShow();
        fr::IServicePtr svc = getDALService(s.get(), &pd, false);    // false = no need for sysdba
        if (!svc)
            return;
        version = svc->getVersion();
    }
    catch (const std::exception& e)
    {
        wxMessageBox(wxString::FromUTF8(e.what()), _("Error"));
        return;
    }

    wxMessageBox(version, _("Server Version"),
        wxOK | wxICON_INFORMATION);
}

void MainFrame::OnMenuGenerateData(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase(db))
        return;

    DataGeneratorFrame* f = new DataGeneratorFrame(this, db.get());
    f->Show();
}

void MainFrame::OnMenuMonitorEvents(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase(db))
        return;

    EventWatcherFrame* ewf = EventWatcherFrame::findFrameFor(db);
    if (ewf)
    {
        ewf->Raise();
        return;
    }
    ewf = new EventWatcherFrame(this, db);
    ewf->Show();
}

void MainFrame::OnMenuBackup(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    BackupFrame* bf = BackupFrame::findFrameFor(db);
    if (bf)
    {
        bf->Raise();
        return;
    }
    bf = new BackupFrame(this, db);
    bf->Show();
}

void MainFrame::OnMenuIsqlTerminal(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    wxString connStr = db->getConnectionString();
    wxString user = db->getUsername();
    wxString password = db->getDecryptedPassword();
    wxString role = db->getRole();

#if defined(__WXMSW__)
    wxString isqlCmd = resolveWindowsIsqlExecutable(
        db->getClientLibrary(), queryWindowsFirebirdInstanceDirs());
    wxString cmdLine = buildWindowsIsqlTerminalCommand(
        isqlCmd, user, password, role, connStr);
    wxExecute(cmdLine, wxEXEC_ASYNC);
#else
    wxString args;
    if (!user.empty())
        args << " -u " << user;
    if (!password.empty())
        args << " -p " << password;
    if (!role.empty())
        args << " -role " << role;
    
    args << " \"" << connStr << "\"";

    wxString isqlCmd = "isql";
#ifdef __WXGTK__
    isqlCmd = "isql-fb";
#endif

#if defined(__WXMAC__)
    wxString cmdLine = "osascript -e \"tell application \\\"Terminal\\\" to do script \\\"" + isqlCmd + args + "\\\"\"";
    wxExecute(cmdLine, wxEXEC_ASYNC);
#else
    wxString terminalCmd = "xterm";
    if (wxFileExists("/usr/bin/x-terminal-emulator"))
        terminalCmd = "x-terminal-emulator";
    else if (wxFileExists("/usr/bin/gnome-terminal"))
        terminalCmd = "gnome-terminal";
    else if (wxFileExists("/usr/bin/konsole"))
        terminalCmd = "konsole";
    else if (wxFileExists("/usr/bin/xfce4-terminal"))
        terminalCmd = "xfce4-terminal";

    wxString cmdLine = terminalCmd + " -e \"" + isqlCmd + args + "\"";
    wxExecute(cmdLine, wxEXEC_ASYNC);
#endif
#endif
}


void MainFrame::OnMenuMaintenance(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    MaintenanceFrame* mf = MaintenanceFrame::findFrameFor(db);
    if (mf)
    {
        mf->Raise();
        return;
    }
    mf = new MaintenanceFrame(this, db);
    mf->Show();
}

void MainFrame::OnMenuRestore(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    RestoreFrame* rf = RestoreFrame::findFrameFor(db);
    if (rf)
    {
        rf->Raise();
        return;
    }
    rf = new RestoreFrame(this, db);
    rf->Show();
}

void MainFrame::OnMenuReconnect(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    if (!db->isConnected())
    {
        connect();
        return;
    }

    // Re-establish only the database attachment so open SQL editors (with any
    // unsaved SQL) and property windows remain open and cached metadata is not
    // reloaded unnecessarily (issue #862).
    reconnectDatabase(db.get(), this);
    updateStatusbarText();
}

void MainFrame::OnMenuConnectAs(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    // command should never be enabled when database is connected
    wxCHECK_RET(!db->isConnected(),
        "Can not connect to already connected database");

    DatabaseRegistrationDialog drd(this, _("Connect as..."), false, true);
    db->prepareTemporaryCredentials();
    drd.setDatabase(db);
    if (wxID_OK != drd.ShowModal() || !connect())
        db->resetCredentials();
}

void MainFrame::OnMenuConnect(wxCommandEvent& WXUNUSED(event))
{
    connect();
}

bool MainFrame::getAutoConnectDatabase()
{
    int value;
    if (config().getValue("DIALOG_ConfirmAutoConnect", value))
        return value == wxYES;
    // enable all commands to show the dialog when connection is needed
    return true;
}

bool MainFrame::tryAutoConnectDatabase()
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    return checkValidDatabase(db) && tryAutoConnectDatabase(db);
}

bool MainFrame::tryAutoConnectDatabase(DatabasePtr database)
{
    if (database->isConnected())
        return true;

    int res = showQuestionDialog(this, _("Do you want to connect to the database?"),
        _("The database is not connected. You first have to establish a connection before you can execute SQL statements or otherwise work with the database."),
        AdvancedMessageDialogButtonsYesNoCancel(_("C&onnect"), _("Do&n't connect")),
        config(), "DIALOG_ConfirmAutoConnect", _("Don't ask again, &always (don't) connect"));
    if (res == wxYES)
    {
        connect();
        updateStatusbarText();
    }
    return database->isConnected();
}

bool MainFrame::connect()
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return false;
    if (db->isConnected() || !connectDatabase(db.get(), this))
        return false;
    if (db->isConnected())
    {
        if (db->usesDifferentConnectionCharset())
        {
            DatabaseConfig dc(db.get(), config());
            if (dc.get("differentCharsetWarning", true))
            {
                if (wxNO == wxMessageBox(wxString::Format(
                    _("Database charset: %s\nis different from connection charset: %s.\n\nWould you like to be reminded next time?"),
                    db->getDatabaseCharset().c_str(),
                    db->getConnectionCharset().c_str()),
                    _("Warning"),
                    wxICON_QUESTION | wxYES_NO))
                {
                    dc.setValue("differentCharsetWarning", false);
                }
            }
        }
        treeMainM->Expand(treeMainM->GetSelection());
    }

    updateStatusbarText();
    Raise();
    Update();
    return true;
}

void MainFrame::OnMenuDisconnect(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    // give SQL editor windows with active transactions a chance to commit
    // or even cancel this action
    std::vector<BaseFrame*> frames(BaseFrame::getFrames());
    for (std::vector<BaseFrame*>::iterator it = frames.begin();
        it != frames.end(); it++)
    {
        ExecuteSqlFrame* esf = dynamic_cast<ExecuteSqlFrame*>(*it);
        if (esf && esf->getDatabase() == db.get() && !esf->canClose())
            return;
    }

    treeMainM->Freeze();
    try
    {
        db->disconnect();
    }
    catch (...)
    {
    }

    wxSafeYield();
    treeMainM->Thaw();
    updateStatusbarText();
}

void MainFrame::showGeneratorValue(Generator* g)
{
    if (g)
    {
        // make sure value is reloaded from database
        g->loadValue();
    }
}

void MainFrame::OnMenuShowGeneratorValue(wxCommandEvent& WXUNUSED(event))
{
    showGeneratorValue(dynamic_cast<Generator*>(treeMainM->getSelectedMetadataItem()));
}

void MainFrame::OnMenuSetGeneratorValue(wxCommandEvent& WXUNUSED(event))
{
    Generator* g = dynamic_cast<Generator*>(treeMainM->getSelectedMetadataItem());
    if (!g)
        return;

    URI uri("fr://edit_generator_value");
    uri.addParam(wxString::Format("parent_window=%p", this));
    uri.addParam(wxString::Format("object_handle=%lu", g->getHandle()));
    getURIProcessor().handleURI(uri);
}

void MainFrame::OnMenuShowAllGeneratorValues(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (checkValidDatabase(db))
        db->loadGeneratorValues();
}

void MainFrame::OnMenuCreateDomain(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateDomainStatement());
}

void MainFrame::OnMenuCreateException(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateExceptionStatement());
}

void MainFrame::OnMenuCreateFunction(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateFunctionSQLStatement());
}

void MainFrame::OnMenuCreateIndex(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateIndexStatement());
}

void MainFrame::OnMenuCreateGenerator(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateGeneratorStatement());
}

void MainFrame::OnMenuCreatePackage(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreatePackageStatement());
}

void MainFrame::OnMenuCreateProcedure(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateProcedureStatement());
}

void MainFrame::OnMenuCreateRole(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateRoleStatement());
}

void MainFrame::OnMenuCreateTable(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateTableStatement());
}

void MainFrame::OnMenuCreateGTTTable(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateGTTTableStatement());
}

void MainFrame::OnMenuCreateDMLTrigger(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateDMLTriggerStatement());
}

void MainFrame::OnMenuCreateDBTrigger(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateDBTriggerStatement());
}

void MainFrame::OnMenuCreateDDLTrigger(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateDDLTriggerStatement());
}

void MainFrame::OnMenuCreateUDF(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateUDFStatement());
}

void MainFrame::OnMenuCreateUser(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateUserStatement());
}

void MainFrame::OnMenuCreateView(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateViewStatement());
}

void MainFrame::OnMenuCreateObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item)
        return;

    MetadataItemCreateStatementVisitor csv;
    item->acceptVisitor(&csv);
    showCreateTemplate(csv.getStatement());
}

void MainFrame::OnMenuCreateCSVExternalTable(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateCSVExternalTableStatement());
}

void MainFrame::showCreateTemplate(const wxString& statement)
{
    // TODO: add a call for wizards. For example, we can have NewTableWizard which is a frame with grid in which
    // user can enter column data for new table (name, datatype, null option, collation, default, etc.) and also
    // enter a name for new table, etc. Wizard should return a bunch of DDL statements as a wxString which would we
    // pass to ExecSqlFrame.

    if (statement == wxEmptyString)
    {
        wxMessageBox(_("The feature is not yet available for this type of database objects."),
            _("Not yet implemented"), wxOK | wxICON_INFORMATION);
        return;
    }

    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase(db))
        return;

    showSql(this, wxEmptyString, db, statement);
}

void MainFrame::OnMenuCreateCollation(wxCommandEvent& WXUNUSED(event))
{
    showCreateTemplate(
        MetadataItemCreateStatementVisitor::getCreateCollationStatment());
}

void MainFrame::OnMenuAddColumn(wxCommandEvent& WXUNUSED(event))
{
    Table* t = dynamic_cast<Table*>(treeMainM->getSelectedMetadataItem());
    if (!t)
        return;

    URI uri("fr://add_field");
    uri.addParam(wxString::Format("parent_window=%p",this));
    uri.addParam(wxString::Format("object_handle=%lu", t->getHandle()));
    getURIProcessor().handleURI(uri);
}

void MainFrame::OnMenuToggleHideServers(wxCommandEvent& event)
{
    config().setValue("HideDisconnectedServers", event.IsChecked());
    // no need to call notifyAllServers() - DBH tree nodes observe the global
    // config objects themselves
}

void MainFrame::OnMenuToggleHideDatabases(wxCommandEvent& event)
{
    config().setValue("HideDisconnectedDatabases", event.IsChecked());
    // no need to call notifyAllServers() - DBH tree nodes observe the global
    // config objects themselves
}

void MainFrame::OnMenuToggleStatusBar(wxCommandEvent& event)
{
    wxStatusBar* s = GetStatusBar();
    if (!s)
        s = CreateStatusBar();

    bool show = event.IsChecked();
    config().setValue("showStatusBar", show);
    s->Show(show);
    SendSizeEvent();
}

void MainFrame::OnMenuToggleSearchBar(wxCommandEvent& event)
{
    bool show = event.IsChecked();
    config().setValue("showSearchBar", show);
    searchPanelSizerM->Show(searchPanelM, show, true);    // recursive
    searchPanelSizerM->Layout();
}

void MainFrame::performTreeSearch()
{
    if (!searchBoxM || !treeMainM)
        return;

    const wxString text = searchBoxM->GetValue();
    if (text.IsEmpty())
    {
        searchBoxM->SetForegroundColour(
            wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
        return;
    }

    if (treeMainM->findText(text))
        searchBoxM->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
    else
        searchBoxM->SetForegroundColour(*wxRED);
    wxStatusBar *sb = GetStatusBar();
    if (sb)
        sb->SetStatusText(_("Hit ENTER to focus the tree."));
}

void MainFrame::OnSearchTextChange(wxCommandEvent& WXUNUSED(event))
{
    if (!searchBoxM)
        return;
    if (searchBoxM->GetValue().IsEmpty())
    {
        timerSearchDebounceM.Stop();
        searchBoxM->SetForegroundColour(
            wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
        return;
    }
    timerSearchDebounceM.StartOnce(150);
}

void MainFrame::OnSearchDebounceTimer(wxTimerEvent& WXUNUSED(event))
{
    performTreeSearch();
}

void MainFrame::OnSearchBoxEnter(wxCommandEvent& WXUNUSED(event))
{
    if (timerSearchDebounceM.IsRunning())
    {
        timerSearchDebounceM.Stop();
        performTreeSearch();
    }
    wxString text = searchBoxM->GetValue();
    if (text.IsEmpty())
        return;
    // if it's a wildcard, add wildcard to the list...
    if (searchBoxM->GetForegroundColour() == *wxRED)
        searchBoxM->SetForegroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
    else
    {
        if (text.Find(wxChar('*')) != -1 || text.Find(wxChar('?')) != -1)
            searchBoxM->Append(text);
        else    // ...otherwise, add item's name to the list
            searchBoxM->Append(treeMainM->GetItemText(treeMainM->GetSelection()));
    }
    searchBoxM->SetValue(wxEmptyString);
    treeMainM->SetFocus();
    wxStatusBar *sb = GetStatusBar();
    if (sb)
        sb->SetStatusText(_("Item added to the list."));
}

void MainFrame::OnButtonSearchClick(wxCommandEvent& WXUNUSED(event))
{
    AdvancedSearchFrame *asf = new AdvancedSearchFrame(this, rootM->getServers());
    asf->Show();
}

void MainFrame::OnButtonPrevClick(wxCommandEvent& WXUNUSED(event))
{
    // move backward and search then
    wxTreeItemId id = treeMainM->GetSelection();
    if (id.IsOk())
    {
        treeMainM->SelectItem(treeMainM->getPreviousItem(id));
        treeMainM->findText(searchBoxM->GetValue(),false);
        if (id == treeMainM->GetSelection())
        {
            wxStatusBar *sb = GetStatusBar();
            if (sb)
                sb->SetStatusText(_("No more matches."));
        }
    }
}

void MainFrame::OnButtonNextClick(wxCommandEvent& WXUNUSED(event))
{
    // move forward and search then
    wxTreeItemId id = treeMainM->GetSelection();
    if (id.IsOk())
    {
        treeMainM->SelectItem(treeMainM->getNextItem(id));
        treeMainM->findText(searchBoxM->GetValue(), true);
        if (id == treeMainM->GetSelection())
        {
            wxStatusBar *sb = GetStatusBar();
            if (sb)
                sb->SetStatusText(_("No more matches."));
        }
    }
}

void MainFrame::OnMenuObjectProperties(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* m = treeMainM->getSelectedMetadataItem();
    if (!m)
        return;
    if (!tryAutoConnectDatabase())
        return;

    Column* c = dynamic_cast<Column*>(m);
    if (c)
    {
        // Return when we're dealing with a system column
        if (c->isSystem() || !c->getTable())
            return;

        URI uri("fr://edit_field");
        uri.addParam(wxString::Format("parent_window=%p", this));
        uri.addParam(wxString::Format("object_handle=%lu", c->getHandle()));

        getURIProcessor().handleURI(uri);
    }
    else
        MetadataItemPropertiesFrame::showPropertyPage(m);
}

void MainFrame::OnMenuObjectRefresh(wxCommandEvent& WXUNUSED(event))
{
    if (MetadataItem* mi = treeMainM->getSelectedMetadataItem())
    {
        if (!tryAutoConnectDatabase())
            return;

        // make sure notifyObservers() is called only once
        SubjectLocker lock(mi);

        mi->invalidate();
        mi->invalidateDescription();
        mi->notifyObservers();
    }
}

void MainFrame::OnMenuAlterObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    Procedure* p = dynamic_cast<Procedure*>(mi);
    if (p)
    {
        URI uri("fr://edit_procedure");
        uri.addParam(wxString::Format("parent_window=%p", this));
        uri.addParam(wxString::Format("object_handle=%lu", p->getHandle()));
        getURIProcessor().handleURI(uri);
        return;
    }

    User* u = dynamic_cast<User*>(mi);
    if (u)
    {
        URI uri("fr://edit_user");
        uri.addParam(wxString::Format("parent_window=%p", this));
        uri.addParam(wxString::Format("object_handle=%lu", u->getHandle()));
        getURIProcessor().handleURI(uri);
        return;
    }

    DatabasePtr db = getDatabase(mi);
    if (!db)
        return;

    wxString sql;
    if (Collation* c = dynamic_cast<Collation*>(mi))
        sql = c->getAlterSql();
    else if (View* v = dynamic_cast<View*>(mi))
        sql = v->getAlterSql();
        //        sql = v->getRebuildSql();
    else if (Trigger* t = dynamic_cast<Trigger*>(mi))
        sql = t->getAlterSql();
    else if (Domain* dm = dynamic_cast<Domain*>(mi))
        sql = dm->getAlterSqlTemplate();
    else if (Package* pk = dynamic_cast<Package*>(mi))
        sql = pk->getAlterSql();
    else if (FunctionSQL* fn = dynamic_cast<FunctionSQL*>(mi))
        sql = fn->getAlterSql();

    if (!sql.empty())
        showSql(this, wxString(_("Alter object")), db, sql);
}

void MainFrame::OnMenRebuildObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    DatabasePtr db = getDatabase(mi);
    if (!db)
        return;

    wxString sql;
    if (View* v = dynamic_cast<View*>(mi))
        sql = v->getRebuildSql();
    if (!sql.empty())
        showSql(this, wxString(_("Rebuild object")), db, sql);
}

void MainFrame::OnMenuRecreateDatabase(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;

    wxString msg(wxString::Format(
        _("Are you sure you wish to recreate the database \"%s\"?"),
        db->getName_().c_str()));
    wxString secondary;
    if (!db->isConnected())
        secondary = _("First a connection to the database will be established. You may need to enter the password.\n");
    secondary += _("The database will be dropped, and a new empty database will be created. All the data will be deleted, this is an irreversible action!");
    if (wxOK == showQuestionDialog(this, msg, secondary,
        AdvancedMessageDialogButtonsOkCancel(_("Recreate"))))
    {
        // it's unclear at this point whether the database does still exist
        // try to connect to it, and if that succeeds then drop it
        // ignore all errors along the way...
        try
        {
            if (!db->isConnected())
                connect();
            if (db->isConnected())
                db->drop();
        }
        catch(IBPP::Exception&) {}

        // use the dialog as some information (charset and page size) is
        // not necessarily available, and the user may want to change it too
        DatabaseRegistrationDialog drd(this, _("Recreate Database"), true);
        drd.setDatabase(db);
        if (drd.ShowModal() == wxID_OK)
            treeMainM->selectMetadataItem(db.get());
    }
}

void MainFrame::OnMenuDropDatabase(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db) || !tryAutoConnectDatabase(db))
        return;
    if (!confirmDropDatabase(db.get()))
        return;

    int result = wxMessageBox(
        _("Do you wish to keep the registration info?"),
        _("Dropping database: ") + db->getName_(),
        wxYES_NO | wxCANCEL | wxICON_ASTERISK);
    if (result == wxCANCEL)
        return;
    db->drop();
    if (result == wxNO)
        unregisterDatabase(db);
}

void MainFrame::OnMenuDropObject(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    if (!mi)
        return;
    DatabasePtr db = getDatabase(mi);
    if (!checkValidDatabase(db))
        return;
    if (!confirmDropItem(mi))
        return;

    // TODO: We could first check if there are some dependant objects,
    //       and offer the user to either drop dependencies, or drop those
    //       objects too.
    //       Then we should create a bunch of sql statements that do it.
    wxString stmt(mi->getDropSqlStatement());
    if (!stmt.empty())
        execSql(this, wxEmptyString, db, stmt, true);
}

//! create new ExecSqlFrame and attach database object to it
void MainFrame::OnMenuExecuteStatements(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase(db))
        return;

    showSql(this, wxString(_("Execute SQL statements")), db, wxEmptyString);
}

const wxString MainFrame::getName() const
{
    // with the SQL editors the window needs another size than the tree alone
    if (dockableM)
        return "MainFrameDocked";
    return sqlTabsM ? "MainFrameWithTabs" : "MainFrame";
}

void MainFrame::OnMenuUpdateUnRegisterServer(wxUpdateUIEvent& event)
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    event.Enable(s != 0 && !s->hasConnectedDatabase());
}

void MainFrame::OnMenuUpdateIfServerSelected(wxUpdateUIEvent& event)
{
    ServerPtr s = getServer(treeMainM->getSelectedMetadataItem());
    event.Enable(s != 0);
}

void MainFrame::OnMenuUpdateIfDatabaseConnected(wxUpdateUIEvent& event)
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    event.Enable(d != 0 && d->isConnected());
}

void MainFrame::OnMenuUpdateIfDatabaseConnectedOrAutoConnect(
    wxUpdateUIEvent& event)
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    event.Enable(d != 0 && (d->isConnected() || getAutoConnectDatabase()));
}

void MainFrame::OnMenuUpdateIfDatabaseNotConnected(wxUpdateUIEvent& event)
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    event.Enable(d != 0 && !d->isConnected());
}

void MainFrame::OnMenuUpdateIfDatabaseSelected(wxUpdateUIEvent& event)
{
    DatabasePtr d = getDatabase(treeMainM->getSelectedMetadataItem());
    event.Enable(d != 0);
}

void MainFrame::OnMenuUpdateIfMetadataItemHasChildren(wxUpdateUIEvent& event)
{
    MetadataItem* mi = treeMainM->getSelectedMetadataItem();
    event.Enable(mi != 0 && mi->getChildrenCount());
}

void MainFrame::OnMenuUpdateIfMasterPasswordCached(wxUpdateUIEvent& event)
{
    event.Enable(MasterPassword::hasMasterPassword());
}

bool MainFrame::confirmDropItem(MetadataItem* item)
{
    wxString msg(wxString::Format(
        _("Are you sure you wish to drop the %s %s?"),
        item->getTypeName().Lower().c_str(),
        item->getName_().c_str()));
    return wxOK == showQuestionDialog(this, msg,
        _("Once you drop the object it is permanently removed from database."),
        AdvancedMessageDialogButtonsOkCancel(_("&Drop")),
        config(), "DIALOG_ConfirmDrop", _("Always drop without asking"));
}

bool MainFrame::confirmDropDatabase(Database* db)
{
    wxString msg(wxString::Format(
        _("Are you sure you wish to drop database %s?"),
        db->getName_().c_str()));
    return wxOK == showQuestionDialog(this, msg,
        _("Once you drop the database, all data is lost."),
        AdvancedMessageDialogButtonsOkCancel(_("&Drop")));
}

bool MainFrame::openUnregisteredDatabase(const wxString& dbpath)
{
    DatabasePtr database(new Database());
    database->setPath(dbpath);
    database->setName_(Database::extractNameFromConnectionString(dbpath));

    wxString iscUser, iscPassword;
    if (!wxGetEnv("ISC_USER", &iscUser))
        iscUser = "SYSDBA";
    database->setUsername(iscUser);
    if (!wxGetEnv("ISC_PASSWORD", &iscPassword))
        iscPassword = wxEmptyString;
    database->setRawPassword(iscPassword);

    DatabaseRegistrationDialog drd(this, _("Database Connection Settings"));
    drd.setDatabase(database);
    if (drd.ShowModal() == wxID_OK)
    {
        rootM->addUnregisteredDatabase(database);
        treeMainM->selectMetadataItem(database.get());
        if (connectDatabase(database.get(), this))
            return true;
    }
    return false;
}

void MainFrame::OnSetFocus(wxFocusEvent& event)
{
    // fix an annoying bug where closing a MetadataItemPropertyFrame does
    // focus the main frame instead of its previously focused control
    if (menuEditorM && sqlTabsNotebookM)
    {
        if (wxWindow* page = sqlTabsNotebookM->GetCurrentPage())
            page->SetFocus();
    }
    else if (IsDescendant(mainPanelM))
        mainPanelM->SetFocus();
    event.Skip();
}

void MainFrame::executeSysTemplate(const wxString& name, MetadataItem* item,
    wxWindow* parentWindow)
{
    DatabasePtr database = getDatabase(item);
    if (!checkValidDatabase(database))
        return;
    if (!tryAutoConnectDatabase(database))
        return;

    wxString code;
    ProgressDialog pd(this, _("Processing template..."));
    CodeTemplateProcessor tp(item, parentWindow);
    tp.processTemplateFile(code, config().getSysTemplateFileName(name),
        item, &pd);
    handleTemplateOutput(tp, database, code);
}

void MainFrame::executeCodeTemplate(const wxFileName& fileName,
    MetadataItem* item, DatabasePtr database)
{
    wxString code;
    ProgressDialog pd(this, _("Processing template..."));
    CodeTemplateProcessor tp(item, this);
    tp.processTemplateFile(code, fileName, item, &pd);
    handleTemplateOutput(tp, database, code);
}

void MainFrame::handleTemplateOutput(TemplateProcessor& tp,
    DatabasePtr database, const wxString& code)
{
    if (getStringAsBoolean(tp.getVar("output.autoexec")))
        execSql(this, wxString(_("Execute SQL statements")),
            database, code, false);
    else
        showSql(this, wxString(_("Execute SQL statements")),
            database, code);
}

bool MainFrame::handleURI(URI& uri)
{
    if (uri.action == "create_trigger")
    {
        Relation* r = extractMetadataItemFromURI<Relation>(uri);
        wxWindow* w = getParentWindow(uri);
        if (!r || !w)
            return true;
        executeSysTemplate("create_trigger", r, w);
        return true;
    }
    else
        return false;
}

void MainFrame::OnMenuCompareSchemas(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    SchemaCompareDialog scd(this, db.get());
    scd.ShowModal();
}

void MainFrame::OnMenuSessionMonitor(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!db)
        return;
    SessionMonitorFrame* f = new SessionMonitorFrame(this, db);
    f->Show(true);
}

void MainFrame::OnMenuDatabaseMaintenanceDashboard(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!db)
        return;
    DatabaseMaintenanceDialog dmd(this, db.get());
    dmd.ShowModal();
}

void MainFrame::OnMenuBenchmarkTest(wxCommandEvent& WXUNUSED(event))
{
    // no connection to the selected database is needed: the benchmark
    // works in its own temporary database. Without a selected database,
    // this computer can be tested without a login.
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    BenchmarkDialog bd(this, db.get(), *benchmarkResultsM);
    bd.ShowModal();
}

void MainFrame::OnMenuVectorInstallerWizard(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!db)
        return;
    VectorInstallerWizard viw(this, db.get());
    viw.ShowModal();
}

void MainFrame::OnMenuSystemPrivilegeMatrix(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!db)
        return;
    SystemPrivilegeMatrixDialog spmd(this, db);
    spmd.ShowModal();
}

void MainFrame::OnMenuBackupScheduler(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!db)
        return;
    BackupSchedulerDialog bsd(this, db);
    bsd.ShowModal();
}

void MainFrame::OnMenuCopyCallSignature(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item) return;

    wxString sig = RoutineHelper::getRoutineCalltip(item);
    if (!sig.IsEmpty() && wxTheClipboard->Open())
    {
        wxTheClipboard->SetData(new wxTextDataObject(sig));
        wxTheClipboard->Close();
    }
}

void MainFrame::OnMenuGenerateExecuteTemplate(wxCommandEvent& WXUNUSED(event))
{
    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item) return;

    wxString sql = RoutineHelper::getRoutineExecutionTemplate(item);
    if (!sql.IsEmpty())
    {
        DatabasePtr db = getDatabase(item);
        ExecuteSqlFrame* eff = new ExecuteSqlFrame(this, -1, _("Routine Template"), db);
        eff->setSql(sql);
        eff->Show(true);
    }
}

void MainFrame::OnMenuInteractiveExecuteRoutine(wxCommandEvent& WXUNUSED(event))
{
    DatabasePtr db = getDatabase(treeMainM->getSelectedMetadataItem());
    if (!checkValidDatabase(db))
        return;
    if (!tryAutoConnectDatabase())
        return;

    MetadataItem* item = treeMainM->getSelectedMetadataItem();
    if (!item) return;

    ExecuteRoutineDialog erd(this, item);
    erd.ShowModal();
}
