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

#include <iostream>

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif
#include "core/EmbeddedSVGs.h"
#include "gui/CommandIds.h"
#include "gui/CommandManager.h"

namespace
{
static bool check(bool condition, const char* testName)
{
    if (condition)
        return true;
    std::cerr << testName << " failed.\n";
    return false;
}

static bool checkString(const wxString& actual, const wxString& expected, const char* testName)
{
    if (actual == expected)
        return true;
    std::cerr << testName << " failed.\n"
        << "Expected: " << (const char*)expected.mb_str() << "\n"
        << "Actual:   " << (const char*)actual.mb_str() << "\n";
    return false;
}
}

int main(int argc, char** argv)
{
    wxInitializer initializer(argc, argv);
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    bool ok = true;
    std::cout << "Starting CommandManager tests..." << std::endl;
    CommandManager& cm = CommandManager::get();

    // Test 1: getShortcutText is public and works for default commands
    std::cout << "Test 1: getShortcutText..." << std::endl;
    // wxID_SELECTALL is initialized to Ctrl+A in CommandManager::init()
    ok = checkString(cm.getShortcutText(wxID_SELECTALL), "Ctrl+A", "getShortcutText(wxID_SELECTALL)") && ok;

    // Test 2: setShortcut and getShortcutText
    std::cout << "Test 2: setShortcut..." << std::endl;
    cm.setShortcut(wxID_ABOUT, wxACCEL_CTRL | wxACCEL_SHIFT, 'H');
    ok = checkString(cm.getShortcutText(wxID_ABOUT), "Ctrl+Shift+H", "setShortcut/getShortcutText") && ok;

    // Test 3: getShortcutString static method
    std::cout << "Test 3: getShortcutString..." << std::endl;
    ok = checkString(CommandManager::getShortcutString(wxACCEL_ALT, WXK_F1), "Alt+F1", "getShortcutString(Alt+F1)") && ok;

    // Test 4: parseShortcutString static method
    std::cout << "Test 4: parseShortcutString..." << std::endl;
    int flags, keyCode;
    if (check(CommandManager::parseShortcutString("Ctrl+Alt+P", flags, keyCode), "parseShortcutString success"))
    {
        ok = check(flags == (wxACCEL_CTRL | wxACCEL_ALT), "parse flags") && ok;
        ok = check(keyCode == 'P', "parse keyCode") && ok;
    }
    else ok = false;

    // Test 5: Verify WXK_WINDOWS constants are available
    std::cout << "Test 5: WXK_WINDOWS constants..." << std::endl;
    int k1 = WXK_WINDOWS_LEFT;
    int k2 = WXK_WINDOWS_RIGHT;
    ok = check(k1 != 0 && k2 != 0, "WXK_WINDOWS constants available") && ok;

    // Test 6: Issue #743 - Rollback and Delete Row icons have distinct colors
    std::cout << "Test 6: Rollback and Delete Row icon colors..." << std::endl;
    wxString rollbackSvg(svg_rollbacktransaction);
    wxString deleteRowSvg(svg_redx);
    ok = check(rollbackSvg.Contains("#FF9800"), "Rollback SVG uses amber/orange fill (#FF9800)") && ok;
    ok = check(!rollbackSvg.Contains("#F44336"), "Rollback SVG does not use Delete Row red (#F44336)") && ok;
    ok = check(deleteRowSvg.Contains("#F44336"), "Delete Row SVG uses red fill (#F44336)") && ok;

    // Test 7: Issue #752 - Query_Cancel shortcut and icon
    std::cout << "Test 7: Query_Cancel shortcut and icon..." << std::endl;
    ok = checkString(cm.getShortcutText(Cmds::Query_Cancel), "Shift+F8", "getShortcutText(Cmds::Query_Cancel)") && ok;
    wxString cancelExecSvg(svg_cancelexecution);
    ok = check(cancelExecSvg.Contains("#F44336"), "Cancel Execution SVG uses red fill (#F44336)") && ok;

    // Test 8: Issue #777 - Toggle Split View uses dedicated split-window icon instead of eye icon
    std::cout << "Test 8: Toggle Split View icon..." << std::endl;
    wxString toggleViewSvg(svg_toggleview);
    wxString dbViewSvg(svg_view);
    ok = check(toggleViewSvg != dbViewSvg, "Toggle Split View SVG differs from Database View eye SVG") && ok;
    ok = check(!toggleViewSvg.Contains("#9C27B0"), "Toggle Split View SVG does not use Database View purple eye color") && ok;
    wxBitmapBundle toggleBundle = wxBitmapBundle::FromSVG(svg_toggleview, wxSize(16, 16));
    ok = check(toggleBundle.IsOk(), "Toggle Split View embedded SVG parses into valid wxBitmapBundle") && ok;

    // Test 9: Issue #886 - Primary+Foreign Key icon displays both PK and FK keys
    std::cout << "Test 9: Primary+Foreign Key dual-key icon..." << std::endl;
    wxString pkfkSvg(svg_pkfk);
    ok = check(pkfkSvg.Contains("#FFC107"), "PK+FK SVG includes Primary Key yellow fill (#FFC107)") && ok;
    ok = check(pkfkSvg.Contains("#4CAF50"), "PK+FK SVG includes Foreign Key green fill (#4CAF50)") && ok;
    ok = check(!pkfkSvg.Contains("#00BCD4"), "PK+FK SVG does not use legacy single-key cyan fill (#00BCD4)") && ok;
    ok = check(pkfkSvg != wxString(svg_pk) && pkfkSvg != wxString(svg_fk), "PK+FK SVG differs from PK-only and FK-only SVGs") && ok;
    wxBitmapBundle pkfkBundle = wxBitmapBundle::FromSVG(svg_pkfk, wxSize(16, 16));
    ok = check(pkfkBundle.IsOk(), "PK+FK embedded SVG parses into valid wxBitmapBundle") && ok;

    if (ok)
        std::cout << "All CommandManager tests PASSED." << std::endl;
    return ok ? 0 : 1;
}
