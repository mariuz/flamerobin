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

#ifndef FR_PROPERTIESPANEHOST_H
#define FR_PROPERTIESPANEHOST_H

#include <wx/app.h>
#include <wx/string.h>
#include <wx/window.h>

// A window that shows property pages in dockable panes instead of separate
// windows (discussion #841): one pane for each database, with the pages as
// tabs. The MetadataItemPropertiesFrame stays, but is never shown; only its
// contents are moved into the pane.
class PropertiesPaneHost
{
public:
    virtual ~PropertiesPaneHost() = default;

    // Whether property pages open in panes. It doesn't change while the
    // host exists.
    virtual bool showsPropertiesInPanes() const = 0;
    virtual void addPropertiesPane(wxWindow* contents,
        const wxString& caption) = 0;
    // Takes the contents out of the pane again, without deleting them
    virtual void removePropertiesPane(wxWindow* contents) = 0;
    // Shows the pane if it was hidden, and its floating window in front
    virtual void showPropertiesPane(wxWindow* contents) = 0;
    virtual void setPropertiesPaneCaption(wxWindow* contents,
        const wxString& caption) = 0;

    // The main window, if property pages open in panes in it
    static PropertiesPaneHost* get()
    {
        wxWindow* top = wxTheApp ? wxTheApp->GetTopWindow() : nullptr;
        PropertiesPaneHost* host = dynamic_cast<PropertiesPaneHost*>(top);
        return host && host->showsPropertiesInPanes() ? host : nullptr;
    }
};

#endif // FR_PROPERTIESPANEHOST_H
