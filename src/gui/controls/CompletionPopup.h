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

#ifndef FR_COMPLETIONPOPUP_H
#define FR_COMPLETIONPOPUP_H

#include <functional>

#include <wx/arrstr.h>
#include <wx/popupwin.h>
#include <wx/stc/stc.h>

class CompletionListBox;

// Completion list for a wxStyledTextCtrl that can be resized with the mouse.
// It replaces the list of wxStyledTextCtrl::AutoCompShow(), which can't be
// resized. The keyboard focus always stays in the editor.
class CompletionPopup: public wxPopupWindow
{
public:
    // called after the user has changed the size, see setPreferredSize()
    typedef std::function<void(int rows, int width)> ResizeHandler;

    explicit CompletionPopup(wxStyledTextCtrl* editor);

    // width is in DIPs, 0 makes the list as wide as the longest word
    void setPreferredSize(int rows, int width);
    void setResizeHandler(const ResizeHandler& handler);

    // the first lenEntered bytes of the word are already in the text
    void showList(int lenEntered, const wxArrayString& words);
    void cancel();
    bool isActive() const;

    virtual bool AcceptsFocus() const { return false; }
#ifdef __WXMSW__
    virtual bool Show(bool show = true);
protected:
    virtual bool MSWHandleMessage(WXLRESULT* result, WXUINT message,
        WXWPARAM wParam, WXLPARAM lParam);
#endif
private:
    enum { resizeNone = 0, resizeWidth = 1, resizeRows = 2 };

    wxStyledTextCtrl* editorM;
    CompletionListBox* listM;
    ResizeHandler resizeHandlerM;

    int preferredRowsM;
    int preferredWidthM;

    int wordStartM;
    bool prefixRequiredM;
    wxString prefixM;

    int rowsM;
    bool aboveM;

    int resizeModeM;
    wxPoint resizeStartM;
    wxRect resizeStartRectM;
    int resizeStartRowsM;

    void accept();
    void moveSelection(int delta);
    // select the word that matches the text, or close the list
    void updateSelection();

    wxRect getAnchorRect() const;
    wxRect getDisplayRect() const;
    int getAutoWidth() const;
    int getFrameHeight() const;
    void place();
    void layoutList();

    int getResizeMode(const wxPoint& point) const;
    void updateCursor(int mode);
    void finishResize();

    void OnEditorKeyDown(wxKeyEvent& event);
    void OnEditorKillFocus(wxFocusEvent& event);
    void OnEditorMouseDown(wxMouseEvent& event);
    void OnEditorCharAdded(wxStyledTextEvent& event);
    void OnEditorUpdateUI(wxStyledTextEvent& event);
    void OnFrameMove(wxMoveEvent& event);
    void OnFrameSize(wxSizeEvent& event);
    void OnFrameIconize(wxIconizeEvent& event);

    void OnListDoubleClick(wxCommandEvent& event);
    void OnPaint(wxPaintEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnLeftDoubleClick(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnCaptureLost(wxMouseCaptureLostEvent& event);
};

#endif // FR_COMPLETIONPOPUP_H
