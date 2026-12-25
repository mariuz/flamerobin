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

#ifndef FR_DBHTREECONTROL_H
#define FR_DBHTREECONTROL_H

#include <wx/wx.h>
#include <wx/treectrl.h>

#include "config/Config.h"

class MetadataItem;

// The text colour of disabled nodes, like inactive triggers and indexes:
// halfway between the text and the background of the tree, so it follows
// the theme, light or dark
inline wxColour getDisabledTreeItemColour(const wxWindow* tree)
{
    const wxColour fg(tree->GetForegroundColour());
    const wxColour bg(tree->GetBackgroundColour());
    if (!fg.IsOk() || !bg.IsOk())
        return wxColour(0x80, 0x80, 0x80);
    return wxColour((fg.Red() + bg.Red()) / 2, (fg.Green() + bg.Green()) / 2,
        (fg.Blue() + bg.Blue()) / 2);
}

inline void updateTreeItemTextColour(wxTreeCtrl* tree, const wxTreeItemId& id,
    bool enabled)
{
    const wxColour disabledColour(getDisabledTreeItemColour(tree));
    if (!enabled)
    {
        if (tree->GetItemTextColour(id) != disabledColour)
            tree->SetItemTextColour(id, disabledColour);
    }
    else if (tree->GetItemTextColour(id).IsOk())
    {
        tree->SetItemTextColour(id, wxNullColour);
    }
}

class DBHTreeControl: public wxTreeCtrl, public Observer
{
private:
    // recursive function used by selectMetadataItem
    bool findMetadataItem(MetadataItem *item, wxTreeItemId parent);
    bool allowContextMenuM;
    // font used when no custom tree font is configured
    wxFont defaultFontM;
    // native font description of the currently applied custom font
    wxString fontDescM;
    // set custom font if description is valid
    void applyFont(const wxString& fontDesc);
    // size of the node images in logical pixels
    int imageSizeM;
    void OnDPIChanged(wxDPIChangedEvent& event);
    // give disabled nodes the grey of the new theme
    void OnSysColourChanged(wxSysColourChangedEvent& event);
    void recolourDisabledItems(const wxTreeItemId& parent,
        const wxColour& colour);

protected:
    short m_spacing;    // fix wxWidgets bug (or lack of feature)

    virtual void update(Subject* subject);

public:
    enum { ID_tree_ctrl = 101 };

    short GetSpacing() const { return m_spacing; }
    void SetSpacing(short spacing);

    void OnBeginDrag(wxTreeEvent& event);
    void OnContextMenu(wxContextMenuEvent& event);
    void OnTreeItemExpanding(wxTreeEvent& event);

    wxTreeItemId addRootNode(MetadataItem* rootItem);

    // Returns observed metadata item based on specified tree item
    MetadataItem *getMetadataItem(wxTreeItemId item);

    // Returns observed metadata item based on currently selected tree item
    MetadataItem *getSelectedMetadataItem();

    // Selects the tree item represented by the metadata item
    bool selectMetadataItem(MetadataItem* item);

    wxTreeItemId getLastItem(wxTreeItemId id);
    wxTreeItemId getNextItem(wxTreeItemId current);
    wxTreeItemId getPreviousItem(wxTreeItemId current);
    void ensureNodeChildrenCreated(wxTreeItemId item);
    bool findText(const wxString& text, bool forward = true);

    void allowContextMenu(bool doAllow = true);

    DBHTreeControl(wxWindow* parent, const wxPoint& pos = wxDefaultPosition,
        const wxSize& size = wxDefaultSize, long style = wxTR_HAS_BUTTONS);
    ~DBHTreeControl();

    DECLARE_EVENT_TABLE()
};

#endif // FR_DBHTREECONTROL_H
