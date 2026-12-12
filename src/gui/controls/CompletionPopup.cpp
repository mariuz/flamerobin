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

#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/display.h>
#include <wx/vlbox.h>
#ifdef __WXMSW__
    #include <wx/msw/private.h>
#endif

#include <algorithm>

#include "gui/controls/CompletionPopup.h"
#include "gui/controls/CompletionPopupUtils.h"

class CompletionListBox: public wxVListBox
{
private:
    wxArrayString wordsM;
    int rowHeightM;
public:
    explicit CompletionListBox(wxWindow* parent)
        : wxVListBox(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
            wxBORDER_NONE), rowHeightM(1)
    {
        SetBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_LISTBOX));
    }

    void setWords(const wxArrayString& words, const wxFont& font)
    {
        wordsM = words;
        SetFont(font);
        rowHeightM = GetCharHeight() + FromDIP(4);
        SetItemCount(wordsM.GetCount());
        RefreshAll();
    }

    const wxArrayString& getWords() const { return wordsM; }
    int getRowHeight() const { return rowHeightM; }
    int getTextMargin() const { return FromDIP(4); }

    // the focus has to stay in the editor
    virtual bool AcceptsFocus() const { return false; }
    virtual void SetFocus() {}
protected:
    virtual wxCoord OnMeasureItem(size_t) const { return rowHeightM; }

    virtual void OnDrawItem(wxDC& dc, const wxRect& rect, size_t n) const
    {
        dc.SetFont(GetFont());
        dc.SetTextForeground(wxSystemSettings::GetColour(IsSelected(n)
            ? wxSYS_COLOUR_LISTBOXHIGHLIGHTTEXT : wxSYS_COLOUR_LISTBOXTEXT));
        wxRect textRect(rect);
        textRect.Deflate(getTextMargin(), 0);
        const wxString text(wxControl::Ellipsize(wordsM[n], dc,
            wxELLIPSIZE_END, textRect.width));
        dc.DrawLabel(text, textRect, wxALIGN_LEFT | wxALIGN_CENTRE_VERTICAL);
    }

    virtual void OnDrawBackground(wxDC& dc, const wxRect& rect, size_t n) const
    {
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(wxSystemSettings::GetColour(IsSelected(n)
            ? wxSYS_COLOUR_HIGHLIGHT : wxSYS_COLOUR_LISTBOX)));
        dc.DrawRectangle(rect);
    }
};

// sizes in DIPs: the border can't be dragged, the edge and the footer can
const int borderSize = 1;
const int edgeSize = 4;
const int footerSize = 9;
const int minWidth = 120;

CompletionPopup::CompletionPopup(wxStyledTextCtrl* editor)
    : wxPopupWindow(editor, wxPU_CONTAINS_CONTROLS), editorM(editor),
    preferredRowsM(completionPopupMinRows), preferredWidthM(0), wordStartM(0),
    prefixRequiredM(false), rowsM(1), aboveM(false), resizeModeM(resizeNone),
    resizeStartRowsM(1)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    listM = new CompletionListBox(this);
    listM->SetCursor(wxCursor(wxCURSOR_ARROW));
    listM->Bind(wxEVT_LISTBOX_DCLICK, &CompletionPopup::OnListDoubleClick, this);

    Bind(wxEVT_PAINT, &CompletionPopup::OnPaint, this);
    Bind(wxEVT_LEFT_DOWN, &CompletionPopup::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &CompletionPopup::OnLeftUp, this);
    Bind(wxEVT_LEFT_DCLICK, &CompletionPopup::OnLeftDoubleClick, this);
    Bind(wxEVT_MOTION, &CompletionPopup::OnMotion, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, &CompletionPopup::OnCaptureLost, this);

    // these are disconnected automatically when this window is destroyed
    editor->Bind(wxEVT_KEY_DOWN, &CompletionPopup::OnEditorKeyDown, this);
    editor->Bind(wxEVT_KILL_FOCUS, &CompletionPopup::OnEditorKillFocus, this);
    editor->Bind(wxEVT_LEFT_DOWN, &CompletionPopup::OnEditorMouseDown, this);
    editor->Bind(wxEVT_STC_CHARADDED, &CompletionPopup::OnEditorCharAdded, this);
    editor->Bind(wxEVT_STC_UPDATEUI, &CompletionPopup::OnEditorUpdateUI, this);
    if (wxWindow* frame = wxGetTopLevelParent(editor))
    {
        frame->Bind(wxEVT_MOVE, &CompletionPopup::OnFrameMove, this);
        frame->Bind(wxEVT_SIZE, &CompletionPopup::OnFrameSize, this);
        frame->Bind(wxEVT_ICONIZE, &CompletionPopup::OnFrameIconize, this);
    }
}

void CompletionPopup::setPreferredSize(int rows, int width)
{
    preferredRowsM = std::min(std::max(rows, completionPopupMinRows),
        completionPopupMaxRows);
    preferredWidthM = width > 0 ? std::max(width, minWidth) : 0;
}

void CompletionPopup::setResizeHandler(const ResizeHandler& handler)
{
    resizeHandlerM = handler;
}

bool CompletionPopup::isActive() const
{
    return IsShown();
}

void CompletionPopup::showList(int lenEntered, const wxArrayString& words)
{
    cancel();

    const int pos = editorM->GetCurrentPos();
    wordStartM = pos - lenEntered;
    prefixRequiredM = lenEntered > 0;
    prefixM = editorM->GetTextRange(wordStartM, pos);
    const int selection = findCompletion(words, prefixM);
    if (selection == wxNOT_FOUND)
        return;

    wxFont font(editorM->StyleGetFont(wxSTC_STYLE_DEFAULT));
    font.SetPointSize(std::max(2, font.GetPointSize() + editorM->GetZoom()));
    listM->setWords(words, font);

    place();
    Show();
    listM->SetSelection(selection);
}

void CompletionPopup::cancel()
{
    if (!IsShown())
        return;
    if (HasCapture())
        ReleaseMouse();
    resizeModeM = resizeNone;
    Hide();
}

void CompletionPopup::accept()
{
    const int selection = listM->GetSelection();
    const wxString word(selection == wxNOT_FOUND
        ? wxString() : listM->getWords()[selection]);
    const int pos = editorM->GetCurrentPos();
    cancel();
    if (word.empty() || pos < wordStartM)
        return;

    editorM->BeginUndoAction();
    editorM->SetTargetStart(wordStartM);
    editorM->SetTargetEnd(pos);
    const int len = editorM->ReplaceTarget(word);
    editorM->GotoPos(wordStartM + len);
    editorM->EndUndoAction();
}

void CompletionPopup::moveSelection(int delta)
{
    const int last = int(listM->getWords().GetCount()) - 1;
    const int selection = listM->GetSelection() + delta;
    listM->SetSelection(std::max(0, std::min(selection, last)));
}

void CompletionPopup::updateSelection()
{
    const int pos = editorM->GetCurrentPos();
    if (pos < wordStartM || !editorM->GetSelectionEmpty())
    {
        cancel();
        return;
    }

    const wxString prefix(editorM->GetTextRange(wordStartM, pos));
    if (prefix == prefixM)      // keep what the user has selected in the list
        return;
    prefixM = prefix;

    const int selection = (prefix.empty() && prefixRequiredM)
        ? wxNOT_FOUND : findCompletion(listM->getWords(), prefix);
    if (selection == wxNOT_FOUND)
        cancel();
    else
        listM->SetSelection(selection);
}

wxRect CompletionPopup::getAnchorRect() const
{
    const wxPoint point(editorM->PointFromPosition(wordStartM));
    const int height = editorM->TextHeight(
        editorM->LineFromPosition(wordStartM));
    return wxRect(editorM->ClientToScreen(point), wxSize(1, height));
}

wxRect CompletionPopup::getDisplayRect() const
{
    const int display = wxDisplay::GetFromPoint(getAnchorRect().GetPosition());
    return wxDisplay(display == wxNOT_FOUND ? 0 : display).GetClientArea();
}

int CompletionPopup::getAutoWidth() const
{
    size_t longest = 0;
    const wxArrayString& words = listM->getWords();
    for (size_t i = 1; i < words.GetCount(); ++i)
    {
        if (words[i].length() > words[longest].length())
            longest = i;
    }
    int width = 2 * listM->getTextMargin() + FromDIP(borderSize + edgeSize)
        + wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, listM)
        + listM->GetCharWidth();
    if (!words.IsEmpty())
        width += listM->GetTextExtent(words[longest]).x;
    return std::max(width, FromDIP(minWidth));
}

int CompletionPopup::getFrameHeight() const
{
    return FromDIP(borderSize) + FromDIP(footerSize);
}

void CompletionPopup::place()
{
    const int width = preferredWidthM > 0
        ? FromDIP(preferredWidthM) : getAutoWidth();
    const CompletionPopupPlacement placement = placeCompletionPopup(
        getAnchorRect(), getDisplayRect(), width, preferredRowsM,
        int(listM->getWords().GetCount()), listM->getRowHeight(),
        getFrameHeight());
    rowsM = placement.rows;
    aboveM = placement.above;
    SetSize(placement.rect);
    layoutList();
}

void CompletionPopup::layoutList()
{
    const wxSize size(GetClientSize());
    const int border = FromDIP(borderSize);
    listM->SetSize(border, aboveM ? FromDIP(footerSize) : border,
        std::max(1, size.x - border - FromDIP(edgeSize)),
        std::max(1, size.y - getFrameHeight()));
    if (listM->GetSelection() != wxNOT_FOUND)
        listM->ScrollToRow(std::min<size_t>(listM->GetVisibleRowsBegin(),
            listM->getWords().GetCount() - rowsM));
    Refresh();
}

int CompletionPopup::getResizeMode(const wxPoint& point) const
{
    const wxSize size(GetClientSize());
    const int footer = FromDIP(footerSize);
    const bool inFooter = aboveM ? point.y < footer : point.y >= size.y - footer;
    // the corner is larger than the edge to make it easier to grab
    const int edge = inFooter ? 2 * footer : FromDIP(edgeSize);
    return (inFooter ? resizeRows : resizeNone)
        | (point.x >= size.x - edge ? resizeWidth : resizeNone);
}

void CompletionPopup::updateCursor(int mode)
{
    if (mode == (resizeRows | resizeWidth))
        SetCursor(wxCursor(aboveM ? wxCURSOR_SIZENESW : wxCURSOR_SIZENWSE));
    else if (mode == resizeRows)
        SetCursor(wxCursor(wxCURSOR_SIZENS));
    else if (mode == resizeWidth)
        SetCursor(wxCursor(wxCURSOR_SIZEWE));
    else
        SetCursor(wxCursor(wxCURSOR_ARROW));
}

void CompletionPopup::finishResize()
{
    if (resizeModeM == resizeNone)
        return;
    resizeModeM = resizeNone;
    if (HasCapture())
        ReleaseMouse();

    // Keep the preferred value if it was not changed: the list can be smaller
    // because it has only a few words or because there is not enough room
    const bool rowsChanged = rowsM != resizeStartRowsM;
    const bool widthChanged = GetSize().x != resizeStartRectM.width;
    if (!rowsChanged && !widthChanged)
        return;
    setPreferredSize(rowsChanged ? rowsM : preferredRowsM,
        widthChanged ? ToDIP(GetSize().x) : preferredWidthM);
    if (resizeHandlerM)
        resizeHandlerM(preferredRowsM, preferredWidthM);
}

void CompletionPopup::OnEditorKeyDown(wxKeyEvent& event)
{
    if (!isActive())
    {
        event.Skip();
        return;
    }
    // the text may have changed since the last wxEVT_STC_UPDATEUI
    updateSelection();
    if (!isActive() || event.HasModifiers())
    {
        event.Skip();
        return;
    }

    const int wordCount = int(listM->getWords().GetCount());
    switch (event.GetKeyCode())
    {
        case WXK_UP:
        case WXK_NUMPAD_UP:
            moveSelection(-1);
            break;
        case WXK_DOWN:
        case WXK_NUMPAD_DOWN:
            moveSelection(1);
            break;
        case WXK_PAGEUP:
        case WXK_NUMPAD_PAGEUP:
            moveSelection(-rowsM);
            break;
        case WXK_PAGEDOWN:
        case WXK_NUMPAD_PAGEDOWN:
            moveSelection(rowsM);
            break;
        case WXK_HOME:
        case WXK_NUMPAD_HOME:
            moveSelection(-wordCount);
            break;
        case WXK_END:
        case WXK_NUMPAD_END:
            moveSelection(wordCount);
            break;
        case WXK_RETURN:
        case WXK_NUMPAD_ENTER:
        case WXK_TAB:
            accept();
            break;
        case WXK_ESCAPE:
            cancel();
            break;
        case WXK_LEFT:
        case WXK_NUMPAD_LEFT:
        case WXK_RIGHT:
        case WXK_NUMPAD_RIGHT:
        case WXK_DELETE:
        case WXK_NUMPAD_DELETE:
            cancel();
            event.Skip();
            break;
        default:
            event.Skip();
            break;
    }
}

void CompletionPopup::OnEditorKillFocus(wxFocusEvent& event)
{
    cancel();
    event.Skip();
}

void CompletionPopup::OnEditorMouseDown(wxMouseEvent& event)
{
    cancel();
    event.Skip();
}

void CompletionPopup::OnEditorCharAdded(wxStyledTextEvent& event)
{
    // close the list before other handlers check whether it is active
    if (isActive())
        updateSelection();
    event.Skip();
}

void CompletionPopup::OnEditorUpdateUI(wxStyledTextEvent& event)
{
    event.Skip();
    if (!isActive() || resizeModeM != resizeNone)
        return;
    updateSelection();
    if (isActive() && (event.GetUpdated()
        & (wxSTC_UPDATE_H_SCROLL | wxSTC_UPDATE_V_SCROLL)) != 0)
    {
        const wxRect visible(editorM->GetScreenRect());
        if (visible.Contains(getAnchorRect().GetPosition()))
            place();
        else
            cancel();
    }
}

void CompletionPopup::OnFrameMove(wxMoveEvent& event)
{
    cancel();
    event.Skip();
}

void CompletionPopup::OnFrameSize(wxSizeEvent& event)
{
    cancel();
    event.Skip();
}

void CompletionPopup::OnFrameIconize(wxIconizeEvent& event)
{
    cancel();
    event.Skip();
}

void CompletionPopup::OnListDoubleClick(wxCommandEvent& WXUNUSED(event))
{
    // don't hide the list while it still handles the mouse event
    CallAfter(&CompletionPopup::accept);
}

void CompletionPopup::OnPaint(wxPaintEvent& WXUNUSED(event))
{
    wxPaintDC dc(this);
    const wxSize size(GetClientSize());
    const wxColour lineColour(
        wxSystemSettings::GetColour(wxSYS_COLOUR_BTNSHADOW));
    dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
    dc.SetPen(wxPen(lineColour));
    dc.DrawRectangle(size);

    // size grip in the corner that can be dragged
    const int step = FromDIP(3);
    for (int i = 1; i <= 2; ++i)
    {
        const int x = size.x - 2 - i * step;
        if (aboveM)
            dc.DrawLine(x, 1, size.x - 1, 2 + i * step);
        else
            dc.DrawLine(x, size.y - 2, size.x - 1, size.y - 3 - i * step);
    }
}

void CompletionPopup::OnLeftDown(wxMouseEvent& event)
{
    resizeModeM = getResizeMode(event.GetPosition());
    if (resizeModeM == resizeNone)
        return;
    resizeStartM = ClientToScreen(event.GetPosition());
    resizeStartRectM = GetRect();
    resizeStartRowsM = rowsM;
    CaptureMouse();
}

void CompletionPopup::OnLeftUp(wxMouseEvent& WXUNUSED(event))
{
    finishResize();
}

void CompletionPopup::OnLeftDoubleClick(wxMouseEvent& event)
{
    // reset the size that can be changed at this edge
    const int mode = getResizeMode(event.GetPosition());
    if (mode == resizeNone)
        return;
    setPreferredSize(
        (mode & resizeRows) ? completionPopupMinRows : preferredRowsM,
        (mode & resizeWidth) ? 0 : preferredWidthM);
    place();
    if (resizeHandlerM)
        resizeHandlerM(preferredRowsM, preferredWidthM);
}

void CompletionPopup::OnMotion(wxMouseEvent& event)
{
    if (resizeModeM == resizeNone)
    {
        updateCursor(getResizeMode(event.GetPosition()));
        return;
    }

    const wxPoint delta(ClientToScreen(event.GetPosition()) - resizeStartM);
    const wxRect display(getDisplayRect());
    wxRect rect(resizeStartRectM);
    if (resizeModeM & resizeWidth)
    {
        rect.width = std::max(FromDIP(minWidth), std::min(
            rect.width + delta.x, display.x + display.width - rect.x));
    }
    if (resizeModeM & resizeRows)
    {
        const int rowHeight = listM->getRowHeight();
        const int available = (aboveM ? rect.y + rect.height - display.y
            : display.y + display.height - rect.y) - getFrameHeight();
        const int wanted = (resizeStartRowsM * rowHeight
            + (aboveM ? -delta.y : delta.y) + rowHeight / 2) / rowHeight;
        rowsM = limitCompletionRows(wanted,
            int(listM->getWords().GetCount()), available / rowHeight);
        const int height = rowsM * rowHeight + getFrameHeight();
        if (aboveM)
            rect.y += rect.height - height;
        rect.height = height;
    }
    if (rect != GetRect())
    {
        SetSize(rect);
        layoutList();
    }
}

void CompletionPopup::OnCaptureLost(wxMouseCaptureLostEvent& WXUNUSED(event))
{
    finishResize();
}

#ifdef __WXMSW__
// Show the window without activating it, otherwise the editor loses the focus.
// This is the same as what wxStyledTextCtrl does for its own list.
bool CompletionPopup::Show(bool show)
{
    if (!show)
        return wxPopupWindow::Show(false);
    if (!wxWindowBase::Show(true))
        return false;
    ::ShowWindow(GetHwnd(), SW_SHOWNA);
    ::SetWindowPos(GetHwnd(), HWND_NOTOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return true;
}

bool CompletionPopup::MSWHandleMessage(WXLRESULT* result, WXUINT message,
    WXWPARAM wParam, WXLPARAM lParam)
{
    if (message == WM_MOUSEACTIVATE)
    {
        *result = MA_NOACTIVATE;
        return true;
    }
    return wxPopupWindow::MSWHandleMessage(result, message, wParam, lParam);
}
#endif
