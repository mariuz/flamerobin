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

// Tests EmbeddedContents event forwarding and host discovery for dockable
// panes and SQL editor tabs (discussion #841, PR #853).

#include <cstdlib>
#include <iostream>

#include <wx/wx.h>

#include "gui/EmbeddedContents.h"
#include "gui/PropertiesPaneHost.h"
#include "gui/SqlEditorHost.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

class MockHostFrame: public wxFrame, public SqlEditorHost,
    public PropertiesPaneHost
{
public:
    bool sqlTabsEnabled = false;
    bool dockableEnabled = false;
    int hostButtonEvents = 0;
    int hostChildFocusEvents = 0;
    int resetLayoutCalls = 0;
    int advanceForwardCalls = 0;
    int advanceBackwardCalls = 0;

    MockHostFrame()
        : wxFrame(nullptr, wxID_ANY, "host")
    {
        Bind(wxEVT_BUTTON, [this](wxCommandEvent& event)
            {
                ++hostButtonEvents;
                event.Skip();
            });
        Bind(wxEVT_CHILD_FOCUS, [this](wxChildFocusEvent& event)
            {
                ++hostChildFocusEvents;
                event.Skip();
            });
    }

    virtual bool showsSqlEditorsAsTabs() const override
    {
        return sqlTabsEnabled;
    }
    virtual void addSqlEditor(ExecuteSqlFrame*, wxWindow*) override {}
    virtual void removeSqlEditor(ExecuteSqlFrame*, wxWindow*) override {}
    virtual void selectSqlEditor(wxWindow*) override {}
    virtual void advanceSqlEditor(bool forward) override
    {
        if (forward)
            ++advanceForwardCalls;
        else
            ++advanceBackwardCalls;
    }
    virtual void setSqlEditorTitle(wxWindow*, const wxString&,
        const wxString&) override {}
    virtual void setSqlEditorEnvironment(wxWindow*,
        const wxString&) override {}
    virtual bool hasDockablePanes() const override
    {
        return sqlTabsEnabled && dockableEnabled;
    }
    virtual void resetWindowLayout() override
    {
        ++resetLayoutCalls;
    }

    virtual bool showsPropertiesInPanes() const override
    {
        return hasDockablePanes();
    }
    virtual void addPropertiesPane(wxWindow*, const wxString&) override {}
    virtual void removePropertiesPane(wxWindow*) override {}
    virtual void showPropertiesPane(wxWindow*) override {}
    virtual void setPropertiesPaneCaption(wxWindow*,
        const wxString&) override {}
};

bool testEmbeddedContentsAndHosts()
{
    bool ok = true;

    MockHostFrame* host = new MockHostFrame();
    wxTheApp->SetTopWindow(host);

    ok = check(SqlEditorHost::get() == nullptr
        && PropertiesPaneHost::get() == nullptr,
        "hosts are inactive in separate-windows mode") && ok;

    host->sqlTabsEnabled = true;
    ok = check(SqlEditorHost::get() == host
        && !SqlEditorHost::get()->hasDockablePanes()
        && PropertiesPaneHost::get() == nullptr,
        "SQL tabs mode activates SqlEditorHost only") && ok;

    host->dockableEnabled = true;
    ok = check(SqlEditorHost::get() == host
        && SqlEditorHost::get()->hasDockablePanes()
        && PropertiesPaneHost::get() == host,
        "dockable panes mode activates both SqlEditorHost and PropertiesPaneHost") && ok;

    SqlEditorHost::get()->resetWindowLayout();
    ok = check(host->resetLayoutCalls == 1,
        "SqlEditorHost::resetWindowLayout() dispatches to host") && ok;

    SqlEditorHost::get()->advanceSqlEditor(true);
    SqlEditorHost::get()->advanceSqlEditor(false);
    ok = check(host->advanceForwardCalls == 1 && host->advanceBackwardCalls == 1,
        "SqlEditorHost::advanceSqlEditor() dispatches forward and backward to host") && ok;

    wxFrame* owner = new wxFrame(host, wxID_ANY, "hidden owner");
    int ownerButtonEvents = 0;
    int ownerChildFocusEvents = 0;
    int ownerIdleEvents = 0;
    owner->Bind(wxEVT_BUTTON, [&ownerButtonEvents](wxCommandEvent&)
        {
            ++ownerButtonEvents;
        });
    owner->Bind(wxEVT_CHILD_FOCUS, [&ownerChildFocusEvents](wxChildFocusEvent& event)
        {
            ++ownerChildFocusEvents;
            event.Skip();
        });
    owner->Bind(wxEVT_IDLE, [&ownerIdleEvents](wxIdleEvent& event)
        {
            ++ownerIdleEvents;
            event.Skip();
        });

    EmbeddedContents* contents = new EmbeddedContents(owner);
    wxPanel* inner = new wxPanel(contents);
    wxButton* button = new wxButton(inner, wxID_OK, "Run");

    ok = check(!contents->isEmbedded() && contents->getOwnerFrame() == owner,
        "contents start owned and not embedded") && ok;
    ok = check(EmbeddedContents::fromWindow(button) == contents
        && EmbeddedContents::fromWindow(host) == nullptr,
        "fromWindow() finds enclosing EmbeddedContents and stops at top-level") && ok;

    // Reparent into host (as a tab or dockable pane does)
    contents->Reparent(host);
    ok = check(contents->isEmbedded(),
        "reparenting contents into host marks them embedded") && ok;

    // Command event from child button must reach hidden owner frame and stop
    // before reaching the host frame
    wxCommandEvent click(wxEVT_BUTTON, wxID_OK);
    click.SetEventObject(button);
    button->ProcessWindowEvent(click);
    ok = check(ownerButtonEvents == 1 && host->hostButtonEvents == 0,
        "command events reach hidden owner frame without leaking to host") && ok;

    // Child focus event must reach both hidden owner frame and host frame
    wxChildFocusEvent focusEvt(button);
    button->ProcessWindowEvent(focusEvt);
    ok = check(ownerChildFocusEvents == 1 && host->hostChildFocusEvents == 1,
        "child focus reaches both hidden owner frame and host frame") && ok;

    // Idle event on contents forwards to hidden owner frame while embedded
    ownerIdleEvents = 0;
    wxIdleEvent idleEvt;
    idleEvt.SetEventObject(contents);
    contents->ProcessWindowEvent(idleEvt);
    ok = check(ownerIdleEvents == 1,
        "idle events forward to hidden owner frame while embedded") && ok;

    // Reparent back to owner (as moveToSeparateWindow() / Destroy() does)
    contents->Reparent(owner);
    ok = check(!contents->isEmbedded(),
        "reparenting contents back to owner clears embedded state") && ok;

    wxCommandEvent click2(wxEVT_BUTTON, wxID_OK);
    click2.SetEventObject(button);
    button->ProcessWindowEvent(click2);
    ok = check(ownerButtonEvents == 2 && host->hostButtonEvents == 0,
        "command events reach owner once when no longer embedded") && ok;

    owner->Destroy();
    host->Destroy();
    wxTheApp->ProcessIdle();
    return ok;
}

bool hasDisplay()
{
#ifdef __WXGTK__
    const char* x11 = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    return (x11 && *x11) || (wayland && *wayland);
#else
    return true;
#endif
}
} // namespace

int main(int argc, char** argv)
{
    if (!hasDisplay())
    {
        std::cout << "  SKIPPED: no display, frames can't be created\n";
        return 0;
    }
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv))
    {
        std::cerr << "Failed to initialize the GUI.\n";
        return 1;
    }

    bool ok = testEmbeddedContentsAndHosts();

    wxEntryCleanup();
    return ok ? 0 : 1;
}
