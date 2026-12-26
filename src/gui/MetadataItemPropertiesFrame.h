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

#ifndef FR_METADATAITEMPROPERTIESFRAME_H
#define FR_METADATAITEMPROPERTIESFRAME_H

#include <wx/wx.h>
#include <wx/wxhtml.h>
#include <wx/aui/aui.h>
#include <wx/html/htmlwin.h>

#include "core/Observer.h"
#include "gui/BaseFrame.h"
#include "gui/controls/PrintableHtmlWindow.h"

class EmbeddedContents;
class MetadataItem;
class MetadataItemPropertiesPanel;

class MetadataItemPropertiesFrame: public BaseFrame
{
private:
    wxString databaseNameM;

    // used to remember the value among calls to getStorageName(),
    // needed because it's not possible to access objectM
    // (see getStorageName()) after detaching from it.
    mutable wxString storageNameM;
    void setStorageName(MetadataItem* object);
protected:
    virtual const wxString getName() const;
    virtual const wxString getStorageName() const;
    virtual const wxRect getDefaultRect() const;
public:
    MetadataItemPropertiesFrame(wxWindow* parent, MetadataItem* object);
    virtual ~MetadataItemPropertiesFrame();

    // in a pane of the main window the frame is never shown (#841)
    virtual bool Show(bool show = true) override;
    virtual void SetTitle(const wxString& title) override;
    virtual void Raise() override;
    virtual bool Destroy() override;

    static MetadataItemPropertiesPanel* openNewPropertyPageInFrame(
        MetadataItem* object);
    static MetadataItemPropertiesPanel* openNewPropertyPageInTab(
        MetadataItem* object, MetadataItemPropertiesFrame* parentFrame);
    static MetadataItemPropertiesPanel* showPropertyPage(
        MetadataItem* object);

private:
    wxAuiManager auiManagerM;
    wxAuiNotebook* notebookM;
    // contains notebookM, and is moved into a pane of the main window
    EmbeddedContents* contentsM;
    bool embeddedM = false;
    bool embeddedShownM = false;

    friend class MetadataItemPropertiesPanel;

    void removePanel(MetadataItemPropertiesPanel* panel);
    void setTabTitle(MetadataItemPropertiesPanel* panel,
        const wxString& title);
    // marks the tab with the environment of its database (issue #864)
    void setTabEnvironment(MetadataItemPropertiesPanel* panel,
        const wxString& profile);
    void showPanel(MetadataItemPropertiesPanel* panel,
        const wxString& title);

    MetadataItemPropertiesPanel* getActivePanel() const;
    void refreshActivePage();
    void closeActivePage();
    void advancePage(bool forward);

    // event handling
    void OnNotebookPageClose(wxAuiNotebookEvent& event);
    void OnNotebookPageChanged(wxAuiNotebookEvent& event);
    void OnRefresh(wxCommandEvent& event);
    void OnClosePage(wxCommandEvent& event);
    void OnSwitchTab(wxCommandEvent& event);
    void OnCharHook(wxKeyEvent& event);
};

#endif // FR_METADATAITEMPROPERTIESFRAME_H
