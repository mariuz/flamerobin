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

// Regression test for PR #856: enabled tree items must keep wxNullColour (no
// per-item text colour override) so wxTreeCtrl renders unselected items with
// its live foreground/window text colour and selected items with
// wxSYS_COLOUR_HIGHLIGHTTEXT, while disabled items (inactive triggers or
// indexes) use a grey halfway between the text and the background of the
// tree, and revert cleanly when re-enabled.

#include <cstdlib>
#include <iostream>

#include <wx/wx.h>
#include <wx/treectrl.h>

#include "gui/controls/DBHTreeControl.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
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

bool testTreeItemTextColour()
{
    bool ok = true;
    wxFrame* frame = new wxFrame(nullptr, wxID_ANY, "tree_colour_test");
    wxTreeCtrl* tree = new wxTreeCtrl(frame, wxID_ANY);
    wxTreeItemId root = tree->AddRoot("Root");
    wxTreeItemId item = tree->AppendItem(root, "TRG_TEST");

    // a light theme: the grey is halfway between the text and the background
    tree->SetForegroundColour(wxColour(0x00, 0x00, 0x00));
    tree->SetBackgroundColour(wxColour(0xff, 0xff, 0xff));
    const wxColour mutedGrey(0x7f, 0x7f, 0x7f);
    ok = check(getDisabledTreeItemColour(tree) == mutedGrey,
        "disabled grey is halfway between black text and white background")
        && ok;

    // 1. Enabled item keeps wxNullColour (!IsOk()), leaving wxTreeCtrl's
    // native window text & selected highlight text colours intact.
    updateTreeItemTextColour(tree, item, true);
    ok = check(!tree->GetItemTextColour(item).IsOk(),
        "enabled item has no custom per-item text colour override") && ok;

    // 2. Disabled item (e.g. inactive trigger/index) becomes muted grey.
    updateTreeItemTextColour(tree, item, false);
    ok = check(tree->GetItemTextColour(item) == mutedGrey,
        "disabled item text colour is muted grey") && ok;

    // 3. Re-enabling clears the per-item override via wxNullColour so live
    // window text colour and selection highlight text colour apply again.
    updateTreeItemTextColour(tree, item, true);
    ok = check(!tree->GetItemTextColour(item).IsOk(),
        "re-enabled item clears custom per-item text colour override") && ok;

    // 4. A dark theme gives another grey, and a disabled item takes it.
    tree->SetForegroundColour(wxColour(0xee, 0xee, 0xec));
    tree->SetBackgroundColour(wxColour(0x1e, 0x1e, 0x1e));
    const wxColour darkGrey(0x86, 0x86, 0x85);
    ok = check(getDisabledTreeItemColour(tree) == darkGrey,
        "disabled grey follows the colours of a dark theme") && ok;
    updateTreeItemTextColour(tree, item, false);
    ok = check(tree->GetItemTextColour(item) == darkGrey,
        "disabled item takes the grey of the dark theme") && ok;

    frame->Destroy();
    wxTheApp->ProcessIdle();
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    if (!hasDisplay())
    {
        std::cout << "  SKIPPED: no display, tree control can't be created\n";
        return 0;
    }
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv))
    {
        std::cerr << "Failed to initialize the GUI.\n";
        return 1;
    }

    const bool ok = testTreeItemTextColour();

    wxEntryCleanup();
    return ok ? 0 : 1;
}
