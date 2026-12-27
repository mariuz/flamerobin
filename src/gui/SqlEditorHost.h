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

#ifndef FR_SQLEDITORHOST_H
#define FR_SQLEDITORHOST_H

#include <wx/app.h>
#include <wx/string.h>
#include <wx/window.h>

class ExecuteSqlFrame;

// A window that shows SQL editors as tabs instead of separate windows
// (discussion #841). The editor stays an ExecuteSqlFrame, which is never
// shown; only its contents are moved into the tab.
class SqlEditorHost
{
public:
    virtual ~SqlEditorHost() = default;

    // Whether new SQL editors open as tabs. It doesn't change while the
    // host exists.
    virtual bool showsSqlEditorsAsTabs() const = 0;
    virtual void addSqlEditor(ExecuteSqlFrame* editor, wxWindow* contents) = 0;
    // Takes the contents out of the tab again, without deleting them
    virtual void removeSqlEditor(ExecuteSqlFrame* editor, wxWindow* contents) = 0;
    virtual void selectSqlEditor(wxWindow* contents) = 0;
    virtual void advanceSqlEditor(bool forward) = 0;
    virtual void setSqlEditorTitle(wxWindow* contents, const wxString& label,
        const wxString& tooltip) = 0;
    // Marks the tab with the environment of its database (issue #864)
    virtual void setSqlEditorEnvironment(wxWindow* contents,
        const wxString& profile) = 0;
    // Whether the panes of the main window can be moved and floated
    virtual bool hasDockablePanes() const = 0;
    virtual void resetWindowLayout() = 0;

    // The main window, if SQL editors open as tabs in it
    static SqlEditorHost* get()
    {
        wxWindow* top = wxTheApp ? wxTheApp->GetTopWindow() : nullptr;
        SqlEditorHost* host = dynamic_cast<SqlEditorHost*>(top);
        return host && host->showsSqlEditorsAsTabs() ? host : nullptr;
    }
};

#endif // FR_SQLEDITORHOST_H
