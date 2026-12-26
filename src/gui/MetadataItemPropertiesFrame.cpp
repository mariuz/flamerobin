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
#include <wx/file.h>
#include <wx/filedlg.h>
#include <wx/platform.h>
#include <wx/tipwin.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>

#include <list>

#include "config/Config.h"
#include "core/ArtProvider.h"
#include "core/FRError.h"
#include "core/URIProcessor.h"
#include "engine/MetadataLoader.h"
#include "gui/EmbeddedContents.h"
#include "gui/EnvironmentMarker.h"
#include "gui/GUIURIHandlerHelper.h"
#include "gui/HtmlTemplateProcessor.h"
#include "gui/MetadataItemPropertiesFrame.h"
#include "gui/ProgressDialog.h"
#include "gui/PropertiesPaneHost.h"
#include "metadata/column.h"
#include "metadata/database.h"
#include "metadata/parameter.h"
#include "metadata/procedure.h"
#include "metadata/table.h"
#include "metadata/view.h"

//! MetadataItemPropertiesPanel class
class MetadataItemPropertiesPanel: public wxPanel, public Observer
{
private:
    enum { ptSummary, ptConstraints, ptDependencies, ptTriggers,
        ptTableIndices, ptDDL, ptPrivileges } pageTypeM;

    MetadataItem* objectM;
    // the database of objectM, observed for changes of its environment
    Database* databaseM = nullptr;
    bool htmlReloadRequestedM;
    bool focusAfterLoadM = false;
    PrintableHtmlWindow* html_window;

    // load page in idle handler, only request a reload in update()
    void requestLoadPage(bool showLoadingPage);
    void loadPage();

    // observer stuff
    virtual void subjectRemoved(Subject* subject);
    virtual void update(Subject* subject);
public:
    MetadataItemPropertiesPanel(wxWindow* parent,
        MetadataItem* object);
    virtual ~MetadataItemPropertiesPanel();

    MetadataItem* getObservedObject() const;
    MetadataItemPropertiesFrame* getParentFrame();
    void updateTabEnvironment();
    void focusContent();
    void focusContentLater();
    void requestFocus();

    void setPage(const wxString& type);
    void refresh();
private:
    // event handling
    void OnCloseFrame(wxCommandEvent& event);
    void OnHtmlCellHover(wxHtmlCellEvent &event);
    void OnIdle(wxIdleEvent& event);
    void OnRefresh(wxCommandEvent& event);
};

typedef std::list<MetadataItemPropertiesPanel*> MIPPanels;

static MIPPanels mipPanels;

// MetadataItemPropertiesPanel is hosted inside a wxAuiNotebook (notebookM of MetadataItemPropertiesFrame).
// The parent passed to wxPanel MUST be the wxAuiNotebook (or reparented to it) so that wxAuiNotebook
// can properly manage tab pages, layouts, and display without 0x0 clipping.
MetadataItemPropertiesPanel::MetadataItemPropertiesPanel(
        wxWindow* parent, MetadataItem* object)
    : wxPanel(parent, wxID_ANY), pageTypeM(ptSummary), objectM(object),
        htmlReloadRequestedM(false)
{
    wxASSERT(object);
    mipPanels.push_back(this);

    html_window = new PrintableHtmlWindow(this, wxID_ANY);
    if (MetadataItemPropertiesFrame* pf = getParentFrame())
        pf->SetTitle(object->getName_());

    wxBoxSizer* bSizer2 = new wxBoxSizer( wxVERTICAL );
    bSizer2->Add(html_window, 1, wxEXPAND, 0 );
    SetSizer( bSizer2 );
    Layout();

    wxAcceleratorEntry entries[4];
    entries[0].Set(wxACCEL_CMD, (int) 'W', wxID_CLOSE_FRAME);
    entries[1].Set(wxACCEL_CMD, (int) 'R', wxID_REFRESH);
    entries[2].Set(wxACCEL_CTRL, WXK_F4, wxID_CLOSE_FRAME);
    entries[3].Set(wxACCEL_NORMAL, WXK_F5, wxID_REFRESH);

    wxAcceleratorTable acct(4, entries);
    SetAcceleratorTable(acct);

    Connect(wxID_CLOSE_FRAME, wxEVT_COMMAND_MENU_SELECTED,
        wxCommandEventHandler(MetadataItemPropertiesPanel::OnCloseFrame));
    Connect(wxID_ANY, wxEVT_COMMAND_HTML_CELL_HOVER,
        wxHtmlCellEventHandler(MetadataItemPropertiesPanel::OnHtmlCellHover));
    Connect(wxID_REFRESH, wxEVT_COMMAND_MENU_SELECTED,
        wxCommandEventHandler(MetadataItemPropertiesPanel::OnRefresh));

    // request initial rendering
    requestLoadPage(true);
    objectM->attachObserver(this, true);

    if (DatabasePtr db = object->getDatabase())
    {
        databaseM = db.get();
        // does nothing if the database is the object itself
        databaseM->attachObserver(this, false);
    }
}

MetadataItemPropertiesPanel::~MetadataItemPropertiesPanel()
{
    mipPanels.remove(this);
}

MetadataItem* MetadataItemPropertiesPanel::getObservedObject() const
{
    return objectM;
}

//! defer (possibly expensive) creation and display of html page to idle time
void MetadataItemPropertiesPanel::requestLoadPage(bool showLoadingPage)
{
    if (!htmlReloadRequestedM)
    {
        if (showLoadingPage)
        {
            html_window->LoadFile(config().getHtmlTemplatesPath()
                + "ALLloading.html");
        }

        Connect(wxID_ANY, wxEVT_IDLE,
            wxIdleEventHandler(MetadataItemPropertiesPanel::OnIdle));
        htmlReloadRequestedM = true;
        ::wxWakeUpIdle();
    }
}

//! determine the path, load and display html page
void MetadataItemPropertiesPanel::loadPage()
{
    wxString fileName = config().getHtmlTemplatesPath();
    switch (pageTypeM)
    {
        case ptSummary:
            fileName += objectM->getTypeName() + ".html";
            break;
        case ptConstraints:
            fileName += objectM->getTypeName() + "constraints.html";
            break;
        case ptTriggers:
            fileName += objectM->getTypeName() + "triggers.html";
            break;
        case ptPrivileges:
            fileName += objectM->getTypeName() + "privileges.html";
            break;
        case ptTableIndices:
            fileName += "TABLEindices.html";
            break;
        case ptDependencies:
            fileName += "dependencies.html";
            break;
        case ptDDL:
            fileName += "DDL.html";
            break;
    }

    wxBusyCursor bc;

    // start a transaction for metadata loading and lock the object
    DatabasePtr db = objectM->getDatabase();
    if (Database* d = dynamic_cast<Database*>(objectM))
        d->loadProperties();
    MetadataLoaderTransaction tr((db) ? db->getMetadataLoader() : 0);
    SubjectLocker lock(objectM);

    bool restoreFocus = focusAfterLoadM;
    focusAfterLoadM = false;

    {
        ProgressDialog pd(wxGetTopLevelParent(this), _("Processing template..."));
        pd.doShow();

        wxString htmlpage;
        HtmlTemplateProcessor tp(objectM, this);
        try
        {
            tp.processTemplateFile(htmlpage, fileName, 0, &pd);
        }
        catch (const std::exception& e)
        {
            pd.doHide();
            wxMessageBox(wxString::FromUTF8(e.what()), _("Error Loading Properties"),
                wxOK | wxICON_WARNING, this);
            return;
        }
        HtmlTemplateProcessor::applyDarkModeIfNeeded(htmlpage);

        pd.SetTitle(_("Rendering page..."));

        wxWindowUpdateLocker freeze(html_window);
        int x = 0, y = 0;
        html_window->GetViewStart(&x, &y);         // save scroll position
        html_window->setPageSource(htmlpage);
        html_window->Scroll(x, y);                 // restore scroll position

        // set title
        if (MetadataItemPropertiesFrame* pf = getParentFrame())
        {
            pf->setTabTitle(this, objectM->getName_() + ": "
                + html_window->GetOpenedPageTitle());
        }
    }

    // ProgressDialog takes focus while loading and does not return it to the
    // page on close; restore focus once the dialog is destroyed (#892).
    if (restoreFocus)
        focusContentLater();
}

void MetadataItemPropertiesPanel::focusContent()
{
    if (html_window)
        html_window->focusContent();
    else
        SetFocus();
}

void MetadataItemPropertiesPanel::focusContentLater()
{
    wxWeakRef<MetadataItemPropertiesPanel> self(this);
    CallAfter([self]()
        {
            if (!self)
                return;
            MetadataItemPropertiesFrame* pf = self->getParentFrame();
            if (!pf || pf->isDestroyed() || pf->getActivePanel() != self)
                return;
            wxTopLevelWindow* top = dynamic_cast<wxTopLevelWindow*>(
                wxGetTopLevelParent(self));
            if (!top || !top->IsShown() || !top->IsActive())
                return;
            self->focusContent();
        });
}

void MetadataItemPropertiesPanel::requestFocus()
{
    if (htmlReloadRequestedM)
        focusAfterLoadM = true;
    else
        focusContentLater();
}

//! closes window if observed object gets removed (disconnecting, dropping, etc)
void MetadataItemPropertiesPanel::subjectRemoved(Subject* subject)
{
    if (subject == databaseM)
        databaseM = nullptr;
    // main observed object is getting destroyed
    if (subject == objectM)
    {
        objectM = 0;
        if (MetadataItemPropertiesFrame* f = getParentFrame())
            f->removePanel(this);
    }
}

MetadataItemPropertiesFrame* MetadataItemPropertiesPanel::getParentFrame()
{
    for (wxWindow* w = GetParent(); w; w = w->GetParent())
    {
        if (MetadataItemPropertiesFrame* f =
            dynamic_cast<MetadataItemPropertiesFrame*>(w))
        {
            return f;
        }
        // in a pane of the main window the frame is no parent any more
        if (EmbeddedContents* contents = dynamic_cast<EmbeddedContents*>(w))
        {
            return dynamic_cast<MetadataItemPropertiesFrame*>(
                contents->getOwnerFrame());
        }
    }
    return 0;
}

void MetadataItemPropertiesPanel::updateTabEnvironment()
{
    if (!databaseM)
        return;
    if (MetadataItemPropertiesFrame* pf = getParentFrame())
        pf->setTabEnvironment(this, databaseM->getEnvironmentProfile());
}

void MetadataItemPropertiesPanel::setPage(const wxString& type)
{
    if (type == "constraints")
        pageTypeM = ptConstraints;
    else if (type == "dependencies")
        pageTypeM = ptDependencies;
    else if (type == "triggers")
        pageTypeM = ptTriggers;
    else if (type == "indexes" || type == "indices")
        pageTypeM = ptTableIndices;
    else if (type == "ddl")
        pageTypeM = ptDDL;
    else if (type == "privileges")
        pageTypeM = ptPrivileges;
    // add more page types here when needed
    else
        pageTypeM = ptSummary;
    requestLoadPage(true);
}

//! recreate html page if something changes
void MetadataItemPropertiesPanel::update(Subject* subject)
{
    if (!objectM)
        return;
    if (databaseM && subject == databaseM)
    {
        updateTabEnvironment();
        // the page only depends on its own object
        if (objectM != databaseM)
            return;
    }

    Database* db = dynamic_cast<Database*>(objectM);
    if (db && !db->isConnected())
    {
        objectM = 0;
        if (MetadataItemPropertiesFrame* f = getParentFrame())
            f->Close();

            // MB: This code used to use:
            //f->removePanel(this);
            // which would allow us to mix property pages from different
            // databases in the same Frame, but there are some mysterious
            // reasons why it causes heap corruption with MSVC

        return;
    }

    // if table or view columns change, we need to reattach
    if (objectM->getType() == ntTable || objectM->getType() == ntView)  // also observe columns
    {
        Relation* r = dynamic_cast<Relation*>(objectM);
        if (!r)
            return;

        SubjectLocker locker(r);
        r->ensureChildrenLoaded();
        for (ColumnPtrs::iterator it = r->begin(); it != r->end(); ++it)
            (*it)->attachObserver(this, false);
    }

    // if description of procedure params change, we need to reattach
    if (objectM->getType() == ntProcedure)
    {
        Procedure* p = dynamic_cast<Procedure*>(objectM);
        if (!p)
            return;

        SubjectLocker locker(p);
        p->ensureChildrenLoaded();
        for (ParameterPtrs::iterator it = p->begin(); it != p->end(); ++it)
            (*it)->attachObserver(this, false);
    }

    if (objectM->getType() == ntIndex)
    {
        Index* i = dynamic_cast<Index*>(objectM);
        if (!i)
            return;
        SubjectLocker locker(i);
        i->ensurePropertiesLoaded();
    }
    // with this set to false updates to the same page do not show the
    // "Please wait while the data is being loaded..." temporary page
    // this results in less flicker, but may also seem less responsive
    if (!htmlReloadRequestedM)
        requestLoadPage(false);
}

void MetadataItemPropertiesPanel::OnCloseFrame(wxCommandEvent& WXUNUSED(event))
{
    if (MetadataItemPropertiesFrame* f = getParentFrame())
        f->removePanel(this);
}

void MetadataItemPropertiesPanel::OnHtmlCellHover(wxHtmlCellEvent& event)
{
    wxHtmlCell* c = event.GetCell();
    if (!c)
        return;
    wxHtmlLinkInfo* lnk = c->GetLink();
    if (!lnk)
        return;

    wxString addr = lnk->GetHref();
    URI uri(addr);
    if (uri.protocol == "info")    // special
    {
        //      GetStatusBar()->SetStatusText(uri.action);
        static wxTipWindow* tw;
        if (tw) {
            tw->Close();
        }
        // I'm having a hard time trying to convert this to screen coordinates
        // since parent's coords cannot be retrieved(?)
        //wxRect r(c->GetPosX(), c->GetPosY(), c->GetWidth(), c->GetHeight());

        // M.B. So I decided to use a 21x9 box around the mouse
        wxRect r(::wxGetMousePosition().x - 10, ::wxGetMousePosition().y - 4,
            21, 9);

        tw = new wxTipWindow(this, uri.action, 100, &tw);
        tw->SetBoundingRect(r);
    }
}

void MetadataItemPropertiesPanel::OnIdle(wxIdleEvent& WXUNUSED(event))
{
    Disconnect(wxID_ANY, wxEVT_IDLE);
    wxBusyCursor bc;
    loadPage();
    htmlReloadRequestedM = false;
}

void MetadataItemPropertiesPanel::refresh()
{
    if (objectM)
        objectM->invalidate();
    // with this set to false updates to the same page do not show the
    // "Please wait while the data is being loaded..." temporary page
    // this results in less flicker, but may also seem less responsive
    requestLoadPage(false);
}

void MetadataItemPropertiesPanel::OnRefresh(wxCommandEvent& WXUNUSED(event))
{
    refresh();
    requestFocus();
}

// TODO: replace this with a nice generic property page icon for all types
wxIcon getMetadataItemIcon(NodeType type)
{
    wxSize sz(32, 32);
    switch (type)
    {
        case ntColumn:
            return wxArtProvider::GetIcon(ART_Column, wxART_OTHER, sz);
        case ntDatabase:
            return wxArtProvider::GetIcon(ART_DatabaseConnected, wxART_OTHER, sz);
        case ntDomain:
            return wxArtProvider::GetIcon(ART_Domain, wxART_OTHER, sz);
        case ntSysDomain:
            return wxArtProvider::GetIcon(ART_SystemDomain, wxART_OTHER, sz);
        case ntFunctionSQL:
            return wxArtProvider::GetIcon(ART_Function, wxART_OTHER, sz);
        case ntUDF:
            return wxArtProvider::GetIcon(ART_Function, wxART_OTHER, sz);
        case ntGenerator:
            return wxArtProvider::GetIcon(ART_Generator, wxART_OTHER, sz);
// TODO: replace package art
        case ntPackage: 
            return wxArtProvider::GetIcon(ART_Procedure, wxART_OTHER, sz);
        case ntProcedure:
            return wxArtProvider::GetIcon(ART_Procedure, wxART_OTHER, sz);
        case ntPublication:
            return wxArtProvider::GetIcon(ART_Table, wxART_OTHER, sz);
        case ntServer:
            return wxArtProvider::GetIcon(ART_Server, wxART_OTHER, sz);
        case ntSysTable:
            return wxArtProvider::GetIcon(ART_SystemTable, wxART_OTHER, sz);
        case ntTable:
            return wxArtProvider::GetIcon(ART_Table, wxART_OTHER, sz);
        case ntDMLTrigger:
            return wxArtProvider::GetIcon(ART_Trigger, wxART_OTHER, sz);
        case ntView:
            return wxArtProvider::GetIcon(ART_View, wxART_OTHER, sz);
        default:
            break;
    }
    return wxArtProvider::GetIcon(ART_FlameRobin, wxART_OTHER, sz);
}

//! MetadataItemPropertiesFrame class
MetadataItemPropertiesFrame::MetadataItemPropertiesFrame(wxWindow* parent,
        MetadataItem* object)
    : BaseFrame(parent, wxID_ANY, wxEmptyString)
{
    embeddedM = PropertiesPaneHost::get() != nullptr;
    // we need to store this right now, since we might lose the object later
    setStorageName(object);

    wxStatusBar* sb = CreateStatusBar();

    DatabasePtr db = object->getDatabase();
    if (db)  // server property page doesn't have a database, so don't crash
        sb->SetStatusText(db->getConnectionInfoString());
    else
        sb->SetStatusText(object->getName_());

    if (db && (embeddedM || config().get("linksOpenInTabs", true)))
    {
        SetIcon(wxArtProvider::GetIcon(ART_DatabaseConnected,
            wxART_FRAME_ICON));
        databaseNameM = db->getName_();
    }
    else  // when linksOpenInTabs, only the server node
    {
        SetIcon(getMetadataItemIcon(object->getType()));
    }

    contentsM = new EmbeddedContents(this);
    notebookM = new wxAuiNotebook(contentsM, wxID_ANY, wxDefaultPosition,
        wxDefaultSize, wxAUI_NB_DEFAULT_STYLE | wxAUI_NB_WINDOWLIST_BUTTON
        | wxAUI_NB_TAB_EXTERNAL_MOVE | wxNO_BORDER);
    wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(notebookM, 1, wxEXPAND);
    contentsM->SetSizer(sizer);

    if (!embeddedM)
    {
        auiManagerM.SetManagedWindow(this);
        auiManagerM.AddPane(contentsM,
            wxAuiPaneInfo().CenterPane().PaneBorder(false));
        auiManagerM.Update();
    }

    wxAcceleratorEntry entries[4];
    entries[0].Set(wxACCEL_CMD, (int) 'W', wxID_CLOSE_FRAME);
    entries[1].Set(wxACCEL_CMD, (int) 'R', wxID_REFRESH);
    entries[2].Set(wxACCEL_CTRL, WXK_F4, wxID_CLOSE_FRAME);
    entries[3].Set(wxACCEL_NORMAL, WXK_F5, wxID_REFRESH);
    wxAcceleratorTable acct(4, entries);
    // in a pane the contents get the keys, and send the commands here
    if (embeddedM)
        contentsM->SetAcceleratorTable(acct);
    else
        SetAcceleratorTable(acct);

    Connect(wxEVT_COMMAND_AUINOTEBOOK_PAGE_CLOSE, wxAuiNotebookEventHandler(
        MetadataItemPropertiesFrame::OnNotebookPageClose), NULL, this);
    Connect(wxEVT_COMMAND_AUINOTEBOOK_PAGE_CHANGED, wxAuiNotebookEventHandler(
        MetadataItemPropertiesFrame::OnNotebookPageChanged), NULL, this);
    Connect(wxID_CLOSE_FRAME, wxEVT_COMMAND_MENU_SELECTED,
        wxCommandEventHandler(MetadataItemPropertiesFrame::OnClosePage), NULL, this);
    Connect(wxID_CLOSE, wxEVT_COMMAND_MENU_SELECTED,
        wxCommandEventHandler(MetadataItemPropertiesFrame::OnClosePage), NULL, this);
    Connect(wxID_REFRESH, wxEVT_COMMAND_MENU_SELECTED,
        wxCommandEventHandler(MetadataItemPropertiesFrame::OnRefresh), NULL, this);
    Bind(frEVT_HTML_SWITCH_TAB,
        &MetadataItemPropertiesFrame::OnSwitchTab, this);
    Connect(wxEVT_CHAR_HOOK,
        wxKeyEventHandler(MetadataItemPropertiesFrame::OnCharHook), NULL, this);
}

MetadataItemPropertiesFrame::~MetadataItemPropertiesFrame()
{
    if (!embeddedM)
        auiManagerM.UnInit();
}

bool MetadataItemPropertiesFrame::Show(bool show)
{
    if (!embeddedM)
        return BaseFrame::Show(show);

    PropertiesPaneHost* host = PropertiesPaneHost::get();
    if (!show || !host)
        return false;
    if (!embeddedShownM)
    {
        embeddedShownM = true;
        host->addPropertiesPane(contentsM, GetTitle());
    }
    else
        host->showPropertiesPane(contentsM);
    return true;
}

void MetadataItemPropertiesFrame::SetTitle(const wxString& title)
{
    BaseFrame::SetTitle(title);
    if (embeddedShownM)
    {
        if (PropertiesPaneHost* host = PropertiesPaneHost::get())
            host->setPropertiesPaneCaption(contentsM, title);
    }
}

void MetadataItemPropertiesFrame::Raise()
{
    if (embeddedShownM)
    {
        if (PropertiesPaneHost* host = PropertiesPaneHost::get())
        {
            host->showPropertiesPane(contentsM);
            return;
        }
    }
    BaseFrame::Raise();
}

bool MetadataItemPropertiesFrame::Destroy()
{
    if (embeddedShownM)
    {
        if (PropertiesPaneHost* host = PropertiesPaneHost::get())
            host->removePropertiesPane(contentsM);
        if (contentsM->GetParent() != this)
            contentsM->Reparent(this);
        embeddedShownM = false;
    }
    return BaseFrame::Destroy();
}

/*static*/ MetadataItemPropertiesPanel*
MetadataItemPropertiesFrame::openNewPropertyPageInFrame(MetadataItem* object)
{
    MetadataItemPropertiesFrame* mf = new MetadataItemPropertiesFrame(
        wxTheApp->GetTopWindow(), object);
    MetadataItemPropertiesPanel* mpp = new MetadataItemPropertiesPanel(mf->notebookM,
        object);

    mf->showPanel(mpp, object->getName_());
    return mpp;
}

/*static*/ MetadataItemPropertiesPanel*
MetadataItemPropertiesFrame::openNewPropertyPageInTab(MetadataItem* object,
    MetadataItemPropertiesFrame* parentFrame)
{
    // find frame showing the same database
    MetadataItemPropertiesFrame* mf = 0;
    if (object)
    {
        DatabasePtr db = object->getDatabase();
        if (db)
        {
            for (MIPPanels::iterator it = mipPanels.begin();
                it != mipPanels.end(); ++it)
            {
                MetadataItem* mi = (*it)->getObservedObject();
                if (mi && mi->getDatabase() == db)
                {
                    mf = (*it)->getParentFrame();
                    if (parentFrame == 0 || parentFrame == mf)
                        break;
                }
            }
        }
    }
    if (!mf)
        return openNewPropertyPageInFrame(object);

    MetadataItemPropertiesPanel* mpp = new MetadataItemPropertiesPanel(mf->notebookM,
        object);
    mf->showPanel(mpp, object->getName_());
    return mpp;
}

/*static*/ MetadataItemPropertiesPanel*
MetadataItemPropertiesFrame::showPropertyPage(MetadataItem* object)
{
    if (object)
    {
        for (MIPPanels::iterator it = mipPanels.begin();
            it != mipPanels.end(); ++it)
        {
            if ((*it)->getObservedObject() == object)
            {
                if (MetadataItemPropertiesFrame* mf = (*it)->getParentFrame())
                    mf->showPanel(*it, object->getName_());
                return *it;
            }
        }
    }

    // in panes, the pages of a database are tabs of one pane
    if (config().get("linksOpenInTabs", true) || PropertiesPaneHost::get())
        return openNewPropertyPageInTab(object, 0);
    return openNewPropertyPageInFrame(object);
}

const wxRect MetadataItemPropertiesFrame::getDefaultRect() const
{
    return wxRect(-1, -1, 600, 420);
}

const wxString MetadataItemPropertiesFrame::getName() const
{
    return "MIPFrame";
}

const wxString MetadataItemPropertiesFrame::getStorageName() const
{
    // the hidden frame of a pane has no position and size worth keeping
    if (embeddedM)
        return wxString();
    return storageNameM;
}

void MetadataItemPropertiesFrame::removePanel(
    MetadataItemPropertiesPanel* panel)
{
    int pg = notebookM->GetPageIndex(panel);
    if (pg == wxNOT_FOUND)
        return;

    notebookM->DeletePage(pg);
    if (notebookM->GetPageCount() < 1)
        Close();
}

void MetadataItemPropertiesFrame::setStorageName(MetadataItem* object)
{
    StorageGranularity g;
    if (!config().getValue("MetadataFrameStorageGranularity", g))
        g = sgFrame;
    if (config().get("linksOpenInTabs", true))
        g = sgFrame;

    switch (g)
    {
        case sgFrame:
            storageNameM = getName();
            break;
        case sgObjectType:
            storageNameM = getName() + Config::pathSeparator
                + object->getTypeName();
            break;
        case sgObject:
            storageNameM = getName() + Config::pathSeparator
                + object->getItemPath();
            break;
        default:
            storageNameM = "";
            break;
    }
}

void MetadataItemPropertiesFrame::setTabTitle(
    MetadataItemPropertiesPanel* panel, const wxString& title)
{
    int pg = notebookM->GetPageIndex(panel);
    if (pg == wxNOT_FOUND)
        return;
    notebookM->SetPageText(pg, title);
}

void MetadataItemPropertiesFrame::setTabEnvironment(
    MetadataItemPropertiesPanel* panel, const wxString& profile)
{
    int pg = notebookM->GetPageIndex(panel);
    if (pg == wxNOT_FOUND)
        return;
    // the marker can be turned off in the preferences (#864)
    const wxString shown(config().get("ShowEnvironmentInTabs", true)
        ? profile : wxString());
    notebookM->SetPageBitmap(pg, getEnvironmentTabIcon(shown));
    notebookM->SetPageToolTip(pg, getEnvironmentName(shown));
}

void MetadataItemPropertiesFrame::showPanel(MetadataItemPropertiesPanel* panel,
    const wxString& title)
{
    if (panel && panel->GetParent() != notebookM)
        panel->Reparent(notebookM);

    int pg = notebookM->GetPageIndex(panel);
    if (pg == wxNOT_FOUND)
    {
        notebookM->AddPage(panel, title, true);
        if (panel)
            panel->updateTabEnvironment();
    }
    else
        notebookM->SetSelection(pg);

    Show();
    Raise();

    if (panel)
        panel->requestFocus();
}

// when last tab is closed, close the frame
void MetadataItemPropertiesFrame::OnNotebookPageClose(
    wxAuiNotebookEvent& event)
{
    // seems that page count returns pages before event not after
    // probably because event can be Vetoed
    if (notebookM->GetPageCount() < 2)
    {
        if (embeddedM)
        {
            // closing removes the pane and reparents notebookM, not while
            // notebookM still handles the click on the tab
            event.Veto();
            wxWeakRef<MetadataItemPropertiesFrame> self(this);
            CallAfter([self]()
                {
                    if (self && !self->isDestroyed())
                        self->Close();
                });
            return;
        }
        Close();
    }
}

// when last tab is closed, close the frame
void MetadataItemPropertiesFrame::OnNotebookPageChanged(
    wxAuiNotebookEvent& event)
{
    int sel = event.GetSelection();
    if (sel == wxNOT_FOUND)
        return;
    if (databaseNameM.empty())
        SetTitle(notebookM->GetPageText(sel));
    else
        SetTitle(databaseNameM + " - " + notebookM->GetPageText(sel));
}

MetadataItemPropertiesPanel* MetadataItemPropertiesFrame::getActivePanel() const
{
    if (!notebookM)
        return 0;
    int sel = notebookM->GetSelection();
    if (sel == wxNOT_FOUND)
        return 0;
    return dynamic_cast<MetadataItemPropertiesPanel*>(notebookM->GetPage(sel));
}

void MetadataItemPropertiesFrame::refreshActivePage()
{
    if (MetadataItemPropertiesPanel* panel = getActivePanel())
        panel->refresh();
}

void MetadataItemPropertiesFrame::closeActivePage()
{
    if (MetadataItemPropertiesPanel* panel = getActivePanel())
        removePanel(panel);
}

void MetadataItemPropertiesFrame::advancePage(bool forward)
{
    if (!notebookM || notebookM->GetPageCount() < 2)
        return;
    notebookM->AdvanceSelection(forward);
    if (MetadataItemPropertiesPanel* panel = getActivePanel())
        panel->focusContentLater();
}

void MetadataItemPropertiesFrame::OnRefresh(wxCommandEvent& WXUNUSED(event))
{
    refreshActivePage();
}

void MetadataItemPropertiesFrame::OnClosePage(wxCommandEvent& WXUNUSED(event))
{
    closeActivePage();
}

void MetadataItemPropertiesFrame::OnSwitchTab(wxCommandEvent& event)
{
    advancePage(event.GetInt() != 0);
}

void MetadataItemPropertiesFrame::OnCharHook(wxKeyEvent& event)
{
    int key = event.GetKeyCode();
    int mods = event.GetModifiers();

    if ((key == WXK_F5 && (mods == wxMOD_NONE || mods == wxMOD_CONTROL || mods == wxMOD_CMD)) ||
        ((key == 'R' || key == 'r') && (mods == wxMOD_CMD || mods == wxMOD_CONTROL)))
    {
        refreshActivePage();
        return;
    }
    else if (((key == 'W' || key == 'w') && (mods == wxMOD_CMD || mods == wxMOD_CONTROL)) ||
             (key == WXK_F4 && mods == wxMOD_CONTROL))
    {
        closeActivePage();
        return;
    }
    else if ((key == WXK_TAB && (mods == wxMOD_RAW_CONTROL || mods == (wxMOD_RAW_CONTROL | wxMOD_SHIFT))) ||
             ((key == WXK_PAGEDOWN || key == WXK_PAGEUP) && mods == wxMOD_RAW_CONTROL))
    {
        bool forward = (key == WXK_TAB) ? (mods == wxMOD_RAW_CONTROL) : (key == WXK_PAGEDOWN);
        advancePage(forward);
        return;
    }

    event.Skip();
}

//! PageHandler class
class PageHandler: public URIHandler, private GUIURIHandlerHelper
{
public:
    PageHandler() {};
    bool handleURI(URI& uri);
private:
    static const PageHandler handlerInstance;   // singleton; registers itself on creation.
};
const PageHandler PageHandler::handlerInstance;

bool PageHandler::handleURI(URI& uri)
{
    if (uri.action != "page")
        return false;

    MetadataItemPropertiesPanel* mpp = dynamic_cast<
        MetadataItemPropertiesPanel*>(getParentWindow(uri));
    if (!mpp)
        return true;

    if (uri.getParam("target") == "new")
    {
        mpp = MetadataItemPropertiesFrame::openNewPropertyPageInFrame(
            mpp->getObservedObject());
    }
    else if (uri.getParam("target") == "new_tab")
    {
        mpp = MetadataItemPropertiesFrame::openNewPropertyPageInTab(
            mpp->getObservedObject(), mpp->getParentFrame());
    }

    mpp->setPage(uri.getParam("type"));
    //frameManager().rebuildMenu();
    return true;
}

//! PropertiesHandler class
class PropertiesHandler: public URIHandler, private GUIURIHandlerHelper
{
public:
    PropertiesHandler() {};
    bool handleURI(URI& uri);
private:
    static const PropertiesHandler handlerInstance; // singleton; registers itself on creation.
};
const PropertiesHandler PropertiesHandler::handlerInstance;

bool PropertiesHandler::handleURI(URI& uri)
{
    if (uri.action != "properties")
        return false;

    MetadataItemPropertiesPanel* parent = dynamic_cast<
        MetadataItemPropertiesPanel*>(getParentWindow(uri));
    if (!parent)
        return true;
    DatabasePtr db = parent->getObservedObject()->getDatabase();
    if (!db)
        return true;
    NodeType n = getTypeByName(uri.getParam("object_type"));
    MetadataItem* object = db->findByNameAndType(n,
        uri.getParam("object_name"));
    if (!object)
    {
        ::wxMessageBox(
            _("Cannot find destination object\nThis should never happen."),
            _("Error"), wxICON_ERROR);
        return true;
    }

    if (uri.getParam("target") == "new_tab")
    {
        MetadataItemPropertiesFrame::openNewPropertyPageInTab(object,
            parent->getParentFrame());
    }
    else if (uri.getParam("target") == "new")
        MetadataItemPropertiesFrame::openNewPropertyPageInFrame(object);
    else 
        MetadataItemPropertiesFrame::showPropertyPage(object);
    return true;
}

//! RefreshPageHandler class
class RefreshPageHandler: public URIHandler, private GUIURIHandlerHelper
{
public:
    RefreshPageHandler() {};
    bool handleURI(URI& uri);
private:
    static const RefreshPageHandler handlerInstance;
};
const RefreshPageHandler RefreshPageHandler::handlerInstance;

bool RefreshPageHandler::handleURI(URI& uri)
{
    if (uri.action == "refresh")
    {
        MetadataItemPropertiesPanel* mpp = dynamic_cast<
            MetadataItemPropertiesPanel*>(getParentWindow(uri));
        if (mpp)
        {
            mpp->refresh();
            return true;
        }
        return false;
    }
    else if (uri.action == "close_frame" || uri.action == "close_page")
    {
        MetadataItemPropertiesPanel* mpp = dynamic_cast<
            MetadataItemPropertiesPanel*>(getParentWindow(uri));
        if (mpp)
        {
            wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_CLOSE_FRAME);
            mpp->ProcessWindowEvent(evt);
            return true;
        }
        return false;
    }
    return false;
}

