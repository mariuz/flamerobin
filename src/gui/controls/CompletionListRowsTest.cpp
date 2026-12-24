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

// Tests for the preference "Show up to [VALUE] rows in completion list"
// (issue #835, PR #842): its definition, how it is read, and how many rows the
// completion list really shows.

#include <cstdlib>
#include <iostream>

#include <wx/wx.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/stopwatch.h>
#include <wx/stc/stc.h>
#include <wx/xml/xml.h>

#include "config/Config.h"
#include "gui/controls/CompletionListSettings.h"
#include "gui/controls/CompletionPopup.h"

namespace
{
const char* const rowsKey = "AutoCompleteVisibleRows";

bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

wxString getChildText(const wxXmlNode* parent, const wxString& name)
{
    for (const wxXmlNode* n = parent->GetChildren(); n; n = n->GetNext())
    {
        if (n->GetName() == name)
            return n->GetNodeContent();
    }
    return wxEmptyString;
}

const wxXmlNode* findSetting(const wxXmlNode* parent, const wxString& key)
{
    for (const wxXmlNode* n = parent->GetChildren(); n; n = n->GetNext())
    {
        if (n->GetName() == "setting" && getChildText(n, "key") == key)
            return n;
        if (const wxXmlNode* found = findSetting(n, key))
            return found;
    }
    return nullptr;
}

bool testDefinition()
{
    wxXmlDocument doc;
    if (!check(doc.Load(FR_SOURCE_DIR "/conf-defs/fr_settings.confdef"),
        "fr_settings.confdef can be loaded"))
    {
        return false;
    }
    const wxXmlNode* setting = findSetting(doc.GetRoot(), rowsKey);
    if (!check(setting != nullptr, "the preference is defined"))
        return false;

    bool ok = check(setting->GetAttribute("type") == "int", "it is a number");
    ok = check(getChildText(setting, "minvalue")
        == wxString::Format("%d", completionPopupMinRows),
        "same minimum in the dialog and in the code") && ok;
    ok = check(getChildText(setting, "maxvalue")
        == wxString::Format("%d", completionPopupMaxRows),
        "same maximum in the dialog and in the code") && ok;
    ok = check(getChildText(setting, "default")
        == wxString::Format("%d", completionPopupMinRows),
        "same default in the dialog and in the code") && ok;
    return ok;
}

bool testReading(Config& cfg)
{
    bool ok = check(getCompletionListRows(cfg) == 5, "5 rows if not set");
    cfg.setValue(rowsKey, 12);
    ok = check(getCompletionListRows(cfg) == 12, "value is used") && ok;
    cfg.setValue(rowsKey, 20);
    ok = check(getCompletionListRows(cfg) == 20,
        "changed value is used immediately") && ok;
    cfg.setValue(rowsKey, 0);
    ok = check(getCompletionListRows(cfg) == 5, "too small value") && ok;
    cfg.setValue(rowsKey, -3);
    ok = check(getCompletionListRows(cfg) == 5, "negative value") && ok;
    cfg.setValue(rowsKey, 1000);
    ok = check(getCompletionListRows(cfg) == 50, "too large value") && ok;
    return ok;
}

// height of the list with the given value of the preference
int getListHeight(Config& cfg, CompletionPopup* popup, int rows,
    const wxArrayString& words)
{
    cfg.setValue(rowsKey, rows);
    popup->setPreferredSize(getCompletionListRows(cfg), 0);
    popup->showList(0, words);
    const int height = popup->IsShown() ? popup->GetSize().GetHeight() : 0;
    popup->cancel();
    return height;
}

// handles the events that arrive in the next milliseconds
void processEvents(int milliseconds)
{
    for (wxStopWatch watch; watch.Time() < milliseconds; wxMilliSleep(10))
        wxYield();
}

void sendKey(wxWindow* window, int keyCode)
{
    wxKeyEvent event(wxEVT_KEY_DOWN);
    event.SetEventObject(window);
    event.m_keyCode = keyCode;
    window->GetEventHandler()->ProcessEvent(event);
}

bool testList(Config& cfg)
{
    wxFrame* frame = new wxFrame(nullptr, wxID_ANY, "CompletionListRowsTest",
        wxPoint(0, 0), wxSize(500, 300));
    wxStyledTextCtrl* editor = new wxStyledTextCtrl(frame, wxID_ANY);
    CompletionPopup* popup = new CompletionPopup(editor);
    frame->Show();
    editor->SetFocus();
    // The window manager activates and moves the new frame some time later.
    // This would close the list, as it should.
    processEvents(1000);

    wxArrayString words;
    for (int i = 0; i < 100; ++i)
        words.Add(wxString::Format("WORD_%02d", i));
    wxArrayString threeWords;
    for (int i = 0; i < 3; ++i)
        threeWords.Add(words[i]);

    const int height3 = getListHeight(cfg, popup, 5, threeWords);
    const int height5 = getListHeight(cfg, popup, 5, words);
    const int height6 = getListHeight(cfg, popup, 6, words);
    const int height12 = getListHeight(cfg, popup, 12, words);
    const int rowHeight = height6 - height5;
    std::cout << "  heights: " << height3 << ", " << height5 << ", "
        << height6 << ", " << height12 << "\n";

    bool ok = check(height5 > 0 && rowHeight > 0, "one more row is higher");
    ok = check(height12 - height5 == 7 * rowHeight, "12 rows are shown") && ok;
    ok = check(height5 - height3 == 2 * rowHeight,
        "not more rows than words") && ok;
    ok = check(getListHeight(cfg, popup, 1, words) == height5,
        "at least 5 rows are shown") && ok;

#ifdef __WXMSW__
    // Without a window manager (Xvfb) the editor doesn't get the focus
    ok = check(wxWindow::FindFocus() == editor, "the editor has the focus") && ok;
#endif
    const wxWindow* focusBefore = wxWindow::FindFocus();
    popup->showList(0, words);
    processEvents(300);
    ok = check(popup->isActive(), "the list stays open") && ok;
    ok = check(wxWindow::FindFocus() == focusBefore,
        "the list doesn't take the focus") && ok;
    sendKey(editor, WXK_DOWN);
    sendKey(editor, WXK_RETURN);
    ok = check(editor->GetText() == "WORD_01" && !popup->isActive(),
        "Down and Enter insert the second word") && ok;

    frame->Destroy();
    wxYield();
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
    bool ok = true;
    const bool gui = hasDisplay();
    if (gui)
    {
        wxApp::SetInstance(new wxApp());
        if (!wxEntryStart(argc, argv))
        {
            std::cerr << "Failed to initialize the GUI.\n";
            return 1;
        }
    }
    else if (!wxInitialize(argc, argv))
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    const wxString fileName(wxFileName::CreateTempFileName("fr_completion"));
    {
        Config cfg;
        cfg.setConfigFileName(wxFileName(fileName));
        ok = testDefinition() && ok;
        ok = testReading(cfg) && ok;
#ifndef __WXMAC__   // macOS uses the list of wxStyledTextCtrl
        if (gui)
            ok = testList(cfg) && ok;
        else
            std::cout << "  SKIPPED: no display, the list is not tested\n";
#endif
    }
    wxRemoveFile(fileName);

    if (gui)
        wxEntryCleanup();
    else
        wxUninitialize();
    return ok ? 0 : 1;
}
