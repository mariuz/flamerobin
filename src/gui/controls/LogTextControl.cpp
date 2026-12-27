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

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "gui/CommandManager.h"
#include "gui/FRStyleManager.h"
#include "gui/controls/ControlUtils.h"
#include "gui/controls/LogTextControl.h"

LogTextControl::LogTextControl(wxWindow *parent, wxWindowID id)
    : TextControl(parent, id)
{
    SetReadOnly(true);
    SetUndoCollection(false);
    setDefaultStyles();
}

void LogTextControl::addStyledText(const wxString& message, LogStyle style)
{
    if (message.empty())
        return;

    SetReadOnly(false);
    // This implements the typical behaviour for log text controls:
    // When the caret is at the end of the text it will be kept there, keeping
    // the last logged text visible.
    // Otherwise the caret position is not altered, so user can navigate
    // in the already logged text.
    int lenBefore = GetLength();
    bool atEnd = lenBefore == GetCurrentPos();
    AppendText(message);
    int len = GetLength();
    StartStyling(lenBefore);
    SetStyling(len - lenBefore, int(style));
    if (atEnd)
        GotoPos(len);
    SetReadOnly(true);
}

void LogTextControl::ClearAll()
{
    SetReadOnly(false);
    TextControl::ClearAll();
    SetReadOnly(true);
}

void LogTextControl::logErrorMsg(const wxString& message)
{
    addStyledText(message, logStyleError);
}

void LogTextControl::logImportantMsg(const wxString& message)
{
    addStyledText(message, logStyleImportant);
}

void LogTextControl::logMsg(const wxString& message)
{
    addStyledText(message, logStyleDefault);
}

void LogTextControl::setDefaultStyles()
{
    wxColour importantColor = *wxBLUE;
    wxColour errorColor = *wxRED;

    if (FRStyle* style = stylerManager().getStyleByName("Log message important"))
        importantColor = style->getfgColor();
    else if (FRStyle* style = stylerManager().getStyleByName("URL hovered"))
        importantColor = style->getfgColor();

    if (FRStyle* style = stylerManager().getStyleByName("Log message error"))
        errorColor = style->getfgColor();
    else if (FRStyle* style = stylerManager().getStyleByName("Find Mark Style"))
        errorColor = style->getfgColor();

    StyleSetForeground(int(logStyleImportant), importantColor);
    StyleSetForeground(int(logStyleError), errorColor);
}

//! event handling
BEGIN_EVENT_TABLE(LogTextControl, TextControl)
    EVT_CONTEXT_MENU(LogTextControl::OnContextMenu)
    EVT_MENU(wxID_DELETE, LogTextControl::OnCommandClearAll)
    EVT_UPDATE_UI(wxID_DELETE, LogTextControl::OnCommandUpdate)
    EVT_UPDATE_UI(wxID_SELECTALL, LogTextControl::OnCommandUpdate)
END_EVENT_TABLE()

void LogTextControl::OnCommandClearAll(wxCommandEvent& WXUNUSED(event))
{
    ClearAll();
}

void LogTextControl::OnCommandUpdate(wxUpdateUIEvent& event)
{
    event.Enable(GetLength() > 0);
}

void LogTextControl::OnContextMenu(wxContextMenuEvent& event)
{
    SetFocus();

    wxMenu m;
    m.Append(wxID_COPY, CommandManager::get().getPopupMenuItemText(_("&Copy"), wxID_COPY));
    m.AppendSeparator();
    m.Append(wxID_DELETE,
        CommandManager::get().getPopupMenuItemText(_("Clear al&l"), wxID_DELETE));
    m.AppendSeparator();
    m.Append(wxID_SELECTALL,
        CommandManager::get().getPopupMenuItemText(_("Select &all"), wxID_SELECTALL));

    PopupMenu(&m, calcContextMenuPosition(event.GetPosition(), this));
}
