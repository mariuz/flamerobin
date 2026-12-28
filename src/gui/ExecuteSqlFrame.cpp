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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/wupdlock.h>
#include <wx/artprov.h>
#include <wx/dnd.h>
#include <wx/evtloop.h>
#include <wx/file.h>
#include <wx/fontdlg.h>
#include <wx/stopwatch.h>
#include <wx/tokenzr.h>
#include <wx/weakref.h>

#include <algorithm>
#include <map>
#include <vector>

#include "config/Config.h"
#include "core/ArtProvider.h"
#include "core/CodeTemplateProcessor.h"
#include "core/FRError.h"
#include "core/StringUtils.h"
#include "core/URIProcessor.h"
#include "engine/MetadataLoader.h"
#include "gui/AdvancedMessageDialog.h"
#include "gui/CommandIds.h"
#include "gui/CommandManager.h"
#include "gui/controls/CompletionListSettings.h"
#include "gui/controls/CompletionPopup.h"
#include "gui/controls/ControlUtils.h"
#include "gui/controls/DataGrid.h"
#include "gui/controls/DataGridTable.h"
#include "gui/DataExportDialog.h"
#include "gui/GUIURIHandlerHelper.h"
#include "gui/MetadataItemPropertiesFrame.h"
#include "gui/ProgressDialog.h"
#include "gui/EditBlobDialog.h"
#include "gui/ExecuteSql.h"
#include "gui/ExecuteSqlFrame.h"
#include "gui/EmbeddedContents.h"
#include "gui/EnvironmentMarker.h"
#include "gui/SqlEditorHost.h"
#include "sql/SqlTokenizer.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppTransaction.h"
#include "gui/FRLayoutConfig.h"
#include "gui/InsertDialog.h"
#include "metadata/root.h"
#include "metadata/server.h"
#include "metadata/RoutineHelper.h"
#include "gui/InsertParametersDialog.h"
#include "gui/StatementHistoryDialog.h"
#include "gui/StyleGuide.h"
#include "gui/FRStyleManager.h"
#include "frutils.h"
#include "logger.h"
#include "metadata/column.h"
#include "metadata/CharacterSet.h"
#include "metadata/CreateDDLVisitor.h"
#include "metadata/database.h"
#include "metadata/exception.h"
#include "metadata/function.h"
#include "metadata/generator.h"
#include "metadata/MetadataItemURIHandlerHelper.h"
#include "metadata/package.h"
#include "metadata/procedure.h"
#include "metadata/server.h"
#include "metadata/table.h"
#include "metadata/view.h"
#include "sql/Identifier.h"
#include "sql/IncompleteStatement.h"
#include "sql/MultiStatement.h"
#include "sql/SelectStatement.h"
#include "sql/SqlStatement.h"
#include "sql/StatementBuilder.h"
#include "sql/SqlFormatter.h"
#include "statementHistory.h"

#include "gui/FRStyle.h"

static int CaseUnsensitiveCompare(const wxString& one, const wxString& two);

class SqlEditorDropTarget : public wxDropTarget
{
public:
    SqlEditorDropTarget(ExecuteSqlFrame* frame, SqlEditor* editor);
    virtual wxDragResult OnData(wxCoord x, wxCoord y, wxDragResult def);
    virtual bool OnDropFiles(wxCoord x, wxCoord y,
        const wxArrayString& filenames);
    virtual bool OnDropText(wxCoord x, wxCoord y, const wxString& text);
private:
    ExecuteSqlFrame* frameM;
    SqlEditor* editorM;

    wxFileDataObject* fileDataM;
    wxTextDataObject* textDataM;
};

SqlEditorDropTarget::SqlEditorDropTarget(ExecuteSqlFrame* frame,
        SqlEditor* editor)
    : frameM(frame), editorM(editor)
{
    wxDataObjectComposite* dataobj = new wxDataObjectComposite;
    dataobj->Add(fileDataM = new wxFileDataObject);
    dataobj->Add(textDataM = new wxTextDataObject);
    SetDataObject(dataobj);
}

wxDragResult SqlEditorDropTarget::OnData(wxCoord x, wxCoord y,
    wxDragResult def)
{
    if (!GetData())
        return wxDragNone;

    wxDataObjectComposite* dataobj = (wxDataObjectComposite*) m_dataObject;
    // test for wxDF_FILENAME
    if (dataobj->GetReceivedFormat() == fileDataM->GetFormat())
    {
        if (OnDropFiles(x, y, fileDataM->GetFilenames()))
            return def;
    }
    else
    // try everything else as dropped text
    if (OnDropText(x, y, textDataM->GetText()))
        return def;
    return wxDragNone;
}

bool SqlEditorDropTarget::OnDropFiles(wxCoord, wxCoord,
    const wxArrayString& filenames)
{
    return (filenames.GetCount() == 1 && frameM->loadSqlFile(filenames[0]));
}

// TODO: This needs to be reworked to use the tokenizer
//       Perhaps we could have a SelectStatement class, that would be able to:
//       - load the select statement
//       - alter some of it (add new table, column, etc.)
//       - dump statement back to editor
bool SqlEditorDropTarget::OnDropText(wxCoord, wxCoord, const wxString& text)
{
    if (text.Mid(0, 7) != "OBJECT:")
        return false;

    MetadataItem* m;
    if (!wxSscanf(text.Mid(7), "%p", &m))
        return false;
  
    DatabasePtr db = m->getDatabase();
    if (!frameM || db.get() != frameM->getDatabase())
    {
        wxMessageBox(_("Cannot use objects from different databases."),
            _("Wrong database."), wxOK | wxICON_WARNING);
        return false;
    }

    wxString columns;
    Table* t = 0;
    Column* c = dynamic_cast<Column*>(m);
    if (c)
        t = c->getTable();
    else
        t = dynamic_cast<Table*>(m);
    if (t == 0)
    {
        wxMessageBox(_("Only tables and table columns can be dropped."),
            _("Object type not supported."), wxOK | wxICON_WARNING);
        return false;
    }

    SelectStatement sstm(editorM->GetText());
    if (!sstm.isValidSelectStatement())
    {
        StatementBuilder sb;
        sb << kwSELECT << ' ' << kwFROM << ' '; // blank statement
        sstm.setStatement(sb);
    }

    // add the column(s)
    if (c)
    {
        sstm.addColumn(t->getQuotedName() + "." + c->getQuotedName());
    }
    else
    {
        t->ensureChildrenLoaded();
        for (ColumnPtrs::const_iterator it = t->begin(); it != t->end(); ++it)
        {
            sstm.addColumn(
                t->getQuotedName() + "." + (*it)->getQuotedName());
        }
    }

    // read in the table names, and find position where FROM clause ends
    std::vector<wxString> tableNames;
    sstm.getTables(tableNames);

    // if table is not there, add it
    if (std::find(tableNames.begin(), tableNames.end(), t->getQuotedName())
        == tableNames.end())
    {
        std::vector<ForeignKey> relatedTables;
        if (Table::tablesRelate(tableNames, t, relatedTables)) // foreign keys
        {
            wxArrayString as;
            for (std::vector<ForeignKey>::iterator it = relatedTables.begin();
                it != relatedTables.end(); ++it)
            {
                wxString addme = (*it).getReferencedTable() + ":  "
                    + (*it).getJoin(false); // false = unquoted
                if (as.Index(addme) == wxNOT_FOUND)
                    as.Add(addme);
            }
            wxString join_list;
            if (as.GetCount() > 1)    // let the user decide
            {
                int selected = ::wxGetSingleChoiceIndex(
                    _("Multiple foreign keys found"),
                    _("Select the desired table"), as);
                if (selected == -1)
                    return false;
                join_list = relatedTables[selected].getJoin(true /*quoted*/);
            }
            else
                join_list = relatedTables[0].getJoin(true);

            // FIXME: dummy test value
            // can_be_null = (check if any of the FK fields can be null)
            bool can_be_null = true;
            wxString joinType = (can_be_null ? "LEFT JOIN":"JOIN");
            sstm.addTable(t->getQuotedName(), joinType, join_list);
        }
        else
        {
            sstm.addTable(t->getQuotedName(), "CARTESIAN", "");
        }
    }

    editorM->SetText(sstm.getStatement());
    return true;
}

// Setup the Scintilla editor
SqlEditor::SqlEditor(wxWindow *parent, wxWindowID id)
    : SearchableEditor(parent, id), completionPopupM(nullptr)
{
    /*wxString s;
    if (config().getValue("SqlEditorFont", s) && !s.empty())
    {
        wxFont f;
        f.SetNativeFontInfo(s);
        if (f.Ok())
            StyleSetFont(wxSTC_STYLE_DEFAULT, f);
    }
    else
    {
        wxFont font(frlayoutconfig().getEditorFontSize(), wxFONTFAMILY_MODERN, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
        StyleSetFont(wxSTC_STYLE_DEFAULT, font);
    }

    int charset;
    if (config().getValue("SqlEditorCharset", charset))
        StyleSetCharacterSet(wxSTC_STYLE_DEFAULT, charset);
        */
    setup();
}

bool SqlEditor::hasSelection()
{
    return GetSelectionStart() != GetSelectionEnd();
}


void SqlEditor::markText(int start, int end)
{
    centerCaret(true);
    GotoPos(end);
    GotoPos(start);
    SetSelectionStart(start);
    SetSelectionEnd(end);
    centerCaret(false);
}

void SqlEditor::highlightText(int start, int end)
{
    SetIndicatorCurrent(0);
    IndicatorFillRange(start, end - start);
    hasActiveHighlightsM = true;
}

void SqlEditor::clearHighlights()
{
    if (!hasActiveHighlightsM)
        return;
    SetIndicatorCurrent(0);
    IndicatorClearRange(0, GetTextLength());
    hasActiveHighlightsM = false;
}

void SqlEditor::setChars(bool firebirdIdentifierOnly)
{
    wxString chars("_0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\"$");

    if (!firebirdIdentifierOnly)
    {
        // see Document::SetDefaultCharClasses in stc/Document.cxx
        for (int ch = 0x80; ch < 0x0100; ch++)
            if (isalnum(ch))
                chars += wxChar(ch);
    }
    SetWordChars(chars);
}

void SqlEditor::setKeywords(int odsMajor, int odsMinor)
{
    SetKeyWords(0, SqlTokenizer::getKeywordsString(SqlTokenizer::kwLowerCase,
        odsMajor, odsMinor));
}

//! This code has to be called each time the font has changed, so that the control updates
void SqlEditor::setup()
{

    int tabSize = config().get("sqlEditorTabSize", 4);

    SetTabWidth(tabSize);
    SetIndent(tabSize);
    SetUseTabs(false);
    SetTabIndents(true);

    SetBackSpaceUnIndents(true);
    AutoCompSetIgnoreCase(true);
    AutoCompSetAutoHide(true);        // info in ScintillaDoc.html file (in scintilla source package)

    /*SetMarginWidth(0, 40);            // turn on the linenumbers margin, set width to 40pixels
    SetMarginWidth(1, 0);             // turn off the folding margin
    SetMarginType(0, 1);              // set margin type to linenumbers
    */
    SetCaretLineVisible(true);
    SetAdditionalSelectionTyping(true);

    SetMargins(0, 0);
    SetMarginWidth(FR_LINENUMBERMARGIN, 40);
    SetMarginType(FR_LINENUMBERMARGIN, wxSTC_MARGIN_NUMBER);
    SetAutomaticFold(wxSTC_AUTOMATICFOLD_SHOW);

    if (config().get("sqlEditorShowEdge", false))
    {
        SetEdgeMode(wxSTC_EDGE_LINE);
        SetEdgeColumn(config().get("sqlEditorEdgeColumn", 50));
    }

    if (!config().get("sqlEditorSmartHomeKey", true))
        CmdKeyAssign(wxSTC_KEY_HOME, wxSTC_KEYMOD_NORM, wxSTC_CMD_HOMEDISPLAY);
        
    setupStyles();

    centerCaret(false);
}


BEGIN_EVENT_TABLE(SqlEditor, wxStyledTextCtrl)
    EVT_KEY_DOWN(SqlEditor::OnKeyDown)
    EVT_CONTEXT_MENU(SqlEditor::OnContextMenu)
    EVT_KILL_FOCUS(SqlEditor::OnKillFocus)
END_EVENT_TABLE()

void SqlEditor::OnKeyDown(wxKeyEvent& event)
{
    // Workaround for wxWidgets/Scintilla key-code collision where
    // WXK_CAPITAL (311) equals wxSTC_KEY_SUBTRACT (311), causing
    // Ctrl+Caps Lock to trigger zoom-out (#755).
    if (event.ControlDown() && event.GetKeyCode() == WXK_CAPITAL)
        return;
    event.Skip();
}

void SqlEditor::OnContextMenu(wxContextMenuEvent& event)
{
    if (isCompletionListActive() || CallTipActive())
        return;
    SetFocus();

    wxMenu m;
    m.Append(wxID_UNDO, _("&Undo"));
    m.Append(wxID_REDO, _("&Redo"));
    m.AppendSeparator();
    m.Append(wxID_CUT,    _("Cu&t"));
    m.Append(wxID_COPY,   _("&Copy"));
    m.Append(wxID_PASTE,  _("&Paste"));
    m.Append(wxID_DELETE, _("&Delete"));
    m.AppendSeparator();
    m.Append(wxID_SELECTALL,       _("Select &All"));
    m.Append(Cmds::Query_Execute_selection,
        _("E&xecute selected"));
    m.AppendSeparator();
    m.Append(Cmds::Query_Format, _("Format &SQL"));


    int slen = GetSelectionEnd() - GetSelectionStart();
    if (slen && slen < 50)     // something (small) is selected
    {
        wxString sel = GetSelectedText().Strip();
        size_t p = sel.find_first_of("\n\r\t");
        if (p != wxString::npos)
            sel.Remove(p);
        m.Append(Cmds::Find_Selected_Object,
            _("S&how properties for ") + sel);
    }
    PopupMenu(&m, calcContextMenuPosition(event.GetPosition(), this));
}

void SqlEditor::showCompletionList(int lenEntered, const wxString& words)
{
    // set this every time, so that a changed preference is used immediately
    const int rows = getCompletionListRows(config());
#ifdef __WXMAC__
    // a popup window would take the focus from the editor on macOS
    AutoCompSetMaxHeight(rows);
    AutoCompShow(lenEntered, words);
#else
    if (!completionPopupM)
    {
        completionPopupM = new CompletionPopup(this);
        completionPopupM->setResizeHandler([](int newRows, int newWidth)
        {
            config().setValue("AutoCompleteVisibleRows", newRows);
            config().setValue("AutoCompleteListWidth", newWidth);
        });
    }
    completionPopupM->setPreferredSize(rows,
        config().get("AutoCompleteListWidth", 0));
    completionPopupM->showList(lenEntered, wxSplit(words, ' ', '\0'));
#endif
}

bool SqlEditor::isCompletionListActive()
{
    return AutoCompActive() || (completionPopupM && completionPopupM->isActive());
}

void SqlEditor::cancelCompletionList()
{
    if (AutoCompActive())
        AutoCompCancel();
    if (completionPopupM)
        completionPopupM->cancel();
}

void SqlEditor::OnKillFocus(wxFocusEvent& event)
{
// Milan: this makes STC crash on Mac (tested on Mavericks and Yosemite with wx3.0.x
//        because showing autocomplete box makes the edit control use focus)
#ifndef __WXMAC__
    cancelCompletionList();
#endif
    if (CallTipActive())
        CallTipCancel();
    event.Skip();   // let the STC do it's job
}

void SqlEditor::setFont()
{
/*
    // step 1 of 2: set font
    wxFont f, f2;
    wxString s;        // since we can't get the font from control we ask config() for it
    if (config().getValue("SqlEditorFont", s) && !s.empty())
    {
        f.SetNativeFontInfo(s);
        f2 = ::wxGetFontFromUser(this, f);
    }
    else                // if config() doesn't have it, we'll use the default
    {
        wxFont font(frlayoutconfig().getEditorFontSize(), wxFONTFAMILY_MODERN, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
        f2 = ::wxGetFontFromUser(this, font);
    }

    if (!f2.Ok())    // user Canceled
        return;
    StyleSetFont(wxSTC_STYLE_DEFAULT, f2);

    // step 2 of 2: set charset
    std::map<wxString, int> sets;        // create human-readable names from wxSTC charsets
    sets["CHARSET_ANSI"] = 0;
    sets["CHARSET_EASTEUROPE"] = 238;
    sets["CHARSET_GB2312"] = 134;
    sets["CHARSET_HANGUL"] = 129;
    sets["CHARSET_HEBREW"] = 177;
    sets["CHARSET_SHIFTJIS"] = 128;
    #ifdef __WXMSW__
    sets["CHARSET_DEFAULT"] = 1;        // according to scintilla docs these only work on Windows
    sets["CHARSET_BALTIC"] = 186;        // so we won't offer them
    sets["CHARSET_CHINESEBIG5"] = 136;
    sets["CHARSET_GREEK"] = 161;
    sets["CHARSET_MAC"] = 77;
    sets["CHARSET_OEM"] = 255;
    sets["CHARSET_RUSSIAN"] = 204;
    sets["CHARSET_SYMBOL"] = 2;
    sets["CHARSET_TURKISH"] = 162;
    sets["CHARSET_JOHAB"] = 130;
    sets["CHARSET_ARABIC"] = 178;
    sets["CHARSET_VIETNAMESE"] = 163;
    sets["CHARSET_THAI"] = 222;
    #endif
    wxArrayString slist;  // copy to wxArrayString
    slist.Alloc(sets.size());
    std::map<wxString, int>::iterator it;
    for (it = sets.begin(); it != sets.end(); ++it)
        slist.Add((*it).first);

    wxString c = wxGetSingleChoice(_("Select charset to use"), _("Setting font for editor"), slist, this);
    if (c.IsEmpty())    // Canceled
        return;
    it = sets.find(c);
    if (it == sets.end())
        return;        // should never happen

    StyleSetCharacterSet(wxSTC_STYLE_DEFAULT, (*it).second);
    if (wxYES == wxMessageBox(_("Would you like to keep these settings permanently?"), _("SQL Editor"), wxYES_NO|wxICON_QUESTION))
    {
        wxString fontdesc = f2.GetNativeFontInfoDesc();
        if (!fontdesc.IsEmpty())
            config().setValue("SqlEditorFont", fontdesc);
        config().setValue("SqlEditorCharset", (*it).second);
    }
    setup();    // make control accept new settings
    showInformationDialog(wxGetTopLevelParent(this), _("The SQL editor font has been changed."),
        _("This setting affects only the SQL editor font. The font used in the result set data grid has to be changed separately."),
        AdvancedMessageDialogButtonsOk(), config(), "DIALOG_WarnFont", _("Do not show this information again"));
*/
}

void SqlEditor::setupStyles()
{
    SetLexer(wxSTC_LEX_SQL);
    stylerManager().assignGlobal(this);   // sets slot 32, then StyleClearAll → all slots = theme bg
    stylerManager().assignLexer(this);    // overrides SQL token slots with theme colors
    stylerManager().assignMargin(this);
    setKeywords(-1, -1);
    setChars(false);

    // Configure word-occurrence highlight indicator once instead of per match
    IndicatorSetStyle(0, wxSTC_INDIC_ROUNDBOX);
    IndicatorSetForeground(0, wxColour(wxT("blue")));
}

class ScrollAtEnd
{
private:
    wxStyledTextCtrl* controlM;
    wxStyledTextCtrl* control2M;
public:
    ScrollAtEnd(wxStyledTextCtrl* c, wxStyledTextCtrl* c2 = nullptr)
        : controlM(c), control2M(c2)
    {
    }
    ~ScrollAtEnd()
    {
        scroll();
    }
    void cancel()
    {
        controlM = nullptr;
        control2M = nullptr;
    }
    void scroll()
    {
        if (controlM)
            controlM->ScrollToLine(controlM->GetLineCount() - 1);
        if (control2M)
            control2M->ScrollToLine(control2M->GetLineCount() - 1);
    }
};

// The contents of an SQL editor, which can be a tab of the main window
class SqlEditorContents: public EmbeddedContents
{
public:
    SqlEditorContents(ExecuteSqlFrame* owner)
        : EmbeddedContents(owner), editorM(owner)
    {
    }

    ExecuteSqlFrame* getOwner() const { return editorM; }

private:
    ExecuteSqlFrame* editorM;
};

/* static */
ExecuteSqlFrame* ExecuteSqlFrame::fromWindow(wxWindow* window)
{
    for (; window; window = window->GetParent())
    {
        if (SqlEditorContents* contents = dynamic_cast<SqlEditorContents*>(window))
            return contents->getOwner();
        if (window->IsTopLevel())
            break;
    }
    return nullptr;
}

// MB: we don't use the 'parent' parameter here, because of some ugly bugs.
//     For example, if user clicks the 'drop trigger' link on the trigger
//     property page, it creates new ExecuteSqlFrame with trigger property
//     page as a parent. When dropping SQL statement is committed, it destroys
//     the trigger object and the observer pattern takes the trigger property
//     page down with it - since it is the parent of ExecuteSqlFrame it takes
//     down the ExecuteSqlFrame as well, and the code in commitTransaction
//     function keeps executing in an invalid object.
//     This is equivallent to 'delete this' in the middle of some function
//
//     I have hard-coded the app's top window as the parent to all SQL frames
//     here as a sure way to prevent the problem. I didn't go into removing
//     the parent parameter everywhere as we might want to find some nice way
//     to make this work, and maybe we won't want to have the top frame as a
//     parent sometime.
ExecuteSqlFrame::ExecuteSqlFrame(wxWindow* WXUNUSED(parent), int id,
        wxString title,
        DatabasePtr db, const wxPoint& pos, const wxSize& size, long style)
    : BaseFrame(wxTheApp->GetTopWindow(), id, title, pos, size, style),
        Observer(), databaseM(db.get()), databasePtrM(db)
{
    wxASSERT(db);
    embeddedM = SqlEditorHost::get() != nullptr;
    canMoveToTabM = embeddedM;

    loadingM = true;
    sashPositionM = 0;
    updateEditorCaretPosM = true;
    updateFrameTitleM = true;
    profilerCheckedM = false;
    profilerAvailableM = false;

    transactionIsolationLevelM = static_cast<fr::TransactionIsolationLevel>(config().get("transactionIsolationLevel", 1));
    transactionLockResolutionM = config().get("transactionLockResolution", true) ? fr::TransactionLockResolution::Wait : fr::TransactionLockResolution::NoWait;
    transactionAccessModeM = config().get("transactionAccessMode", false) ? fr::TransactionAccessMode::Read : fr::TransactionAccessMode::Write;
    showStatisticsM = config().get("SQLEditorShowStats", true);
    showProfilerM = config().get("SQLEditorShowProfiler", false);
    highlightWordText = config().get("highlightWordText", true);

    timerBlobEditorM.SetOwner(this, TIMER_ID_UPDATE_BLOB);
    timerFilterDebounceM.SetOwner(this, TIMER_ID_FILTER_DEBOUNCE);
    timerHighlightDebounceM.SetOwner(this, TIMER_ID_HIGHLIGHT_DEBOUNCE);

    // first, in a tab the toolbar is a child of the contents
    panel_contents = new SqlEditorContents(this);

    buildToolbar(CommandManager::get());
    buildMainMenu(CommandManager::get());

    panel_env_banner = new wxPanel(panel_contents, -1);
    wxBoxSizer* sizer_banner = new wxBoxSizer(wxHORIZONTAL);
    label_env_banner = new wxStaticText(panel_env_banner, -1, wxEmptyString);
    wxFont font = label_env_banner->GetFont();
    font.SetWeight(wxFONTWEIGHT_BOLD);
    label_env_banner->SetFont(font);
    label_env_banner->SetForegroundColour(*wxWHITE);
    sizer_banner->Add(label_env_banner, 1, wxALL | wxALIGN_CENTER, 4);
    panel_env_banner->SetSizer(sizer_banner);
    panel_env_banner->Hide();

    splitter_window_1 = new wxSplitterWindow(panel_contents, -1);
    styled_text_ctrl_sql = new SqlEditor(splitter_window_1, ID_stc_sql);

    //Fold
    //styled_text_ctrl_sql->Bind(wxEVT_STC_MARGINCLICK, &ExecuteSqlFrame::onMarginClick, this);
    //styled_text_ctrl_sql->Bind(wxEVT_STC_STYLENEEDED, &ExecuteSqlFrame::onStyleNeeded, this);

    notebook_1 = new wxNotebook(splitter_window_1, -1, wxDefaultPosition,
        wxDefaultSize, 0);
    config().attachObserver(this, false);
    stylerManager().attachObserver(this, false);

    notebook_pane_1 = new wxPanel(notebook_1, -1);
    wxBoxSizer* sizerPane1 = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer* sizerStatsBar = new wxBoxSizer(wxHORIZONTAL);
    sizerStatsBar->Add(new wxStaticText(notebook_pane_1, wxID_ANY,
        _("Current execution")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 2);
    sizerStatsBar->AddStretchSpacer(1);
    wxButton* btnStatsExpand = new wxButton(notebook_pane_1, wxID_ANY,
        _("Expand All"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    wxButton* btnStatsCollapse = new wxButton(notebook_pane_1, wxID_ANY,
        _("Collapse All"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    btnStatsExpand->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnStatsExpandAll, this);
    btnStatsCollapse->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnStatsCollapseAll, this);
    sizerStatsBar->Add(btnStatsExpand, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    sizerStatsBar->Add(btnStatsCollapse, 0, wxALIGN_CENTER_VERTICAL);
    sizerPane1->Add(sizerStatsBar, 0, wxEXPAND | wxALL, 4);

    styled_text_ctrl_stats = new StatsOutputCtrl(notebook_pane_1, wxID_ANY, false);
    sizerPane1->Add(styled_text_ctrl_stats, 1, wxEXPAND);
    notebook_pane_1->SetSizer(sizerPane1);
    notebook_1->AddPage(notebook_pane_1, _("Statistics"));

    notebook_pane_stats_history = new wxPanel(notebook_1, -1);
    wxBoxSizer* sizerHistPane = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer* sizerHistBar = new wxBoxSizer(wxHORIZONTAL);
    label_stats_history_status = new wxStaticText(
        notebook_pane_stats_history, wxID_ANY, _("Session execution history"));
    sizerHistBar->Add(label_stats_history_status, 0,
        wxALIGN_CENTER_VERTICAL | wxLEFT, 2);
    sizerHistBar->AddStretchSpacer(1);
    wxButton* btnHistExpand = new wxButton(notebook_pane_stats_history, wxID_ANY,
        _("Expand All"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    wxButton* btnHistCollapse = new wxButton(notebook_pane_stats_history, wxID_ANY,
        _("Collapse All"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    wxButton* btnHistClear = new wxButton(notebook_pane_stats_history, wxID_ANY,
        _("Clear"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    btnHistExpand->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnStatsHistoryExpandAll, this);
    btnHistCollapse->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnStatsHistoryCollapseAll, this);
    btnHistClear->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnStatsHistoryClear, this);
    sizerHistBar->Add(btnHistExpand, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    sizerHistBar->Add(btnHistCollapse, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 4);
    sizerHistBar->Add(btnHistClear, 0, wxALIGN_CENTER_VERTICAL);
    sizerHistPane->Add(sizerHistBar, 0, wxEXPAND | wxALL, 4);

    styled_text_ctrl_stats_history = new StatsOutputCtrl(
        notebook_pane_stats_history, wxID_ANY, true);
    styled_text_ctrl_stats_history->setClearHistoryCallback([this]() {
        wxCommandEvent dummy;
        OnStatsHistoryClear(dummy);
    });
    sizerHistPane->Add(styled_text_ctrl_stats_history, 1, wxEXPAND);
    notebook_pane_stats_history->SetSizer(sizerHistPane);
    if (config().get("SQLEditorShowStatsHistory", true))
        notebook_1->AddPage(notebook_pane_stats_history, _("Statistics History"));
    else
        notebook_pane_stats_history->Hide();

    notebook_pane_2 = new wxPanel(notebook_1, -1);
    wxBoxSizer* sizer_data_pane = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer* sizer_filter = new wxBoxSizer(wxHORIZONTAL);
    sizer_filter->Add(new wxStaticText(notebook_pane_2, -1, _("Filter:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 5);

    text_ctrl_filter = new wxTextCtrl(notebook_pane_2, ID_text_ctrl_filter, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
    text_ctrl_filter->SetHint(_("Type to filter results in real-time..."));
    sizer_filter->Add(text_ctrl_filter, 1, wxEXPAND | wxRIGHT, 5);

    button_clear_filter = new wxButton(notebook_pane_2, ID_button_clear_filter, _("Clear"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    sizer_filter->Add(button_clear_filter, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);

    label_filter_count = new wxStaticText(notebook_pane_2, -1, _("0 rows"));
    sizer_filter->Add(label_filter_count, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 2);

    sizer_data_pane->Add(sizer_filter, 0, wxEXPAND | wxALL, 4);
    grid_data = new DataGrid(notebook_pane_2, ID_grid_data);
    sizer_data_pane->Add(grid_data, 1, wxEXPAND);
    notebook_pane_2->SetSizer(sizer_data_pane);
    notebook_1->AddPage(notebook_pane_2, _("Data"));

    notebook_pane_plan = new wxPanel(notebook_1, -1);
    wxBoxSizer* sizer_plan = new wxBoxSizer(wxVERTICAL);
    tree_query_plan = new wxTreeCtrl(notebook_pane_plan, -1, wxDefaultPosition, wxDefaultSize,
        wxTR_HAS_BUTTONS | wxTR_LINES_AT_ROOT | wxTR_DEFAULT_STYLE);
    sizer_plan->Add(tree_query_plan, 1, wxEXPAND);
    notebook_pane_plan->SetSizer(sizer_plan);
    notebook_1->AddPage(notebook_pane_plan, _("Query Plan"));

    notebook_pane_3 = new wxPanel(notebook_1, -1);
    wxBoxSizer* sizer_profiler = new wxBoxSizer(wxVERTICAL);
    grid_profiler_psql = new DataGrid(notebook_pane_3, -1);
    grid_profiler_rs = new DataGrid(notebook_pane_3, -1);
    sizer_profiler->Add(new wxStaticText(notebook_pane_3, -1, _("PSQL Statistics")), 0, wxALL, 5);
    sizer_profiler->Add(grid_profiler_psql, 1, wxEXPAND);
    sizer_profiler->Add(new wxStaticText(notebook_pane_3, -1, _("Record Source Statistics")), 0, wxALL, 5);
    sizer_profiler->Add(grid_profiler_rs, 1, wxEXPAND);
    notebook_pane_3->SetSizer(sizer_profiler);
    if (databaseM->getODSVersion().isFB50OrHigher())
        notebook_1->AddPage(notebook_pane_3, _("Profiler"));
    else
        notebook_pane_3->Hide();

    // no wxSTB_SHOW_TIPS: updateConnectionStatus() sets its own tooltip
    // (with the wire encryption), which wx does not allow together with
    // the automatic tooltips for ellipsized fields (issue #831)
    if (embeddedM)
    {
        // in the tab, above the status bar of the main window
        wxStatusBar* statusBar = new wxStatusBar(panel_contents,
            wxID_ANY, wxSTB_DEFAULT_STYLE & ~(wxSTB_SHOW_TIPS | wxSTB_SIZEGRIP));
        statusBar->SetFieldsCount(4);
        statusbar_1 = statusBar;
    }
    else
        statusbar_1 = CreateStatusBar(4, wxSTB_DEFAULT_STYLE & ~wxSTB_SHOW_TIPS);
    SetStatusBarPane(-1);
    button_status_cancel = new wxButton(statusbar_1, Cmds::Query_Cancel,
        _("Cancel"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    button_status_cancel->SetToolTip(
        CommandManager::get().getToolbarHint(_("Cancel execution or fetch"), Cmds::Query_Cancel));
    button_status_cancel->Hide();
    button_status_cancel->Bind(wxEVT_BUTTON, &ExecuteSqlFrame::OnMenuCancel, this);
    statusbar_1->Bind(wxEVT_SIZE, &ExecuteSqlFrame::OnStatusBarSize, this);

    editBlobDlgM = 0;

    set_properties();
    do_layout();

    // observe database object to close on disconnect / destruction
    databaseM->attachObserver(this, false);

    executedStatementsM.clear();
    inTransaction(false);    // enable/disable controls
    setKeywords();           // set words for autocomplete feature

    historyPositionM = StatementHistory::get(databaseM).size();

    // set drop target for DnD
    styled_text_ctrl_sql->SetDropTarget(
        new SqlEditorDropTarget(this, styled_text_ctrl_sql));

    setViewMode(false, vmEditor);
    loadingM = false;
    setupStyles();
    updateEnvironmentBanner();
    populateConnectionSwitcher();

    // Ask the server for the connection's wire encryption only after the
    // frame has been shown, so a slow server cannot delay opening the
    // SQL editor (issue #822).
    CallAfter(&ExecuteSqlFrame::updateSecurityStatus);
}

//! The connection field gets most of the free space, the rows fetched and
//! caret position fields only as much as their texts need (issue #826).
void ExecuteSqlFrame::setStatusBarWidths()
{
    if (!statusbar_1)
        return;
    // field width needed for the widest of the given texts
    auto fieldWidth = [this](std::initializer_list<wxString> texts)
    {
        int width = 0;
        for (const wxString& text : texts)
            width = std::max(width, statusbar_1->GetTextExtent(text).GetWidth());
        return width + FromDIP(16);    // borders and padding
    };
    int statusbar_widths[] = {
        -3,
        fieldWidth({ formatGridFetchStatusText(9999999, false),
            wxString::Format(_("%d row%s affected directly."), 9999999, "s") }),
        fieldWidth({ "99999 : 9999", _("File saved") }),
        -2
    };
    statusbar_1->SetStatusWidths(4, statusbar_widths);
}

//! Shows the connection in the first status bar field, and the full
//! connection and wire encryption in the status bar tooltip, as the field
//! may be too narrow for long database paths (issue #826).
void ExecuteSqlFrame::updateConnectionStatus()
{
    if (!statusbar_1 || !databaseM)
        return;
    wxString info = databaseM->getConnectionInfoString();
    statusbar_1->SetStatusText(info, 0);
    if (!wireCryptStatusM.empty())
        info += "\n" + wxString::Format(_("WireCrypt: %s"), wireCryptStatusM.c_str());
    statusbar_1->SetToolTip(info);
}

void ExecuteSqlFrame::updateSecurityStatus()
{
    if (!databaseM)
        return;
    // the authentication method needs a (potentially slow) MON$ATTACHMENTS
    // query, so it is not shown here
    DatabaseSecurityStatus sec =
        databaseM->getCachedSecurityProtocolStatus(false);
    wireCryptStatusM = sec.wireEncryption;
    updateConnectionStatus();
}

Database* ExecuteSqlFrame::getDatabase() const
{
    return databaseM;
}

bool ExecuteSqlFrame::isTransactionStarted()
{
    if (transactionM == nullptr)
        return false;
    if (isExecutingM)
        return inTransactionM;
    try
    {
        return transactionM->isActive();
    }
    catch (std::exception&)
    {
        transactionM = nullptr;
        statementM = nullptr;
        inTransaction(false);
        executedStatementsM.clear();
        return false;
    }
}


void ExecuteSqlFrame::buildToolbar(CommandManager& cm)
{
    if (embeddedM)
    {
        toolBarM = new wxToolBar(panel_contents, wxID_ANY, wxDefaultPosition,
            wxDefaultSize, wxTB_FLAT | wxTB_HORIZONTAL);
    }
    else
        toolBarM = CreateToolBar(wxTB_FLAT | wxTB_HORIZONTAL, wxID_ANY);

    wxSize bmpSize = wxArtProvider::GetSizeHint(wxART_TOOLBAR);
    if (bmpSize == wxDefaultSize)
        bmpSize = wxSize(24, 24);
    toolBarM->SetToolBitmapSize(bmpSize);

    toolBarM->AddTool(wxID_NEW, _("New"),
        wxArtProvider::GetBitmapBundle(wxART_NEW, wxART_TOOLBAR),
        cm.getToolbarHint(_("New window"), wxID_NEW));
    toolBarM->AddTool(wxID_OPEN, _("Open"),
        wxArtProvider::GetBitmapBundle(wxART_FILE_OPEN, wxART_TOOLBAR),
        cm.getToolbarHint(_("Load a file"), wxID_OPEN));
    toolBarM->AddTool(wxID_SAVE, _("Save"),
        wxArtProvider::GetBitmapBundle(wxART_FILE_SAVE, wxART_TOOLBAR),
        cm.getToolbarHint(_("Save to file"), wxID_SAVE));
    toolBarM->AddTool(wxID_SAVEAS, _("Save as"),
        wxArtProvider::GetBitmapBundle(wxART_FILE_SAVE_AS, wxART_TOOLBAR),
        cm.getToolbarHint(_("Save under different name"), wxID_SAVEAS));
    toolBarM->AddSeparator();

    toolBarM->AddTool(wxID_BACKWARD, _("Back"),
        wxArtProvider::GetBitmapBundle(wxART_GO_BACK, wxART_TOOLBAR),
        cm.getToolbarHint(_("Go to previous statement"), wxID_BACKWARD));
    toolBarM->AddTool(wxID_FORWARD, _("Next"),
        wxArtProvider::GetBitmapBundle(wxART_GO_FORWARD, wxART_TOOLBAR),
        cm.getToolbarHint(_("Go to next statement"), wxID_FORWARD));
    toolBarM->AddTool(Cmds::History_Search, _("History"),
        wxArtProvider::GetBitmapBundle(ART_History, wxART_TOOLBAR),
        cm.getToolbarHint(_("Browse and search statement history"), Cmds::History_Search));
    toolBarM->AddSeparator();

    toolBarM->AddTool(Cmds::Query_Execute, _("Execute"),
        wxArtProvider::GetBitmapBundle(ART_ExecuteStatement, wxART_TOOLBAR),
        cm.getToolbarHint(_("Execute statement(s)"), Cmds::Query_Execute));
    toolBarM->AddTool(Cmds::Query_Cancel, _("Cancel"),
        wxArtProvider::GetBitmapBundle(ART_CancelExecution, wxART_TOOLBAR),
        cm.getToolbarHint(_("Cancel execution"), Cmds::Query_Cancel));
    toolBarM->AddTool(Cmds::Query_Show_plan, _("Show plan"),
        wxArtProvider::GetBitmapBundle(ART_ShowExecutionPlan, wxART_TOOLBAR),
        cm.getToolbarHint(_("Show query execution plan"), Cmds::Query_Show_plan));
    toolBarM->AddTool(Cmds::Query_Explain, _("Explain statement"),
        wxArtProvider::GetBitmapBundle(ART_Explain, wxART_TOOLBAR),
        cm.getToolbarHint(_("Show explained query plan (FB 6.0+)"), Cmds::Query_Explain));
    toolBarM->AddTool(Cmds::Query_Show_Profiler, _("Profiler"),
        wxArtProvider::GetBitmapBundle(ART_ShowProfiler, wxART_TOOLBAR),
        cm.getToolbarHint(_("Display SQL/PSQL Profiler"), Cmds::Query_Show_Profiler),
        wxITEM_CHECK);
    toolBarM->AddTool(Cmds::Query_Commit, _("Commit"),
        wxArtProvider::GetBitmapBundle(ART_CommitTransaction, wxART_TOOLBAR),
        cm.getToolbarHint(_("Commit transaction"), Cmds::Query_Commit));
    toolBarM->AddTool(Cmds::Query_Rollback, _("Rollback"),
        wxArtProvider::GetBitmapBundle(ART_RollbackTransaction, wxART_TOOLBAR),
        cm.getToolbarHint(_("Rollback transaction"), Cmds::Query_Rollback));
    toolBarM->AddSeparator();

    toolBarM->AddTool(Cmds::View_SplitView, _("Toggle split view"),
        wxArtProvider::GetBitmapBundle(ART_ToggleView, wxART_TOOLBAR),
        cm.getToolbarHint(_("Toggle split view"), Cmds::View_SplitView),
        wxITEM_CHECK);

    toolBarM->AddSeparator();
    choice_connection_switcher = new wxChoice(toolBarM, ID_choice_connection_switcher);
    populateConnectionSwitcher();
    int choiceWidth = std::clamp(
        choice_connection_switcher->GetBestSize().GetWidth(),
        FromDIP(180), FromDIP(360));
    choice_connection_switcher->SetMinSize(wxSize(choiceWidth, -1));
    choice_connection_switcher->SetSize(wxSize(choiceWidth, -1));
    toolBarM->AddControl(choice_connection_switcher, _("Database Connection"));

    toolBarM->AddSeparator();
    toolBarM->AddTool(Cmds::DataGrid_Insert_row, _("Insert row(s)"),
        wxArtProvider::GetBitmapBundle(ART_InsertRow, wxART_TOOLBAR),
        cm.getToolbarHint(_("Insert row(s) into recordset"), Cmds::DataGrid_Insert_row));
    toolBarM->AddTool(Cmds::DataGrid_Delete_row, _("Delete row(s)"),
        wxArtProvider::GetBitmapBundle(ART_DeleteRow, wxART_TOOLBAR),
        cm.getToolbarHint(_("Delete row(s) from recordset"), Cmds::DataGrid_Delete_row));

    toolBarM->Realize();
}

void ExecuteSqlFrame::buildMainMenu(CommandManager& cm)
{
    menuBarM = new wxMenuBar();

    wxMenu* fileMenu = new wxMenu(); // dynamic menus, created at runtime
    fileMenu->Append(wxID_NEW,
        cm.getMainMenuItemText(_("&New..."), wxID_NEW));
    fileMenu->Append(wxID_OPEN,
        cm.getMainMenuItemText(_("&Open..."), wxID_OPEN));
    fileMenu->Append(wxID_SAVE,
        cm.getMainMenuItemText(_("&Save"), wxID_SAVE));
    fileMenu->Append(wxID_SAVEAS,
        cm.getMainMenuItemText(_("Save &As..."), wxID_SAVEAS));
    fileMenu->AppendSeparator();
    fileMenu->Append(wxID_CLOSE,
        cm.getMainMenuItemText(_("&Close"), wxID_CLOSE));
    menuBarM->Append(fileMenu, _("&File"));

    wxMenu* editMenu = new wxMenu();
    editMenu->Append(wxID_UNDO,
        cm.getMainMenuItemText(_("&Undo"), wxID_UNDO));
    editMenu->Append(wxID_REDO,
        cm.getMainMenuItemText(_("&Redo"), wxID_REDO));
    editMenu->AppendSeparator();
    editMenu->Append(wxID_CUT,
        cm.getMainMenuItemText(_("Cu&t"), wxID_CUT));
    editMenu->Append(wxID_COPY,
        cm.getMainMenuItemText(_("&Copy"), wxID_COPY));
    editMenu->Append(wxID_PASTE,
        cm.getMainMenuItemText(_("&Paste"), wxID_PASTE));
    editMenu->Append(wxID_DELETE,
        cm.getMainMenuItemText(_("&Delete"), wxID_DELETE));
    editMenu->AppendSeparator();
    editMenu->Append(wxID_SELECTALL,
        cm.getMainMenuItemText(_("Select &all"), wxID_SELECTALL));
    editMenu->AppendSeparator();
    editMenu->Append(wxID_REPLACE,
        cm.getMainMenuItemText(_("Fi&nd and replace"), wxID_REPLACE));
    editMenu->AppendSeparator();
    editMenu->Append(Cmds::Query_Format,
        cm.getMainMenuItemText(_("Format &SQL"), Cmds::Query_Format));
    menuBarM->Append(editMenu, _("&Edit"));


    wxMenu* viewMenu = new wxMenu();
    viewMenu->AppendRadioItem(Cmds::View_Editor,
        cm.getMainMenuItemText(_("Sql &editor"), Cmds::View_Editor));
    viewMenu->AppendRadioItem(Cmds::View_Statistics,
        cm.getMainMenuItemText(_("&Log view"), Cmds::View_Statistics));
    viewMenu->AppendRadioItem(Cmds::View_Data,
        cm.getMainMenuItemText(_("&Data grid"), Cmds::View_Data));
    viewMenu->AppendSeparator();
    viewMenu->AppendCheckItem(Cmds::View_SplitView,
        cm.getMainMenuItemText(_("&Split view"), Cmds::View_SplitView));
    viewMenu->AppendSeparator();
    if (canMoveToTabM)
    {
        viewMenu->Append(Cmds::View_MoveToWindow,
            _("Move to separate &window"));
        SqlEditorHost* host = SqlEditorHost::get();
        if (host && host->hasDockablePanes())
        {
            viewMenu->Append(Cmds::Menu_ResetWindowLayout,
                _("Reset window &layout"));
        }
        viewMenu->AppendSeparator();
    }
    viewMenu->AppendCheckItem(Cmds::View_Wrap_long_lines,
        _("&Wrap long lines"));
    menuBarM->Append(viewMenu, _("&View"));

    wxMenu* historyMenu = new wxMenu();
    historyMenu->Append(wxID_FORWARD, _("&Next"));
    historyMenu->Append(wxID_BACKWARD, _("&Previous"));
    historyMenu->AppendSeparator();
    historyMenu->Append(Cmds::History_Search, _("&Search"));
    historyMenu->AppendSeparator();
    historyMenu->AppendCheckItem(Cmds::History_EnableLogging,
        _("&Enable logging"));
    menuBarM->Append(historyMenu, _("&History"));

    wxMenu* statementMenu = new wxMenu();
    statementMenu->Append(Cmds::Query_Execute,
        cm.getMainMenuItemText(_("&Execute"), Cmds::Query_Execute));
    statementMenu->Append(Cmds::Query_Execute_and_Fetch_All,
        cm.getMainMenuItemText(_("Execute and Fetch &All"), Cmds::Query_Execute_and_Fetch_All));
    statementMenu->Append(Cmds::Query_Cancel,
        cm.getMainMenuItemText(_("C&ancel execution"), Cmds::Query_Cancel));
    statementMenu->Append(Cmds::Query_Show_plan,
        cm.getMainMenuItemText(_("Show execution &plan"), Cmds::Query_Show_plan));
    statementMenu->Append(Cmds::Query_Explain,
        cm.getMainMenuItemText(_("Explain statement (FB 6.0+)"), Cmds::Query_Explain));
    statementMenu->AppendCheckItem(Cmds::Query_Show_Statistics,
        cm.getMainMenuItemText(_("Display detailed query statistics"), Cmds::Query_Show_Statistics));
    statementMenu->AppendCheckItem(Cmds::Query_Show_Profiler,
        cm.getMainMenuItemText(_("Display SQL/PSQL Profiler"), Cmds::Query_Show_Profiler));
    statementMenu->Append(Cmds::Query_Execute_selection,
        cm.getMainMenuItemText(_("Execute &selection"), Cmds::Query_Execute_selection));
    statementMenu->Append(Cmds::Query_Execute_from_cursor,
        cm.getMainMenuItemText(_("Exec&ute from cursor"), Cmds::Query_Execute_from_cursor));
    statementMenu->Append(Cmds::Query_BatchImport,
        cm.getMainMenuItemText(_("Batch SQL &Import..."), Cmds::Query_BatchImport));
    statementMenu->AppendSeparator();

    wxMenu* stmtPropMenu = new wxMenu();
    stmtPropMenu->AppendRadioItem(Cmds::Query_TransactionConcurrency,
        cm.getMainMenuItemText(_("Concurrency isolation mode"), Cmds::Query_TransactionConcurrency));
    stmtPropMenu->AppendRadioItem(Cmds::Query_TransactionReadDirty,
        cm.getMainMenuItemText(_("Read committed (record version) isolation mode"), Cmds::Query_TransactionReadDirty));
    stmtPropMenu->AppendRadioItem(Cmds::Query_TransactionReadCommitted,
        cm.getMainMenuItemText(_("Read committed (no record version) isolation mode"), Cmds::Query_TransactionReadCommitted));
    stmtPropMenu->AppendRadioItem(Cmds::Query_TransactionReadConsistency,
        cm.getMainMenuItemText(_("Read consistency isolation mode"), Cmds::Query_TransactionReadConsistency));
    stmtPropMenu->AppendRadioItem(Cmds::Query_TransactionConsistency,
        cm.getMainMenuItemText(_("Consistency isolation mode"), Cmds::Query_TransactionConsistency));
    stmtPropMenu->AppendSeparator();
    stmtPropMenu->AppendCheckItem(Cmds::Query_TransactionLockResolution,
        cm.getMainMenuItemText(_("Wait for lock resolution"), Cmds::Query_TransactionLockResolution));
    stmtPropMenu->AppendSeparator();
    stmtPropMenu->AppendCheckItem(Cmds::Query_TransactionReadOnly,
        cm.getMainMenuItemText(_("Read only transaction"), Cmds::Query_TransactionReadOnly));
    statementMenu->AppendSubMenu(stmtPropMenu, _("Transaction settings"));

    statementMenu->AppendSeparator();
    statementMenu->Append(Cmds::Query_Commit,
        cm.getMainMenuItemText(_("&Commit transaction"), Cmds::Query_Commit));
    statementMenu->Append(Cmds::Query_Rollback,
        cm.getMainMenuItemText(_("&Rollback transaction"), Cmds::Query_Rollback));
    statementMenu->AppendSeparator();
    statementMenu->Append(Cmds::Query_Reconnect,
        cm.getMainMenuItemText(_("Reconnec&t database"), Cmds::Query_Reconnect));
    menuBarM->Append(statementMenu, _("&Statement"));

    wxMenu* gridMenu = new wxMenu();
    gridMenu->Append(Cmds::DataGrid_Insert_row,      _("I&nsert row"));
    gridMenu->Append(Cmds::DataGrid_Delete_row,      _("&Delete row"));
    gridMenu->AppendSeparator();
    gridMenu->Append(wxID_COPY,                      _("&Copy"));
    gridMenu->Append(Cmds::DataGrid_Copy_as_insert,  _("Copy &as insert statements"));
    gridMenu->Append(Cmds::DataGrid_Copy_as_update,  _("Copy as &update statements"));
    gridMenu->Append(Cmds::DataGrid_Copy_as_upins, _("Copy as update insert statements"));
    gridMenu->AppendSeparator();
    gridMenu->Append(Cmds::DataGrid_EditBlob, _("Edit BLOB..."));
    gridMenu->Append(Cmds::DataGrid_ImportBlob, _("Import BLOB from file..."));
    gridMenu->Append(Cmds::DataGrid_ExportBlob, _("Save BLOB to file..."));
    gridMenu->AppendSeparator();
    gridMenu->Append(Cmds::DataGrid_SetFieldToNULL,  _("Set field to &NULL"));
    gridMenu->AppendSeparator();
    gridMenu->Append(Cmds::DataGrid_FetchAll,        _("&Fetch all records"));
    gridMenu->Append(Cmds::DataGrid_CancelFetchAll,  _("&Stop fetching all records"));
    gridMenu->AppendSeparator();
    gridMenu->Append(Cmds::DataGrid_AutofitColumns,  _("Best fit all &columns"));
    gridMenu->Append(Cmds::DataGrid_AutofitRows,     _("Best fit all &rows"));
    gridMenu->AppendSeparator();
    gridMenu->Append(Cmds::DataGrid_Export_data,     _("&Export data..."));
    gridMenu->Append(Cmds::DataGrid_Save_as_html,    _("Save as &html"));
    gridMenu->Append(Cmds::DataGrid_Save_as_csv,     _("Save as cs&v"));
    gridMenu->Append(Cmds::DataGrid_Save_as_tsv,     _("Save as &tsv"));
    gridMenu->Append(Cmds::DataGrid_Save_as_json,    _("Save as &json"));
    gridMenu->Append(Cmds::DataGrid_Save_as_xml,     _("Save as &xml"));
    gridMenu->Append(Cmds::DataGrid_Save_as_excel,   _("Save as &excel"));
    gridMenu->Append(Cmds::DataGrid_Save_as_markdown,_("Save as &markdown"));
    gridMenu->AppendSeparator();
    gridMenu->AppendCheckItem(Cmds::DataGrid_Log_changes, _("&Log data changes"));
    menuBarM->Append(gridMenu, _("&Grid"));

    // in a tab the main window shows the menu bar while the tab has the focus
    if (!embeddedM)
        SetMenuBar(menuBarM);

    // logging is always enabled by default
    menuBarM->Check(Cmds::History_EnableLogging, true);
}

void ExecuteSqlFrame::set_properties()
{
    SetSize(wxSize(628, 488));

    setStatusBarWidths();

    updateConnectionStatus();
    statusbar_1->SetStatusText("Rows fetched", 1);
    statusbar_1->SetStatusText("Transaction status", 3);

    grid_data->SetTable(new DataGridTable(statementM, databaseM), true);
    grid_data->SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
    splitter_window_1->Initialize(styled_text_ctrl_sql);
    viewModeM = vmEditor;

    SetIcon(wxArtProvider::GetIcon(ART_ExecuteSqlFrame, wxART_FRAME_ICON));

    closeWhenTransactionDoneM = false;
    autoCommitM = config().get("autoCommitDDL", false);
}

void ExecuteSqlFrame::positionStatusBarCancelButton()
{
    if (!statusbar_1 || !button_status_cancel)
        return;

    wxRect rect;
    if (!statusbar_1->GetFieldRect(3, rect) || rect.width <= 0 || rect.height <= 0)
        return;

    wxSize btnSize = button_status_cancel->GetBestSize();
    int btnWidth = std::min(btnSize.GetWidth() + 8, std::max(40, rect.width / 2));
    int btnHeight = std::max(16, rect.height - 2);
    int x = rect.x + rect.width - btnWidth - 2;
    int y = rect.y + (rect.height - btnHeight) / 2;
    button_status_cancel->SetSize(x, y, btnWidth, btnHeight);
}

void ExecuteSqlFrame::OnStatusBarSize(wxSizeEvent& event)
{
    positionStatusBarCancelButton();
    event.Skip();
}

void ExecuteSqlFrame::do_layout()
{
    // splitter is only control in panel_contents
    wxBoxSizer* sizerContents = new wxBoxSizer(wxVERTICAL);
    if (embeddedM)
        sizerContents->Add(toolBarM, 0, wxEXPAND);
    sizerContents->Add(panel_env_banner, 0, wxEXPAND);
    sizerContents->Add(splitter_window_1, 1, wxEXPAND);
    if (embeddedM)
        sizerContents->Add(statusbar_1, 0, wxEXPAND);
    panel_contents->SetSizer(sizerContents);
    sizerContents->Fit(this);
    sizerContents->SetSizeHints(this);
}

void ExecuteSqlFrame::updateEnvironmentBanner()
{
    if (!databaseM || !panel_env_banner || !label_env_banner)
        return;

    if (databaseM->isProductionEnvironment())
    {
        label_env_banner->SetLabel(wxString::Format(_("[!] WARNING: PRODUCTION DATABASE (%s) - EXECUTE WITH CAUTION"), databaseM->getName_().c_str()));
        panel_env_banner->Show();
    }
    else if (databaseM->isStagingEnvironment())
    {
        label_env_banner->SetLabel(wxString::Format(_("[STAGING] Database: %s"), databaseM->getName_().c_str()));
        panel_env_banner->Show();
    }
    else
    {
        panel_env_banner->Hide();
    }
    if (panel_env_banner->IsShown())
    {
        const wxString profile = databaseM->getEnvironmentProfile();
        panel_env_banner->SetBackgroundColour(getEnvironmentColour(profile));
        label_env_banner->SetForegroundColour(getEnvironmentTextColour(profile));
        panel_env_banner->Refresh();
    }
    panel_contents->Layout();
    updateTabEnvironment();
}

void ExecuteSqlFrame::updateTabEnvironment()
{
    SqlEditorHost* host = SqlEditorHost::get();
    if (!embeddedShownM || !databaseM || !host)
        return;
    host->setSqlEditorEnvironment(panel_contents,
        databaseM->getEnvironmentProfile());
    // the label and the tooltip of the tab name the database
    updateFrameTitle();
}

bool ExecuteSqlFrame::doCanClose()
{
    if (isExecutingM || inParseStatementsM)
    {
        closeRequestedM = true;
        cancelExecution();
        return false;
    }
    if (grid_data && isGridBackgroundFetching())
        grid_data->cancelFetchAll();

    bool saveFile = false;
    if (filenameM.IsOk() && styled_text_ctrl_sql->GetModify())
    {
        Raise();
        int res = showQuestionDialog(this, _("Do you want to save changes to the file?"),
            wxString::Format(_("You have made changes to the file\n\n%s\n\nwhich will be lost if you close without saving."),
            filenameM.GetFullPath().c_str()),
            AdvancedMessageDialogButtonsYesNoCancel(_("&Save"), _("Do&n't Save")));
        if (res != wxYES && res != wxNO)
            return false;
        saveFile = res == wxYES;
    }

    if (databaseM && databaseM->isConnected() && isTransactionStarted())
    {
        Raise();
        int res = showQuestionDialog(this, _("Do you want to commit the active transaction?"),
            _("If you don't commit the transaction then it will be automatically rolled back, and all changes made by statements executed in this transaction will be lost."),
            AdvancedMessageDialogButtonsYesNoCancel(_("&Commit Transaction"), _("&Rollback Transaction")),
            config(), "DIALOG_ActiveTransaction", _("Don't ask again, &always commit/rollback"));
        if (res != wxYES && res != wxNO)
            return false;
        if (res == wxYES && !commitTransaction())
            return false;
        if (res == wxNO && !rollbackTransaction())
            return false;
    }

    if (saveFile && !styled_text_ctrl_sql->SaveFile(filenameM.GetFullPath()))
        return false;
    return true;
}

void ExecuteSqlFrame::doBeforeDestroy()
{
    timerFilterDebounceM.Stop();
    timerHighlightDebounceM.Stop();
    if (grid_data && grid_data->getDataGridTable())
    {
        grid_data->getDataGridTable()->stopBackgroundFilter();
        grid_data->getDataGridTable()->stopBackgroundFetch(true);
    }
    if (executionWorkerM.isBusy())
    {
        cancelExecutionM.store(true);
        if (databaseM && databaseM->getDALDatabase())
        {
            try
            {
                databaseM->getDALDatabase()->cancelOperation();
            }
            catch (...)
            {
            }
        }
    }
    executionWorkerM.shutdown();
    // prevent editor from updating the invalid dataset
    if (grid_data && grid_data->IsCellEditControlEnabled())
        grid_data->EnableCellEditControl(false);

    // make sure that further calls to update() and subjectRemoved() will not
    // call Close() again: detaching calls subjectRemoved() for the database
    Database* database = databaseM;
    databaseM = 0;

    // unregister from all observed subjects before saving settings
    if (database)
        database->detachObserver(this);
    config().detachObserver(this);
    stylerManager().detachObserver(this);

    databasePtrM.reset();
}

void ExecuteSqlFrame::showProperties(wxString objectName)
{
    MetadataItem *m = databaseM->findByName(objectName);
    if (!m)
        m = databaseM->findByName(objectName.Upper());

    if (m)
    {
        MetadataItemPropertiesFrame::showPropertyPage(m);
        return;
    }

    wxMessageBox(
        wxString::Format(_("Object %s has not been found in this database."),
            objectName.c_str()),
        _("Search failed."), wxOK | wxICON_INFORMATION);
}

BEGIN_EVENT_TABLE(ExecuteSqlFrame, wxFrame)
    EVT_STC_UPDATEUI(ExecuteSqlFrame::ID_stc_sql, ExecuteSqlFrame::OnSqlEditUpdateUI)
    EVT_STC_CHARADDED(ExecuteSqlFrame::ID_stc_sql, ExecuteSqlFrame::OnSqlEditCharAdded)
    EVT_STC_CHANGE(ExecuteSqlFrame::ID_stc_sql, ExecuteSqlFrame::OnSqlEditChanged)
    EVT_STC_START_DRAG(ExecuteSqlFrame::ID_stc_sql, ExecuteSqlFrame::OnSqlEditStartDrag)
    EVT_SPLITTER_UNSPLIT(wxID_ANY, ExecuteSqlFrame::OnSplitterUnsplit)
    EVT_CHAR_HOOK(ExecuteSqlFrame::OnKeyDown)
    EVT_CHILD_FOCUS(ExecuteSqlFrame::OnChildFocus)
    EVT_IDLE(ExecuteSqlFrame::OnIdle)
    EVT_ACTIVATE(ExecuteSqlFrame::OnActivate)

    EVT_MENU(wxID_NEW,      ExecuteSqlFrame::OnMenuNew)
    EVT_MENU(wxID_OPEN,     ExecuteSqlFrame::OnMenuOpen)
    EVT_MENU(wxID_SAVE,     ExecuteSqlFrame::OnMenuSaveOrSaveAs)
    EVT_MENU(wxID_SAVEAS,   ExecuteSqlFrame::OnMenuSaveOrSaveAs)
    EVT_MENU(wxID_CLOSE,    ExecuteSqlFrame::OnMenuClose)

    EVT_MENU(wxID_UNDO,     ExecuteSqlFrame::OnMenuUndo)
    EVT_MENU(wxID_REDO,     ExecuteSqlFrame::OnMenuRedo)
    EVT_MENU(wxID_CUT,      ExecuteSqlFrame::OnMenuCut)
    EVT_MENU(wxID_COPY,     ExecuteSqlFrame::OnMenuCopy)
    EVT_MENU(wxID_PASTE,    ExecuteSqlFrame::OnMenuPaste)
    EVT_MENU(wxID_DELETE,   ExecuteSqlFrame::OnMenuDelete)
    EVT_MENU(wxID_SELECTALL,ExecuteSqlFrame::OnMenuSelectAll)
    EVT_MENU(wxID_REPLACE,  ExecuteSqlFrame::OnMenuReplace)

    EVT_UPDATE_UI(wxID_UNDO,    ExecuteSqlFrame::OnMenuUpdateUndo)
    EVT_UPDATE_UI(wxID_REDO,    ExecuteSqlFrame::OnMenuUpdateRedo)
    EVT_UPDATE_UI(wxID_CUT,     ExecuteSqlFrame::OnMenuUpdateCut)
    EVT_UPDATE_UI(wxID_COPY,    ExecuteSqlFrame::OnMenuUpdateCopy)
    EVT_UPDATE_UI(wxID_PASTE,   ExecuteSqlFrame::OnMenuUpdatePaste)
    EVT_UPDATE_UI(wxID_DELETE,  ExecuteSqlFrame::OnMenuUpdateDelete)

    EVT_MENU(Cmds::View_Editor, ExecuteSqlFrame::OnMenuSelectView)
    EVT_UPDATE_UI(Cmds::View_Editor, ExecuteSqlFrame::OnMenuUpdateSelectView)
    EVT_MENU(Cmds::View_Statistics, ExecuteSqlFrame::OnMenuSelectView)
    EVT_UPDATE_UI(Cmds::View_Statistics, ExecuteSqlFrame::OnMenuUpdateSelectView)
    EVT_MENU(Cmds::View_Data, ExecuteSqlFrame::OnMenuSelectView)
    EVT_UPDATE_UI(Cmds::View_Data, ExecuteSqlFrame::OnMenuUpdateSelectView)
    EVT_MENU(Cmds::View_SplitView, ExecuteSqlFrame::OnMenuSplitView)
    EVT_UPDATE_UI(Cmds::View_SplitView, ExecuteSqlFrame::OnMenuUpdateSplitView)
    EVT_MENU(Cmds::View_Wrap_long_lines, ExecuteSqlFrame::OnMenuToggleWrap)
    EVT_MENU(Cmds::View_MoveToWindow, ExecuteSqlFrame::OnMenuMoveToWindow)
    EVT_MENU(Cmds::Menu_ResetWindowLayout, ExecuteSqlFrame::OnMenuResetWindowLayout)

    EVT_MENU(Cmds::Find_Selected_Object,   ExecuteSqlFrame::OnMenuFindSelectedObject)

    EVT_MENU(wxID_FORWARD,         ExecuteSqlFrame::OnMenuHistoryNext)
    EVT_MENU(wxID_BACKWARD,        ExecuteSqlFrame::OnMenuHistoryPrev)
    EVT_MENU(Cmds::History_Search, ExecuteSqlFrame::OnMenuHistorySearch)
    EVT_UPDATE_UI(wxID_FORWARD,    ExecuteSqlFrame::OnMenuUpdateHistoryNext)
    EVT_UPDATE_UI(wxID_BACKWARD,   ExecuteSqlFrame::OnMenuUpdateHistoryPrev)

    EVT_MENU(Cmds::Query_Execute,             ExecuteSqlFrame::OnMenuExecute)
    EVT_MENU(Cmds::Query_Execute_and_Fetch_All, ExecuteSqlFrame::OnMenuExecuteAndFetchAll)
    EVT_MENU(Cmds::Query_Cancel,              ExecuteSqlFrame::OnMenuCancel)
    EVT_UPDATE_UI(Cmds::Query_Cancel,         ExecuteSqlFrame::OnMenuUpdateCancel)
    EVT_MENU(Cmds::Query_Show_plan,           ExecuteSqlFrame::OnMenuShowPlan)
    EVT_MENU(Cmds::Query_Explain,             ExecuteSqlFrame::OnMenuExplain)
    EVT_MENU(Cmds::Query_Show_Statistics,     ExecuteSqlFrame::OnMenuShowStatistics)
    EVT_UPDATE_UI(Cmds::Query_Show_Statistics, ExecuteSqlFrame::OnMenuUpdateShowStatistics)
    EVT_MENU(Cmds::Query_Show_Profiler,       ExecuteSqlFrame::OnMenuShowProfiler)
    EVT_UPDATE_UI(Cmds::Query_Show_Profiler,   ExecuteSqlFrame::OnMenuUpdateShowProfiler)
    EVT_MENU(Cmds::Query_Execute_selection,   ExecuteSqlFrame::OnMenuExecuteSelection)
    EVT_MENU(Cmds::Query_Execute_from_cursor, ExecuteSqlFrame::OnMenuExecuteFromCursor)
    EVT_MENU(Cmds::Query_Format,              ExecuteSqlFrame::OnMenuFormatSql)
    EVT_MENU(Cmds::Query_BatchImport,         ExecuteSqlFrame::OnMenuBatchImport)

    EVT_UPDATE_UI(Cmds::Query_Execute,             ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_Execute_and_Fetch_All, ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_Show_plan,           ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_Explain,             ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_Execute_selection,   ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_Execute_from_cursor, ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_UPDATE_UI(Cmds::Query_BatchImport,         ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible)
    EVT_MENU(Cmds::Query_Commit,              ExecuteSqlFrame::OnMenuCommit)
    EVT_MENU(Cmds::Query_Rollback,            ExecuteSqlFrame::OnMenuRollback)
    EVT_MENU(Cmds::Query_Reconnect,           ExecuteSqlFrame::OnMenuReconnect)
    EVT_UPDATE_UI(Cmds::Query_Commit,         ExecuteSqlFrame::OnMenuUpdateWhenInTransaction)
    EVT_UPDATE_UI(Cmds::Query_Rollback,       ExecuteSqlFrame::OnMenuUpdateWhenInTransaction)
    EVT_UPDATE_UI(Cmds::Query_Reconnect,      ExecuteSqlFrame::OnMenuUpdateReconnect)
    EVT_MENU_RANGE(Cmds::Query_TransactionConcurrency,      Cmds::Query_TransactionConsistency, ExecuteSqlFrame::OnMenuTransactionIsolationLevel)
    EVT_UPDATE_UI_RANGE(Cmds::Query_TransactionConcurrency, Cmds::Query_TransactionConsistency, ExecuteSqlFrame::OnMenuUpdateTransactionIsolationLevel)
    EVT_MENU(Cmds::Query_TransactionLockResolution,         ExecuteSqlFrame::OnMenuTransactionLockResolution)
    EVT_UPDATE_UI(Cmds::Query_TransactionLockResolution,    ExecuteSqlFrame::OnMenuUpdateTransactionLockResolution)
    EVT_MENU(Cmds::Query_TransactionReadOnly,       ExecuteSqlFrame::OnMenuTransactionReadOnly)
    EVT_UPDATE_UI(Cmds::Query_TransactionReadOnly,  ExecuteSqlFrame::OnMenuUpdateTransactionReadOnly)

    EVT_MENU(Cmds::DataGrid_Insert_row,      ExecuteSqlFrame::OnMenuGridInsertRow)
    EVT_MENU(Cmds::DataGrid_Delete_row,      ExecuteSqlFrame::OnMenuGridDeleteRow)
    EVT_MENU(Cmds::DataGrid_SetFieldToNULL,  ExecuteSqlFrame::OnMenuGridSetFieldToNULL)
    EVT_MENU(Cmds::DataGrid_Copy_with_header,ExecuteSqlFrame::OnMenuCopyWithHeader)
    EVT_MENU(Cmds::DataGrid_Copy_as_insert,  ExecuteSqlFrame::OnMenuGridCopyAsInsert)
    EVT_MENU(Cmds::DataGrid_Copy_as_inList,  ExecuteSqlFrame::OnMenuGridCopyAsInList)
    EVT_MENU(Cmds::DataGrid_Copy_as_update,  ExecuteSqlFrame::OnMenuGridCopyAsUpdate)
    EVT_MENU(Cmds::DataGrid_Copy_as_upins,   ExecuteSqlFrame::OnMenuGridCopyAsUpdateInsert)
    EVT_MENU(Cmds::DataGrid_EditBlob,        ExecuteSqlFrame::OnMenuGridEditBlob)
    EVT_MENU(Cmds::DataGrid_ImportBlob,      ExecuteSqlFrame::OnMenuGridImportBlob)
    EVT_MENU(Cmds::DataGrid_ExportBlob,      ExecuteSqlFrame::OnMenuGridExportBlob)
    EVT_MENU(Cmds::DataGrid_Save_as_html,    ExecuteSqlFrame::OnMenuGridSaveAsHtml)
    EVT_MENU(Cmds::DataGrid_Save_as_csv,     ExecuteSqlFrame::OnMenuGridSaveAsCsv)
    EVT_MENU(Cmds::DataGrid_Save_as_tsv,     ExecuteSqlFrame::OnMenuGridSaveAsTsv)
    EVT_MENU(Cmds::DataGrid_Save_as_json,    ExecuteSqlFrame::OnMenuGridSaveAsJson)
    EVT_MENU(Cmds::DataGrid_Save_as_xml,     ExecuteSqlFrame::OnMenuGridSaveAsXml)
    EVT_MENU(Cmds::DataGrid_Save_as_excel,   ExecuteSqlFrame::OnMenuGridSaveAsExcel)
    EVT_MENU(Cmds::DataGrid_Save_as_markdown,ExecuteSqlFrame::OnMenuGridSaveAsMarkdown)
    EVT_MENU(Cmds::DataGrid_Export_data,     ExecuteSqlFrame::OnMenuGridExportData)
    EVT_MENU(Cmds::DataGrid_FetchAll,        ExecuteSqlFrame::OnMenuGridFetchAll)
    EVT_MENU(Cmds::DataGrid_CancelFetchAll,  ExecuteSqlFrame::OnMenuGridCancelFetchAll)
    EVT_MENU(Cmds::DataGrid_AutofitColumns,  ExecuteSqlFrame::OnMenuGridAutofitColumns)
    EVT_MENU(Cmds::DataGrid_AutofitRows,     ExecuteSqlFrame::OnMenuGridAutofitRows)

    EVT_UPDATE_UI(Cmds::DataGrid_AutofitColumns, ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_AutofitRows,    ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_Insert_row,     ExecuteSqlFrame::OnMenuUpdateGridInsertRow)
    EVT_UPDATE_UI(Cmds::DataGrid_Delete_row,     ExecuteSqlFrame::OnMenuUpdateGridDeleteRow)
    EVT_UPDATE_UI(Cmds::DataGrid_SetFieldToNULL, ExecuteSqlFrame::OnMenuUpdateGridCanSetFieldToNULL)
    EVT_UPDATE_UI(Cmds::DataGrid_Copy_with_header,ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_Copy_as_insert, ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_Copy_as_update, ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_EditBlob,       ExecuteSqlFrame::OnMenuUpdateGridCellIsBlob)
    EVT_UPDATE_UI(Cmds::DataGrid_ImportBlob,     ExecuteSqlFrame::OnMenuUpdateGridCellIsBlob)
    EVT_UPDATE_UI(Cmds::DataGrid_ExportBlob,     ExecuteSqlFrame::OnMenuUpdateGridCellIsBlob)
    EVT_UPDATE_UI(Cmds::DataGrid_Export_data,    ExecuteSqlFrame::OnMenuUpdateGridHasData)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_html,   ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_csv,    ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_tsv,    ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_json,   ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_xml,    ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_excel,  ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_Save_as_markdown,ExecuteSqlFrame::OnMenuUpdateGridHasSelection)
    EVT_UPDATE_UI(Cmds::DataGrid_FetchAll,       ExecuteSqlFrame::OnMenuUpdateGridFetchAll)
    EVT_UPDATE_UI(Cmds::DataGrid_CancelFetchAll, ExecuteSqlFrame::OnMenuUpdateGridCancelFetchAll)

    EVT_COMMAND(ExecuteSqlFrame::ID_grid_data, wxEVT_FRDG_ROWCOUNT_CHANGED, \
        ExecuteSqlFrame::OnGridRowCountChanged)

    EVT_TEXT(ExecuteSqlFrame::ID_text_ctrl_filter, ExecuteSqlFrame::OnFilterTextChange)
    EVT_TEXT_ENTER(ExecuteSqlFrame::ID_text_ctrl_filter, ExecuteSqlFrame::OnFilterTextEnter)
    EVT_BUTTON(ExecuteSqlFrame::ID_button_clear_filter, ExecuteSqlFrame::OnFilterClearClick)
    EVT_CHOICE(ExecuteSqlFrame::ID_choice_connection_switcher, ExecuteSqlFrame::OnConnectionSwitcherSelect)

    EVT_COMMAND(ExecuteSqlFrame::ID_grid_data, wxEVT_FRDG_STATEMENT, \
        ExecuteSqlFrame::OnGridStatementExecuted)
    EVT_COMMAND(ExecuteSqlFrame::ID_grid_data, wxEVT_FRDG_INVALIDATEATTR, \
        ExecuteSqlFrame::OnGridInvalidateAttributeCache)
    EVT_COMMAND(ExecuteSqlFrame::ID_grid_data, wxEVT_FRDG_SUM, \
        ExecuteSqlFrame::OnGridSum)

    EVT_GRID_CMD_SELECT_CELL(ExecuteSqlFrame::ID_grid_data, ExecuteSqlFrame::OnGridCellChange)
    EVT_GRID_CMD_LABEL_LEFT_DCLICK(ExecuteSqlFrame::ID_grid_data, ExecuteSqlFrame::OnGridLabelLeftDClick)

    EVT_TIMER(ExecuteSqlFrame::TIMER_ID_UPDATE_BLOB, ExecuteSqlFrame::OnBlobEditorUpdate)
    EVT_TIMER(ExecuteSqlFrame::TIMER_ID_FILTER_DEBOUNCE, ExecuteSqlFrame::OnFilterDebounceTimer)
    EVT_TIMER(ExecuteSqlFrame::TIMER_ID_HIGHLIGHT_DEBOUNCE, ExecuteSqlFrame::OnHighlightDebounceTimer)
END_EVENT_TABLE()

// Avoiding the annoying thing that you cannot click inside the selection and have it deselected and have caret there
void ExecuteSqlFrame::OnSqlEditStartDrag(wxStyledTextEvent& event)
{
    wxPoint mp = ::wxGetMousePosition();
    int p = styled_text_ctrl_sql->PositionFromPoint(styled_text_ctrl_sql->ScreenToClient(mp));
    styled_text_ctrl_sql->SetSelectionStart(p);    // deselect text
    styled_text_ctrl_sql->SetSelectionEnd(p);
    // cancel drag operation, because drag and drop editing is disabled
    // by our own SqlEditorDropTarget anyway
    event.SetDragText(wxEmptyString);
}

//! display editor col:row in StatusBar and do highlighting of braces ()
void ExecuteSqlFrame::OnSqlEditUpdateUI(wxStyledTextEvent& WXUNUSED(event))
{
    if (loadingM)
        return;

    // mghie: do not update the statusbar from here, because that slows
    //        everything down a lot on Mac OS X
    updateEditorCaretPosM = true;

    // check for braces, and highlight
    int p = styled_text_ctrl_sql->GetCurrentPos();
    int c1 = styled_text_ctrl_sql->GetCharAt(p);
    int c2 = (p > 1 ? styled_text_ctrl_sql->GetCharAt(p-1) : 0);

    if (c2=='(' || c2==')' || c1=='(' || c1==')')
    {
        int sp = (c2=='(' || c2==')') ? p-1 : p;

        int q = styled_text_ctrl_sql->BraceMatch(sp);
        if (q == wxSTC_INVALID_POSITION)
            styled_text_ctrl_sql->BraceBadLight(sp);
        else
            styled_text_ctrl_sql->BraceHighlight(sp, q);

        // remove calltip if needed
        if (styled_text_ctrl_sql->CallTipActive() && (c1==')' || c2==')')
            && q == styled_text_ctrl_sql->CallTipPosAtStart() - 1)
        {
            styled_text_ctrl_sql->CallTipCancel();
        }
    }
    else
        styled_text_ctrl_sql->BraceBadLight(wxSTC_INVALID_POSITION);    // remove light

    // Word highlight feature
    if (!highlightWordText || inHighlightUpdateM)
        return;

    struct ReentrancyGuard {
        bool& m_flag;
        ReentrancyGuard(bool& flag) : m_flag(flag) { m_flag = true; }
        ~ReentrancyGuard() { m_flag = false; }
    };
    ReentrancyGuard guard(inHighlightUpdateM);

    int wordStartPos = styled_text_ctrl_sql->WordStartPosition(p, true);
    int wordEndPos = styled_text_ctrl_sql->WordEndPosition(p, true);

    wxString targetWord;
    if (styled_text_ctrl_sql->hasSelection())
    {
        targetWord = styled_text_ctrl_sql->GetSelectedText();
    }
    else if (highlightWordUnderCaret
        && p != wordStartPos && p != wordEndPos && wordStartPos != wordEndPos)
    {
        targetWord = styled_text_ctrl_sql->GetTextRange(wordStartPos, wordEndPos);
    }

    if (targetWord.find_first_not_of(wxT(" \t\r\n")) == wxString::npos)
    {
        timerHighlightDebounceM.Stop();
        pendingHighlightWordM.Clear();
        lastHighlightedWordM.Clear();
        lastHighlightRangeStartM = -1;
        lastHighlightRangeEndM = -1;
        styled_text_ctrl_sql->clearHighlights();
        return;
    }

    const HighlightLineWindow win = computeHighlightLineWindow(
        styled_text_ctrl_sql->GetFirstVisibleLine(),
        styled_text_ctrl_sql->LinesOnScreen(),
        styled_text_ctrl_sql->GetLineCount());
    const int scanStart = styled_text_ctrl_sql->PositionFromLine(win.firstLine);
    const int scanEnd = styled_text_ctrl_sql->GetLineEndPosition(win.lastLine);

    if (targetWord == lastHighlightedWordM
        && scanStart == lastHighlightRangeStartM
        && scanEnd == lastHighlightRangeEndM)
    {
        return;
    }

    pendingHighlightWordM = targetWord;
    timerHighlightDebounceM.StartOnce(120);
}

//! returns true if there is a word in "wordlist" that starts with "word"
bool HasWord(wxString word, wxString& wordlist)
{
    word.MakeUpper();

    wxStringTokenizer tkz(wordlist, " ");
    while (tkz.HasMoreTokens())
    {
        if (tkz.GetNextToken().Upper().StartsWith(word))
            return true;
    }
    return false;
}

//! autocomplete stuff
void ExecuteSqlFrame::OnSqlEditCharAdded(wxStyledTextEvent& event)
{
    int pos = styled_text_ctrl_sql->GetCurrentPos();
    if (pos == 0)
        return;

    int c = event.GetKey();
    if (c == '\n')
    {
        if (config().get("sqlEditorAutoIndent", true))
        {
            int lineNum = styled_text_ctrl_sql->LineFromPosition(pos - 1);
            int linestart = styled_text_ctrl_sql->PositionFromLine(lineNum);
            int indpos = styled_text_ctrl_sql->GetLineIndentPosition(lineNum);
            wxString indent(styled_text_ctrl_sql->GetTextRange(linestart,
                indpos));
            int selpos = styled_text_ctrl_sql->GetSelectionStart();
            styled_text_ctrl_sql->InsertText(selpos, indent);
            styled_text_ctrl_sql->GotoPos(selpos + indent.Length());
        }
    }
    else if (c == '(')
    {
        if (!isExecutingM && !inParseStatementsM && config().get("SQLEditorCalltips", true))
        {
            styled_text_ctrl_sql->setChars(true);
            int start = styled_text_ctrl_sql->WordStartPosition(pos - 2, true);
            int calltipStart = start;
            if (start > 1 && styled_text_ctrl_sql->GetCharAt(start - 1) == '.')
            {
                int pkgStart = styled_text_ctrl_sql->WordStartPosition(start - 2, true);
                if (pkgStart != -1 && pkgStart < start - 1)
                    start = pkgStart;
            }
            styled_text_ctrl_sql->setChars(false);
            if (start != -1 && start != pos - 2)
            {
                wxString word = styled_text_ctrl_sql->GetTextRange(start, pos - 1);
                wxString calltip;
                MetadataItem* item = databaseM->findByName(word);
                if (!item)
                    item = databaseM->findByName(word.Upper());
                if (item)
                    calltip = RoutineHelper::getRoutineCalltip(item);

                if (!calltip.empty())
                {
                    styled_text_ctrl_sql->CallTipShow(calltipStart, calltip);
                    styled_text_ctrl_sql->CallTipSetHighlight(0, pos - 1 - calltipStart);    // start, end
                }
            }
        }
    }
    else
    {
        if (config().get("AutocompleteEnabled", true))
        {
            bool allow = config().get("autoCompleteQuoted", true);
            if (!allow)
            {
                // Synchronously lex up to the newly inserted character without
                // pumping the event loop (replaces ::wxSafeYield()).
                int lineNum = styled_text_ctrl_sql->LineFromPosition(pos - 1);
                int lineStart = styled_text_ctrl_sql->PositionFromLine(lineNum);
                styled_text_ctrl_sql->Colourise(lineStart, pos);
                if (styled_text_ctrl_sql->GetStyleAt(pos - 1) != 7)   // not in quotes
                    allow = true;
            }
            if (allow)
            {
                if (styled_text_ctrl_sql->CallTipActive())
                {
                    if (!config().get("AutoCompleteDisableWhenCalltipShown", true))
                        autoComplete(false);
                }
                else
                    autoComplete(false);
            }
        }
    }

    // join table ON __autocomplete FK relation__
    if (c == 'N' && pos > 1 && 'O' == styled_text_ctrl_sql->GetCharAt(pos-2))
    {
        // TODO:
        // autocomplete JOIN table t2 ON ... write FK relation automatically
        // IncompleteStatement is(databaseM, styled_text_ctrl_sql->GetText());
        // wxString join = is.getJoin(pos);
        // if (!join.IsEmpty())
        //    add "join" to sql editor
    }
}

void ExecuteSqlFrame::OnSqlEditChanged(wxStyledTextEvent& WXUNUSED(event))
{
    updateFrameTitleM = true;
    lastHighlightedWordM.Clear();
    lastHighlightRangeStartM = -1;
    lastHighlightRangeEndM = -1;
}

void ExecuteSqlFrame::autoCompleteColumns(int pos, int len)
{
    int start;
    if (pos > 2 && styled_text_ctrl_sql->GetCharAt(pos-2) == '"')
    {   // first we check if object name is quoted
        start = pos-3;
        while (start > -1 && styled_text_ctrl_sql->GetCharAt(start) != '"')
            --start;
    }
    else
    {   // only allow chars valid for FB identifier
        styled_text_ctrl_sql->setChars(true);
        start = styled_text_ctrl_sql->WordStartPosition(pos-1, true);
        styled_text_ctrl_sql->setChars(false); // reset to default behavior
        if (start == -1)
            return;
    }
    if (start > 1 && styled_text_ctrl_sql->GetCharAt(start - 1) == '.')
    {
        int pkgStart = -1;
        if (start > 2 && styled_text_ctrl_sql->GetCharAt(start - 2) == '"')
        {
            pkgStart = start - 3;
            while (pkgStart > -1 && styled_text_ctrl_sql->GetCharAt(pkgStart) != '"')
                --pkgStart;
        }
        else
        {
            styled_text_ctrl_sql->setChars(true);
            pkgStart = styled_text_ctrl_sql->WordStartPosition(start - 1, true);
            styled_text_ctrl_sql->setChars(false);
        }
        if (pkgStart != -1 && pkgStart < start - 1)
            start = pkgStart;
    }
    wxString table = styled_text_ctrl_sql->GetTextRange(start, pos-1);
    IncompleteStatement is(databaseM, styled_text_ctrl_sql->GetText());
    wxString columns = is.getObjectColumns(table, pos, len>0 || config().get("autoCompleteLoadColumnsSort", false));//When the user are typing something, you need to sort de result, else intelisense won't work properly
    if (columns.IsEmpty())
        return;
    if (HasWord(styled_text_ctrl_sql->GetTextRange(pos, pos+len), columns))
        styled_text_ctrl_sql->showCompletionList(len, columns);
}

void ExecuteSqlFrame::autoComplete(bool force)
{
    if (isExecutingM || inParseStatementsM)
        return;
    if (styled_text_ctrl_sql->isCompletionListActive())
        return;

    int autoCompleteChars = 1;
    if (!force)
    {
        autoCompleteChars = config().get("AutocompleteChars", 3);
        if (autoCompleteChars <= 0)
            return;
    }

    int pos = styled_text_ctrl_sql->GetCurrentPos();
    int start = styled_text_ctrl_sql->WordStartPosition(pos, true);
    if (start > 1 && styled_text_ctrl_sql->GetCharAt(start - 1) == '.')
    {
        autoCompleteColumns(start, pos-start);
        return;
    }

    if (start != -1 && pos - start >= autoCompleteChars)
    {
        const wxString prefix = styled_text_ctrl_sql->GetTextRange(start, pos);
        const wxString prefixUpper = prefix.Upper();
        auto upperLess = [](const wxString& one, const wxString& two)
        {
            return CaseUnsensitiveCompare(one, two) < 0;
        };
        auto hasPrefixMatch = [&](const std::vector<wxString>& words) -> bool
        {
            if (words.empty())
                return false;
            auto it = std::lower_bound(words.begin(), words.end(), prefix,
                upperLess);
            return it != words.end() && it->Upper().StartsWith(prefixUpper);
        };

        IncompleteStatement is(databaseM, styled_text_ctrl_sql->GetText());
        wxString queryCols = is.getObjectColumns("", pos, false);

        if (queryCols.IsEmpty())
        {
            // GTK version crashes if nothing matches, so this check must be made for GTK
            // For MSW, it doesn't crash but it flashes on the screen (also not very nice)
            if (hasPrefixMatch(sortedKeywordsM))
                styled_text_ctrl_sql->showCompletionList(pos - start, keywordsM);
            return;
        }

        std::vector<wxString> colWords;
        wxStringTokenizer tkz1(queryCols, " ");
        while (tkz1.HasMoreTokens())
            colWords.push_back(tkz1.GetNextToken());

        std::sort(colWords.begin(), colWords.end(), upperLess);
        colWords.erase(
            std::unique(colWords.begin(), colWords.end(),
                [](const wxString& a, const wxString& b)
                {
                    return CaseUnsensitiveCompare(a, b) == 0;
                }),
            colWords.end());

        if (!hasPrefixMatch(colWords) && !hasPrefixMatch(sortedKeywordsM))
            return;

        wxString combinedList;
        combinedList.Alloc(keywordsM.length() + queryCols.length() + 16);
        size_t i = 0;
        size_t j = 0;
        auto appendWord = [&](const wxString& w)
        {
            if (!combinedList.IsEmpty())
                combinedList += " ";
            combinedList += w;
        };
        while (i < sortedKeywordsM.size() && j < colWords.size())
        {
            int cmp = CaseUnsensitiveCompare(sortedKeywordsM[i], colWords[j]);
            if (cmp < 0)
            {
                appendWord(sortedKeywordsM[i++]);
            }
            else if (cmp > 0)
            {
                appendWord(colWords[j++]);
            }
            else
            {
                appendWord(colWords[j]);
                ++i;
                ++j;
            }
        }
        while (i < sortedKeywordsM.size())
            appendWord(sortedKeywordsM[i++]);
        while (j < colWords.size())
            appendWord(colWords[j++]);

        if (!combinedList.IsEmpty())
            styled_text_ctrl_sql->showCompletionList(pos - start, combinedList);
    }
}

void ExecuteSqlFrame::OnMenuFindSelectedObject(wxCommandEvent& WXUNUSED(event))
{
    wxString sel = styled_text_ctrl_sql->GetSelectedText();
    int p = sel.Find(" ");
    if (p != -1)
        sel.Remove(p);
    showProperties(sel);
}

//! handle function keys
void ExecuteSqlFrame::OnKeyDown(wxKeyEvent& event)
{
    int key = event.GetKeyCode();
    if (event.ControlDown() && key == WXK_CAPITAL)
        return;

    if (!event.HasModifiers() && key == WXK_F3)
    {
        styled_text_ctrl_sql->find(false);
        return;
    }

    // When hosted as a tab in MainFrame, Ctrl+Tab / Ctrl+Shift+Tab and
    // Ctrl+PgUp / Ctrl+PgDn switch between SQL editor tabs instead of being
    // intercepted by the results notebook_1 (#892). Separate editor windows
    // keep the existing results-notebook switching behaviour.
    if (embeddedM && embeddedShownM)
    {
        int mods = event.GetModifiers();
        if ((key == WXK_TAB && (mods == wxMOD_RAW_CONTROL || mods == (wxMOD_RAW_CONTROL | wxMOD_SHIFT))) ||
            ((key == WXK_PAGEDOWN || key == WXK_PAGEUP) && mods == wxMOD_RAW_CONTROL))
        {
            bool forward = (key == WXK_TAB) ? (mods == wxMOD_RAW_CONTROL) : (key == WXK_PAGEDOWN);
            if (SqlEditorHost* host = SqlEditorHost::get())
                host->advanceSqlEditor(forward);
            return;
        }
    }
    
    if (event.ControlDown() && 
        (event.GetKeyCode() == '/' || event.GetKeyCode() == WXK_NUMPAD_DIVIDE))
    {
        toggleBlockComment();
        return;
    }

    if (wxWindow::FindFocus() == styled_text_ctrl_sql)
    {
        if (!styled_text_ctrl_sql->isCompletionListActive())
        {
            enum { acSpace=0, acTab };
            int acc = acSpace;
            config().getValue("AutoCompleteKey", acc);
            if (acc == acSpace && event.ControlDown() && key == WXK_SPACE)
            {
                autoComplete(true);
                return;
            }

            // TAB completion works when there is no white space before cursor and there is no selection
            if (acc == acTab && key == WXK_TAB && !event.HasModifiers() && styled_text_ctrl_sql->GetSelectionStart() == styled_text_ctrl_sql->GetSelectionEnd())
            {
                int p = styled_text_ctrl_sql->GetCurrentPos();
                if (p > 0)
                {
                    int ch = styled_text_ctrl_sql->GetCharAt(p-1);
                    if (ch != ' ' && (ch < 0x09 || ch > 0x0d))        // <- as taken from scintilla/src/Document.cxx
                    {
                        autoComplete(true);
                        return;                    // don't Skip the event
                    }
                }
            }
        }
        else if (key == WXK_RETURN)
        {
            if (!config().get("AutoCompleteWithEnter", true))
                styled_text_ctrl_sql->cancelCompletionList();
        }
    }
    event.Skip();
}

void ExecuteSqlFrame::OnChildFocus(wxChildFocusEvent& WXUNUSED(event))
{
    doUpdateFocusedControlM = true;
}

void ExecuteSqlFrame::OnIdle(wxIdleEvent& event)
{
    if (doUpdateFocusedControlM)
        updateViewMode();
    if (updateEditorCaretPosM)
    {
        updateEditorCaretPosM = false;

        int p = styled_text_ctrl_sql->GetCurrentPos();
        int row = styled_text_ctrl_sql->GetCurrentLine();
        int col = p - styled_text_ctrl_sql->PositionFromLine(row);
        statusbar_1->SetStatusText(wxString::Format("%d : %d",
            row + 1, col + 1), 2);
    }
    if (updateFrameTitleM)
    {
        updateFrameTitleM = false;
        updateFrameTitle();
    }
    event.Skip();
}

void ExecuteSqlFrame::OnActivate(wxActivateEvent& event)
{
    if (event.GetActive() && filenameM.FileExists())
    {
        wxDateTime modified = filenameM.GetModificationTime();
        if (filenameModificationTimeM != modified)
        {
            filenameModificationTimeM = modified;

            Raise();
            int res = showQuestionDialog(this,
                _("Do you want to load external modifications to this file?"),
                wxString::Format(_("The file\n\n%s\n\nhas been modified by another program. Do you want to reload it?\nIf you reload the file now your own modifications will be lost."),
                filenameM.GetFullPath().c_str()),
                AdvancedMessageDialogButtonsOkCancel(_("&Reload"), _("Do&n't Reload")));
            if (res == wxOK)
                loadSqlFile(filenameM.GetFullPath());
        }
    }
    event.Skip();
}

void ExecuteSqlFrame::OnMenuNew(wxCommandEvent& WXUNUSED(event))
{
    ExecuteSqlFrame *eff = new ExecuteSqlFrame(GetParent(), -1,
        _("Execute SQL statements"), databaseM->shared_from_this());
    eff->setSql(styled_text_ctrl_sql->GetSelectedText());
    eff->Show();
}

void ExecuteSqlFrame::OnMenuOpen(wxCommandEvent& WXUNUSED(event))
{
    wxFileDialog fd(this, _("Open File"),
        filenameM.GetPath(), filenameM.GetName(),
        _("SQL script files (*.sql)|*.sql|All files (*.*)|*.*"),
        wxFD_OPEN | wxFD_CHANGE_DIR);
    if (wxID_OK == fd.ShowModal())
        loadSqlFile(fd.GetPath());
}

void ExecuteSqlFrame::OnMenuSaveOrSaveAs(wxCommandEvent& event)
{
    wxString filename(filenameM.GetFullPath());
    if (event.GetId() == wxID_SAVEAS || !filenameM.IsOk())
    {
        wxFileDialog fd(this, _("Save File As"),
            filenameM.GetPath(), filenameM.GetName(),
            _("SQL script files (*.sql)|*.sql|All files (*.*)|*.*"),
            wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT);
        if (wxID_OK != fd.ShowModal())
            return;
        filename = fd.GetPath();
    }

    bool useAlternativeSaveMode = config().get("useAlternativeSaveMode", false);
    int saveStatus = 0, errorCode = -1;
    
    if (useAlternativeSaveMode)
    {
        wxFile file(filename, wxFile::write);
        if ((saveStatus = file.Write(styled_text_ctrl_sql->GetValue())))
        {
            file.Close();
            styled_text_ctrl_sql->SetModified(false);
        }
        else 
            errorCode = file.GetLastError();
    }
    else
    {
        saveStatus = styled_text_ctrl_sql->SaveFile(filename);
        if (! saveStatus )
        {
#ifdef __WINDOWS__
            errorCode = GetLastError();
#endif
        }

    }

    if (saveStatus)
    {
        filenameM = filename;
        filenameModificationTimeM = wxFileName(filenameM).GetModificationTime();
        updateFrameTitleM = true;
        statusbar_1->SetStatusText((_("File saved")), 2);
    }
    else
    {
        throw FRError(wxString::Format(_("Error saving the file, attention for not losing your SQL. Error code: %d"), errorCode));
    }
}

void ExecuteSqlFrame::OnMenuClose(wxCommandEvent& WXUNUSED(event))
{
    Close();
}

void ExecuteSqlFrame::OnMenuUndo(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Undo();
}

void ExecuteSqlFrame::OnMenuUpdateUndo(wxUpdateUIEvent& event)
{
    event.Enable(viewModeM == vmEditor && styled_text_ctrl_sql->CanUndo());
}

void ExecuteSqlFrame::OnMenuRedo(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Redo();
}

void ExecuteSqlFrame::OnMenuUpdateRedo(wxUpdateUIEvent& event)
{
    event.Enable(viewModeM == vmEditor && styled_text_ctrl_sql->CanRedo());
}

void ExecuteSqlFrame::OnMenuCopy(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Copy();
    else if (viewModeM == vmLogCtrl)
    {
        if (StatsOutputCtrl* sc = getActiveStatsCtrl())
            sc->Copy();
    }
    else if (viewModeM == vmGrid)
        grid_data->copyToClipboard(false);
}

void ExecuteSqlFrame::OnMenuCopyWithHeader(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Copy();
    else if (viewModeM == vmGrid)
        grid_data->copyToClipboard(true);
}

void ExecuteSqlFrame::OnMenuUpdateCopy(wxUpdateUIEvent& event)
{
    bool enableCmd = false;
    if (viewModeM == vmEditor)
        enableCmd = styled_text_ctrl_sql->hasSelection();
    else if (viewModeM == vmLogCtrl)
    {
        if (StatsOutputCtrl* sc = getActiveStatsCtrl())
            enableCmd = sc->GetSelectionStart() != sc->GetSelectionEnd();
    }
    else if (viewModeM == vmGrid)
        enableCmd = grid_data->getDataGridTable() && grid_data->GetNumberRows();
    event.Enable(enableCmd);
}

void ExecuteSqlFrame::OnMenuCut(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Cut();
}

void ExecuteSqlFrame::OnMenuUpdateCut(wxUpdateUIEvent& event)
{
    event.Enable(viewModeM == vmEditor && styled_text_ctrl_sql->hasSelection());
}

void ExecuteSqlFrame::OnMenuDelete(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Clear();
}

void ExecuteSqlFrame::OnMenuUpdateDelete(wxUpdateUIEvent& event)
{
    event.Enable(viewModeM == vmEditor && styled_text_ctrl_sql->hasSelection());
}

void ExecuteSqlFrame::OnMenuPaste(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->Paste();
}

void ExecuteSqlFrame::OnMenuUpdatePaste(wxUpdateUIEvent& event)
{
    event.Enable(viewModeM == vmEditor && styled_text_ctrl_sql->CanPaste());
}

void ExecuteSqlFrame::OnMenuSelectAll(wxCommandEvent& WXUNUSED(event))
{
    if (viewModeM == vmEditor)
        styled_text_ctrl_sql->SelectAll();
    else if (viewModeM == vmLogCtrl)
    {
        if (StatsOutputCtrl* sc = getActiveStatsCtrl())
            sc->SelectAll();
    }
    else if (viewModeM == vmGrid)
        grid_data->SelectAll();
}

void ExecuteSqlFrame::OnMenuReplace(wxCommandEvent &WXUNUSED(event))
{
    styled_text_ctrl_sql->find(true);
}

void ExecuteSqlFrame::OnMenuUpdateWhenInTransaction(wxUpdateUIEvent& event)
{
    event.Enable(!isExecutingM && !inParseStatementsM
        && inTransactionM && !grid_data->IsCellEditControlEnabled());
}

void ExecuteSqlFrame::OnMenuSelectView(wxCommandEvent& event)
{
    if (event.GetId() == Cmds::View_Editor)
        setViewMode(vmEditor);
    else if (event.GetId() == Cmds::View_Statistics)
        setViewMode(vmLogCtrl);
    else if (event.GetId() == Cmds::View_Data)
        setViewMode(vmGrid);
    else
        wxCHECK_RET(false, "event id not handled");
}

void ExecuteSqlFrame::OnMenuUpdateSelectView(wxUpdateUIEvent& event)
{
    if (event.GetId() == Cmds::View_Editor && viewModeM == vmEditor)
        event.Check(true);
    else if (event.GetId() == Cmds::View_Statistics && viewModeM == vmLogCtrl)
        event.Check(true);
    else if (event.GetId() == Cmds::View_Data && viewModeM == vmGrid)
        event.Check(true);
}

void ExecuteSqlFrame::OnMenuSplitView(wxCommandEvent& WXUNUSED(event))
{
    setViewMode(!splitter_window_1->IsSplit(), viewModeM);
}

void ExecuteSqlFrame::OnMenuUpdateSplitView(wxUpdateUIEvent& event)
{
    event.Check(splitter_window_1->IsSplit());
}

void ExecuteSqlFrame::OnMenuToggleWrap(wxCommandEvent& WXUNUSED(event))
{
    const int mode = styled_text_ctrl_sql->GetWrapMode();
    styled_text_ctrl_sql->SetWrapMode(
        (mode == wxSTC_WRAP_WORD) ? wxSTC_WRAP_NONE : wxSTC_WRAP_WORD);
}

void ExecuteSqlFrame::OnMenuHistoryNext(wxCommandEvent& WXUNUSED(event))
{
    StatementHistory& sh = StatementHistory::get(databaseM);
    if (historyPositionM != sh.size())  // we're already at the end?
    {
        StatementHistory::Position pos = historyPositionM + 1;
        wxString sql(pos == sh.size() ? localBuffer : sh.get(pos));
        if (setSql(sql))
        {
            historyPositionM = pos;
            if (pos == sh.size())
                clearStatsHistoryNavigationHighlight();
            else
                syncStatsHistoryWithStatementHistory(pos, sql);
        }
    }
}

void ExecuteSqlFrame::OnMenuHistoryPrev(wxCommandEvent& WXUNUSED(event))
{
    StatementHistory& sh = StatementHistory::get(databaseM);
    if (historyPositionM > 0 && sh.size() > 0)
    {
        if (historyPositionM == sh.size())
        {
            // we're on local buffer => store it
            localBuffer = styled_text_ctrl_sql->GetText();
        }
        StatementHistory::Position pos = historyPositionM - 1;
        wxString sql = sh.get(pos);
        if (setSql(sql))
        {
            historyPositionM = pos;
            syncStatsHistoryWithStatementHistory(pos, sql);
        }
    }
}

void ExecuteSqlFrame::OnMenuHistorySearch(wxCommandEvent& WXUNUSED(event))
{
    StatementHistory& sh = StatementHistory::get(databaseM);
    StatementHistoryDialog shf(this, &sh);
    if (shf.ShowModal() == wxID_OK)
    {
        if (setSql(shf.getSql()))
        {
            if (shf.hasSelectedPosition())
            {
                historyPositionM = shf.getSelectedPosition();
                syncStatsHistoryWithStatementHistory(historyPositionM, shf.getSql());
            }
            else
            {
                clearStatsHistoryNavigationHighlight();
            }
        }
    }
}

void ExecuteSqlFrame::OnMenuUpdateHistoryNext(wxUpdateUIEvent& event)
{
    StatementHistory& sh = StatementHistory::get(databaseM);
    event.Enable(sh.size() > historyPositionM);
}

void ExecuteSqlFrame::OnMenuUpdateHistoryPrev(wxUpdateUIEvent& event)
{
    StatementHistory& sh = StatementHistory::get(databaseM);
    event.Enable(historyPositionM > 0 && sh.size() > 0);
}

void ExecuteSqlFrame::OnMenuExecute(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    clearLogBeforeExecution();
    prepareAndExecute(false);
}

void ExecuteSqlFrame::OnMenuExecuteAndFetchAll(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    clearLogBeforeExecution();
    prepareAndExecute(false, true);
}

bool ExecuteSqlFrame::isGridBackgroundFetching() const
{
    DataGridTable* tb = grid_data ? grid_data->getDataGridTable() : nullptr;
    return tb != nullptr && tb->isBackgroundFetching();
}

void ExecuteSqlFrame::OnMenuCancel(wxCommandEvent& WXUNUSED(event))
{
    cancelExecution();
}

void ExecuteSqlFrame::OnMenuUpdateCancel(wxUpdateUIEvent& event)
{
    event.Enable(isExecutingM
        || (inParseStatementsM && !cancelExecutionM.load())
        || isGridBackgroundFetching());
}

void ExecuteSqlFrame::OnMenuShowPlan(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    clearLogBeforeExecution();
    prepareAndExecute(true);
    if (notebook_1 && notebook_pane_plan)
    {
        int pageIdx = notebook_1->FindPage(notebook_pane_plan);
        if (pageIdx != wxNOT_FOUND)
            notebook_1->SetSelection(pageIdx);
    }
}

void ExecuteSqlFrame::OnMenuExplain(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    if (databaseM && !databaseM->getODSVersion().isFB60OrHigher())
    {
        wxMessageBox(_("The EXPLAIN statement is only supported by Firebird 6.0 and later (ODS 14+)."),
            _("Not Supported"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    wxString sql = styled_text_ctrl_sql->GetSelectedText();
    if (sql.IsEmpty())
        sql = styled_text_ctrl_sql->GetText();

    if (sql.Trim().IsEmpty())
        return;

    clearLogBeforeExecution();
    // Execute with EXPLAIN prefix. 
    // This will return a result set which FlameRobin will display in the grid.
    execute("EXPLAIN (FORMAT TREE) " + sql, ";");
}

namespace {
struct ParsedInsert
{
    bool isValid = false;
    wxString tableName;
    wxArrayString columns;
    wxArrayString values;
    std::vector<SqlTokenType> valueTypes;
};

ParsedInsert parseInsertStatement(const wxString& sql)
{
    ParsedInsert pi;
    SqlTokenizer tokenizer(sql);
    
    if (tokenizer.getCurrentToken() != kwINSERT)
        return pi;
    if (!tokenizer.jumpToken(false)) return pi;
    
    if (tokenizer.getCurrentToken() != kwINTO)
        return pi;
    if (!tokenizer.jumpToken(false)) return pi;
    
    if (tokenizer.getCurrentToken() != tkIDENTIFIER && !tokenizer.isKeywordToken())
        return pi;
    pi.tableName = tokenizer.getCurrentTokenString();
    if (!tokenizer.jumpToken(false)) return pi;
    
    if (tokenizer.getCurrentToken() == tkPARENOPEN)
    {
        if (!tokenizer.jumpToken(false)) return pi;
        while (true)
        {
            if (tokenizer.getCurrentToken() != tkIDENTIFIER && !tokenizer.isKeywordToken())
                return pi;
            pi.columns.Add(tokenizer.getCurrentTokenString());
            if (!tokenizer.jumpToken(false)) return pi;
            
            if (tokenizer.getCurrentToken() == tkPARENCLOSE)
            {
                if (!tokenizer.jumpToken(false)) return pi;
                break;
            }
            if (tokenizer.getCurrentToken() == tkCOMMA)
            {
                if (!tokenizer.jumpToken(false)) return pi;
                continue;
            }
            return pi;
        }
    }
    
    if (tokenizer.getCurrentToken() != kwVALUES)
        return pi;
    if (!tokenizer.jumpToken(false)) return pi;
    
    if (tokenizer.getCurrentToken() != tkPARENOPEN)
        return pi;
    if (!tokenizer.jumpToken(false)) return pi;
    
    while (true)
    {
        SqlTokenType tType = tokenizer.getCurrentToken();
        wxString tStr = tokenizer.getCurrentTokenString();
        
        if (tStr == "-" || tStr == "+")
        {
            if (!tokenizer.jumpToken(false)) return pi;
            tStr += tokenizer.getCurrentTokenString();
            tType = tkIDENTIFIER;
        }
        
        pi.values.Add(tStr);
        pi.valueTypes.push_back(tType);
        if (!tokenizer.jumpToken(false)) return pi;
        
        if (tokenizer.getCurrentToken() == tkPARENCLOSE)
        {
            break;
        }
        if (tokenizer.getCurrentToken() == tkCOMMA)
        {
            if (!tokenizer.jumpToken(false)) return pi;
            continue;
        }
        return pi;
    }
    
    pi.isValid = true;
    return pi;
}

std::string unescapeSqlString(const std::string& s)
{
    if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'')
    {
        std::string res;
        res.reserve(s.size() - 2);
        for (size_t i = 1; i < s.size() - 1; ++i)
        {
            if (s[i] == '\'' && i + 1 < s.size() - 1 && s[i+1] == '\'')
            {
                res.push_back('\'');
                ++i;
            }
            else
            {
                res.push_back(s[i]);
            }
        }
        return res;
    }
    return s;
}
} // namespace

void ExecuteSqlFrame::OnMenuBatchImport(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM || !databaseM)
        return;

    if (databaseM->getDALDatabase()->getBackendType() != fr::DatabaseBackend::FbCpp)
    {
        wxMessageBox(_("Batch SQL Import is only supported on the modern Firebird C++ (fb-cpp) backend."),
            _("Not Supported"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    wxFileDialog fd(this, _("Select SQL File to Import"), wxEmptyString, wxEmptyString,
        _("SQL files (*.sql)|*.sql|All files (*.*)|*.*"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);

    if (fd.ShowModal() != wxID_OK)
        return;

    wxString filePath = fd.GetPath();

    wxFile file;
    if (!file.Open(filePath))
    {
        wxMessageBox(_("Failed to open the selected file."), _("Error"), wxOK | wxICON_ERROR, this);
        return;
    }

    wxString fileContent;
    if (!file.ReadAll(&fileContent))
    {
        wxMessageBox(_("Failed to read the file content."), _("Error"), wxOK | wxICON_ERROR, this);
        return;
    }
    file.Close();

    ProgressDialog pd(this, _("Batch SQL Import"), 1);
    pd.doShow();
    pd.initProgressIndeterminate(_("Parsing SQL file..."));
    wxYield();

    MultiStatement ms(fileContent);
    std::vector<wxString> statements;
    while (true)
    {
        SingleStatement ss = ms.getNextStatement();
        if (!ss.isValid())
            break;
        if (!ss.isEmptyStatement())
            statements.push_back(ss.getSql());
    }

    if (statements.empty())
    {
        wxMessageBox(_("The selected file contains no SQL statements."), _("Information"), wxOK | wxICON_INFORMATION, this);
        return;
    }

    pd.initProgress(_("Importing statements..."), statements.size(), 0);
    wxYield();

    fr::FbCppDatabase* dbExt = static_cast<fr::FbCppDatabase*>(databaseM->getDALDatabase().get());
    fbcpp::Attachment& attachment = dbExt->getAttachment();

    if (transactionM == nullptr)
        transactionM = databaseM->getDALDatabase()->createTransaction();
    if (!transactionM->isActive())
        transactionM->start();

    fr::FbCppTransaction* trExt = static_cast<fr::FbCppTransaction*>(transactionM.get());
    fbcpp::Transaction& transaction = trExt->getFbCppTransaction();

    size_t stmtIndex = 0;
    size_t totalInserted = 0;
    size_t totalIndividual = 0;
    
    struct BatchGroup {
        wxString prepSql;
        wxString tableName;
        wxArrayString columns;
        std::vector<std::vector<wxString>> rowsValues;
        std::vector<std::vector<SqlTokenType>> rowsValueTypes;
    } currentGroup;

    auto executeCurrentGroup = [&]() -> bool {
        if (currentGroup.rowsValues.empty())
            return true;

        try
        {
            fbcpp::StatementOptions options;
            fbcpp::StatementExt stmt(attachment, transaction, wx2std(currentGroup.prepSql, databaseM->getCharsetConverter()), options);

            fbcpp::BatchOptions batchOptions;
            batchOptions.setMultiError(true);
            fbcpp::Batch batch(stmt, transaction, batchOptions);

            for (size_t r = 0; r < currentGroup.rowsValues.size(); ++r)
            {
                const auto& vals = currentGroup.rowsValues[r];
                const auto& types = currentGroup.rowsValueTypes[r];

                for (size_t c = 0; c < vals.size(); ++c)
                {
                    if (types[c] == kwNULL)
                    {
                        stmt.setNull((unsigned)c);
                    }
                    else if (types[c] == tkSTRING)
                    {
                        std::string unescaped = unescapeSqlString(wx2std(vals[c], databaseM->getCharsetConverter()));
                        stmt.set((unsigned)c, unescaped);
                    }
                    else
                    {
                        std::string rawVal = wx2std(vals[c], databaseM->getCharsetConverter());
                        stmt.set((unsigned)c, rawVal);
                    }
                }
                batch.addMessage();
            }

            auto completionState = batch.execute();
            std::optional<unsigned> errPos = completionState.findError(0);
            if (errPos.has_value())
            {
                auto statusVec = completionState.getStatus(errPos.value());
                throw fbcpp::DatabaseException(fr::FbCppDatabase::getClient(), statusVec.data());
            }

            totalInserted += currentGroup.rowsValues.size();
            currentGroup.rowsValues.clear();
            currentGroup.rowsValueTypes.clear();
            return true;
        }
        catch (const std::exception& e)
        {
            wxString errMsg = wxString::FromUTF8(e.what());
            wxMessageBox(wxString::Format(_("Batch execution failed:\n%s"), errMsg),
                _("Error"), wxOK | wxICON_ERROR, this);
            return false;
        }
    };

    bool ok = true;
    for (stmtIndex = 0; stmtIndex < statements.size(); ++stmtIndex)
    {
        if (pd.isCanceled())
        {
            ok = false;
            break;
        }

        wxString sql = statements[stmtIndex];
        ParsedInsert pi = parseInsertStatement(sql);

        if (pi.isValid)
        {
            wxString prepSql = "INSERT INTO " + pi.tableName;
            if (!pi.columns.IsEmpty())
            {
                prepSql += " (";
                for (size_t i = 0; i < pi.columns.size(); ++i)
                {
                    if (i > 0) prepSql += ", ";
                    prepSql += pi.columns[i];
                }
                prepSql += ")";
            }
            prepSql += " VALUES (";
            for (size_t i = 0; i < pi.values.size(); ++i)
            {
                if (i > 0) prepSql += ", ";
                prepSql += "?";
            }
            prepSql += ")";

            if (currentGroup.tableName == pi.tableName && currentGroup.columns.size() == pi.columns.size())
            {
                bool columnsMatch = true;
                for (size_t i = 0; i < pi.columns.size(); ++i)
                {
                    if (currentGroup.columns[i] != pi.columns[i])
                    {
                        columnsMatch = false;
                        break;
                    }
                }

                if (columnsMatch && currentGroup.rowsValues.size() < 5000)
                {
                    currentGroup.rowsValues.push_back(std::vector<wxString>(pi.values.begin(), pi.values.end()));
                    currentGroup.rowsValueTypes.push_back(pi.valueTypes);
                }
                else
                {
                    if (!executeCurrentGroup())
                    {
                        ok = false;
                        break;
                    }
                    currentGroup.prepSql = prepSql;
                    currentGroup.tableName = pi.tableName;
                    currentGroup.columns = pi.columns;
                    currentGroup.rowsValues.push_back(std::vector<wxString>(pi.values.begin(), pi.values.end()));
                    currentGroup.rowsValueTypes.push_back(pi.valueTypes);
                }
            }
            else
            {
                if (!executeCurrentGroup())
                {
                    ok = false;
                    break;
                }
                currentGroup.prepSql = prepSql;
                currentGroup.tableName = pi.tableName;
                currentGroup.columns = pi.columns;
                currentGroup.rowsValues.push_back(std::vector<wxString>(pi.values.begin(), pi.values.end()));
                currentGroup.rowsValueTypes.push_back(pi.valueTypes);
            }
        }
        else
        {
            if (!executeCurrentGroup())
            {
                ok = false;
                break;
            }

            try
            {
                fr::IStatementPtr st = databaseM->getDALDatabase()->createStatement(transactionM);
                st->prepare(wx2std(sql, databaseM->getCharsetConverter()));
                st->execute();
                totalIndividual++;
            }
            catch (const std::exception& e)
            {
                wxString errMsg = wxString::FromUTF8(e.what());
                wxMessageBox(wxString::Format(_("Statement execution failed:\nStatement: %s\nError: %s"), sql, errMsg),
                    _("Error"), wxOK | wxICON_ERROR, this);
                ok = false;
                break;
            }
        }

        pd.setProgressPosition(stmtIndex + 1);
        if (stmtIndex % 50 == 0)
        {
            wxYield();
        }
    }

    if (ok)
    {
        ok = executeCurrentGroup();
    }

    pd.doHide();

    if (ok)
    {
        if (transactionM != nullptr && transactionM->isActive())
        {
            transactionM->commit();
            transactionM = nullptr;
        }

        wxMessageBox(wxString::Format(_("Batch SQL Import completed successfully.\n\nTotal Batched Inserts: %lu\nTotal Individual Statements: %lu"),
            (unsigned long)totalInserted, (unsigned long)totalIndividual),
            _("Success"), wxOK | wxICON_INFORMATION, this);
    }
    else
    {
        if (transactionM != nullptr && transactionM->isActive())
        {
            transactionM->rollback();
            transactionM = nullptr;
        }

        wxMessageBox(_("Batch SQL Import was aborted. All changes have been rolled back."),
            _("Aborted"), wxOK | wxICON_WARNING, this);
    }
}

void ExecuteSqlFrame::OnMenuShowStatistics(wxCommandEvent& event)
{
    showStatisticsM = event.IsChecked();
}

void ExecuteSqlFrame::OnMenuUpdateShowStatistics(wxUpdateUIEvent& event)
{
    event.Check(showStatisticsM);
}

void ExecuteSqlFrame::OnMenuShowProfiler(wxCommandEvent& WXUNUSED(event))
{
    showProfilerM = !showProfilerM;
    config().setValue("SQLEditorShowProfiler", showProfilerM);
}

void ExecuteSqlFrame::OnMenuUpdateShowProfiler(wxUpdateUIEvent& event)
{
    event.Check(showProfilerM);
}

void ExecuteSqlFrame::OnMenuExecuteFromCursor(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    clearLogBeforeExecution();

    wxString sql(
        styled_text_ctrl_sql->GetTextRange(
            styled_text_ctrl_sql->GetCurrentPos(),
            styled_text_ctrl_sql->GetLength()
        )
    );
    parseStatements(sql, false, false, styled_text_ctrl_sql->GetCurrentPos());
}

void ExecuteSqlFrame::OnMenuExecuteSelection(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    clearLogBeforeExecution();
    if (config().get("TreatAsSingleStatement", false))
        execute(styled_text_ctrl_sql->GetSelectedText(), ";");
    else
        parseStatements(styled_text_ctrl_sql->GetSelectedText(),
            false,
            false,
            styled_text_ctrl_sql->GetSelectionStart()
            );
}

void ExecuteSqlFrame::OnMenuFormatSql(wxCommandEvent& WXUNUSED(event))
{
    int odsMajor = -1;
    int odsMinor = -1;
    if (databaseM && databaseM->isConnected())
    {
        odsMajor = databaseM->getODSVersion().Major();
        odsMinor = databaseM->getODSVersion().Minor();
    }

    styled_text_ctrl_sql->BeginUndoAction();
    wxString text = styled_text_ctrl_sql->GetSelectedText();
    if (!text.IsEmpty())
    {
        wxString formatted = SqlFormatter::format(text, odsMajor, odsMinor);
        styled_text_ctrl_sql->ReplaceSelection(formatted);
    }
    else
    {
        wxString formatted = SqlFormatter::format(styled_text_ctrl_sql->GetText(), odsMajor, odsMinor);
        styled_text_ctrl_sql->SetText(formatted);
    }
    styled_text_ctrl_sql->EndUndoAction();
}


void ExecuteSqlFrame::OnMenuGridFetchAll(wxCommandEvent& WXUNUSED(event))
{
    grid_data->fetchAll();
}

void ExecuteSqlFrame::OnMenuGridCancelFetchAll(wxCommandEvent& WXUNUSED(event))
{
    bgFetchCancelledM = true;
    grid_data->cancelFetchAll();
}

void ExecuteSqlFrame::OnMenuGridAutofitColumns(wxCommandEvent& WXUNUSED(event))
{
    // Issue #228: best-fit columns to their content using bounded row sampling
    // so autofit remains responsive on very large result sets.
    grid_data->autoSizeColumnsSampled();
}

void ExecuteSqlFrame::OnMenuGridAutofitRows(wxCommandEvent& WXUNUSED(event))
{
    grid_data->autofitRows();
}

void ExecuteSqlFrame::OnMenuUpdateGridCellIsBlob(wxUpdateUIEvent& event)
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    event.Enable(dgt && grid_data->GetNumberRows() &&
        dgt->isBlobColumn(grid_data->GetGridCursorCol()));
}

void ExecuteSqlFrame::closeBlobEditor(bool saveBlobValue)
{
    if ((editBlobDlgM) && (editBlobDlgM->IsShown()))
    {
        if (saveBlobValue)
            editBlobDlgM->Close();
        else
            editBlobDlgM->closeDontSave();
    }
}

void ExecuteSqlFrame::updateBlobEditor()
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (!dgt || !grid_data->GetNumberRows())
        return;
    unsigned row = grid_data->GetGridCursorRow();
    unsigned col = grid_data->GetGridCursorCol();

    if (!editBlobDlgM->IsShown())
    {
        editBlobDlgM->Show();
        editBlobDlgM->Update();
    }

    editBlobDlgM->setBlob(grid_data, dgt, statementM, row, col);
    SetFocus();
    grid_data->SetFocus();
}

void ExecuteSqlFrame::OnMenuGridEditBlob(wxCommandEvent& WXUNUSED(event))
{
    if (!editBlobDlgM)
    {
        editBlobDlgM = new EditBlobDialog(this, databaseM->getCharsetConverter());
    }
    updateBlobEditor();
}

void ExecuteSqlFrame::OnMenuGridExportBlob(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (!dgt || !grid_data->GetNumberRows())
        return;
    if (!dgt->isBlobColumn(grid_data->GetGridCursorCol()))
        throw FRError(_("Not a BLOB column"));
    wxString filename = ::wxFileSelector(_("Select a file"), "",
        "", "", "*",
        wxFD_SAVE | wxFD_OVERWRITE_PROMPT, this);
    if (filename.IsEmpty())
        return;

    ProgressDialog pd(this, _("Saving BLOB to file"));
    pd.doShow();
    dgt->exportBlobFile(filename, grid_data->GetGridCursorRow(),
        grid_data->GetGridCursorCol(), &pd);
}

void ExecuteSqlFrame::OnMenuGridImportBlob(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (!dgt || !grid_data->GetNumberRows())
        return;
    if (!dgt->isBlobColumn(grid_data->GetGridCursorCol()))
        throw FRError(_("Not a BLOB column"));
    wxString filename = ::wxFileSelector(_("Select a file"), "",
        "", "", "*",
        wxFD_OPEN | wxFD_FILE_MUST_EXIST, this);
   if (filename.IsEmpty())
        return;

    ProgressDialog pd(this, _("Importing BLOB from file"));
    pd.doShow();
    dgt->importBlobFile(filename, grid_data->GetGridCursorRow(),
        grid_data->GetGridCursorCol(), &pd);
}

void ExecuteSqlFrame::OnMenuGridInsertRow(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable *tb = grid_data->getDataGridTable();
    if (tb && grid_data->GetNumberCols())
    {
        wxArrayString tables;
        tb->getTableNames(tables);
        wxString tab;
        if (tables.GetCount() == 0)
            throw FRError(_("No valid tables found."));
        if (tables.GetCount() == 1)
            tab = tables[0];
        else
        {   // show list of tables for user to select into which one to insert
            tab = wxGetSingleChoice(_("Select a table"),
                _("Multiple tables found"), tables, this);
            if (tab.IsEmpty())
                return;
        }

        // show dialog to enter values
        InsertDialog* id = new InsertDialog(this, tab, tb, statementM,
            databaseM);
        id->Show();
        Disable();
    }
}

// this returns an array of row numbers of fully selected rows, or the number
// of the active row
wxArrayInt getSelectedGridRows(DataGrid* grid)
{
    wxArrayInt rows;
    if (grid)
    {
        // Don't include grid->GetSelectedRows(): on macOS (and some wx versions)
        // a single-cell click is reported in both GetSelectedRows() and the
        // selection blocks below, so the row gets counted twice. The blocks
        // alone correctly cover both row-header clicks and cell selections.

        // add rows in selection blocks that span all columns
        wxGridCellCoordsArray tlCells(grid->GetSelectionBlockTopLeft());
        wxGridCellCoordsArray brCells(grid->GetSelectionBlockBottomRight());
        wxASSERT(tlCells.GetCount() == brCells.GetCount());
        for (size_t i = 0; i < tlCells.GetCount(); ++i)
        {
            wxGridCellCoords tl = tlCells[i];
            wxGridCellCoords br = brCells[i];
            if (tl.GetCol() == 0 && br.GetCol() == grid->GetNumberCols() - 1)
            {
                size_t len = br.GetRow() - tl.GetRow() + 1;
                size_t first = rows.GetCount();
                rows.SetCount(first + len);
                for (size_t j = 0; j < len; ++j)
                    rows[first + j] = tl.GetRow() + j;
            }
        }
        // add the row of the active cell if nothing else is selected
        if (!rows.GetCount())
            rows.Add(grid->GetGridCursorRow());
    }
    return rows;
}

void ExecuteSqlFrame::OnMenuGridDeleteRow(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (!dgt || !grid_data->GetNumberRows())
        return;

    wxArrayInt rows(getSelectedGridRows(grid_data));
    size_t count = rows.GetCount();
    if (count > 1)
    {
        bool agreed = wxOK == showQuestionDialog(this,
            _("Do you really want to delete multiple rows?"),
            wxString::Format(_("You have more than one row selected. Are you sure you wish to delete all %d selected rows?"), int(count)),
            AdvancedMessageDialogButtonsOkCancel(_("Delete")));
        if (!agreed)
            return;
    }

    if (grid_data->IsCellEditControlEnabled())
        grid_data->DisableCellEditControl();

    // The rows are not really removed from the grid (only the color changes).
    // If deleting fails, keep the remaining rows selected.
    size_t removed = dgt->removeViewRows(rows);
    if (removed == count)
        grid_data->ClearSelection();
    else
    {
        for (size_t i = 0; i < removed; i++)
            grid_data->DeselectRow(rows[i]);
    }
}

void ExecuteSqlFrame::OnMenuGridSetFieldToNULL(wxCommandEvent& WXUNUSED(event))
{
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (!dgt)
        return;

    // get selection into array (cells)
    wxGridCellCoordsArray cells = grid_data->getSelectedCells();

    int count = cells.size();
    if (count == 0)
    {
        wxGridCellCoords curCell(grid_data->GetGridCursorRow(),
            grid_data->GetGridCursorCol());
        cells.push_back(curCell);
    }
    if (count > 1)
    {
        bool agreed = wxOK == showQuestionDialog(this,
            _("Do you really want to set multiple fields to NULL?"),
            wxString::Format(_("You have more than one data field selected. Are you sure you wish to set all %d selected fields to NULL?"), count),
            AdvancedMessageDialogButtonsOkCancel(_("Set to NULL")));
        if (!agreed)
            return;
    }

    // check, if a selected column is readonly
    // -> prepare - get distinct list of columns
    std::set<int> colsReadonly;
    for (int i = 0; i < count; i++)
        colsReadonly.insert(cells[i].GetCol());
    // -> remove all fiels that are nullable and not readonly
    for (auto col = colsReadonly.begin(); col != colsReadonly.end();)
    {
        if (!dgt->isReadonlyColumn(*col) && dgt->isNullableColumn(*col))
            colsReadonly.erase(col++);
        else
            ++col;
    }
    // generate a string for message with column names
    wxString colNames = wxEmptyString;
    for (auto col : colsReadonly)
    {
        if (!colNames.IsEmpty())
            colNames += ", ";
        colNames += dgt->GetColLabelValue(col);
    }
    // -> if colNames != "" the user has readonly columns selected
    // -> we will inform him
    if (colNames != wxEmptyString)
    {
        showQuestionDialog(this,
            _("You have read-only or not nullable fields selected!"),
            wxString::Format(_("The following fields are read-only or not nullable:\n%s\n\nThey can not be set to NULL!"), colNames.c_str()),
            AdvancedMessageDialogButtonsOk());
    }

    // set fields to NULL
    for (int i = 0; i < count; i++)
    {
        int row = cells[i].GetRow();
        int col = cells[i].GetCol();

        // do not set to null if field is not nullable or readonly
        if (colsReadonly.find(col) != colsReadonly.end())
            continue;

        dgt->setValueToNull(row, col);

        // if visible, update BLOB editor
        if (editBlobDlgM && editBlobDlgM->IsShown()
            && grid_data->GetGridCursorCol() == col
            && grid_data->GetGridCursorRow() == row)
        {
            editBlobDlgM->setBlob(grid_data, dgt, statementM, row, col, false);
        }
    }

    // fields that change from NOT NULL to NULL need to update the text color
    grid_data->refreshAndInvalidateAttributes();
}

void ExecuteSqlFrame::OnMenuGridCopyAsInsert(wxCommandEvent& WXUNUSED(event))
{
    grid_data->copyToClipboardAsInsert();
}

void ExecuteSqlFrame::OnMenuGridCopyAsInList(wxCommandEvent& WXUNUSED(event))
{
    grid_data->copyToClipboardAsInList();
}

void ExecuteSqlFrame::OnMenuGridCopyAsUpdate(wxCommandEvent& WXUNUSED(event))
{
    grid_data->copyToClipboardAsUpdate();
}

void ExecuteSqlFrame::OnMenuGridCopyAsUpdateInsert(wxCommandEvent& WXUNUSED(event))
{
    grid_data->copyToClipboardAsUpdateInsert();
}

void ExecuteSqlFrame::OnMenuGridSaveAsHtml(wxCommandEvent& WXUNUSED(event))
{
    grid_data->saveAsHTML();
}

void ExecuteSqlFrame::OnMenuGridSaveAsCsv(wxCommandEvent& WXUNUSED(event))
{
    CodeTemplateProcessor ctp(0, this);
    wxString code;
    ctp.processTemplateFile(code,
        config().getSysTemplateFileName("save_as_csv"), 0);

    wxString fileName;
    if (!ctp.getConfig().getValue("CSVExportFileName", fileName))
        return;

    int i;
    if (!ctp.getConfig().getValue("CSVFieldDelimiter", i))
        return;
    static const wxChar fieldDelimiters[] = { '\t', ',', ';' };
    if (i < 0 || i >= sizeof(fieldDelimiters) / sizeof(wxChar))
        return;
    wxChar fieldDelimiter(fieldDelimiters[i]);

    if (!ctp.getConfig().getValue("CSVTextDelimiter", i))
        return;
    static const wxChar textDelimiters[] = { '\0', '"', '\'' };
    if (i < 0 || i >= sizeof(textDelimiters) / sizeof(wxChar))
        return;
    wxChar textDelimiter(textDelimiters[i]);

    grid_data->saveAsCSV(fileName, fieldDelimiter, textDelimiter);
}

void ExecuteSqlFrame::OnMenuGridSaveAsJson(wxCommandEvent& WXUNUSED(event))
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as JSON"),
        wxEmptyString, wxEmptyString, "*.json",
        _("JSON files (*.json)|*.json|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (!fname.empty())
    {
        grid_data->saveAsJSON(fname);
    }
}

void ExecuteSqlFrame::OnMenuGridSaveAsXml(wxCommandEvent& WXUNUSED(event))
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as XML"),
        wxEmptyString, wxEmptyString, "*.xml",
        _("XML files (*.xml)|*.xml|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (!fname.empty())
    {
        grid_data->saveAsXML(fname);
    }
}

void ExecuteSqlFrame::OnMenuGridSaveAsExcel(wxCommandEvent& WXUNUSED(event))
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as Excel XML"),
        wxEmptyString, wxEmptyString, "*.xls",
        _("Excel files (*.xls)|*.xls|XML Spreadsheet (*.xml)|*.xml|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (!fname.empty())
    {
        grid_data->saveAsExcel(fname);
    }
}

void ExecuteSqlFrame::OnMenuGridSaveAsTsv(wxCommandEvent& WXUNUSED(event))
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as TSV"),
        wxEmptyString, wxEmptyString, "*.tsv",
        _("Tab-Separated Values (*.tsv)|*.tsv|Text files (*.txt)|*.txt|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (!fname.empty())
    {
        grid_data->saveAsTSV(fname);
    }
}

void ExecuteSqlFrame::OnMenuGridSaveAsMarkdown(wxCommandEvent& WXUNUSED(event))
{
    wxString fname = ::wxFileSelector(_("Save data in selected cells as Markdown Table"),
        wxEmptyString, wxEmptyString, "*.md",
        _("Markdown files (*.md)|*.md|Text files (*.txt)|*.txt|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_CHANGE_DIR | wxFD_OVERWRITE_PROMPT, this);
    if (!fname.empty())
    {
        grid_data->saveAsMarkdown(fname);
    }
}

void ExecuteSqlFrame::OnMenuGridExportData(wxCommandEvent& WXUNUSED(event))
{
    if (!grid_data)
        return;
    DataExportDialog dlg(this, grid_data);
    dlg.ShowModal();
}

void ExecuteSqlFrame::OnFilterTextChange(wxCommandEvent& WXUNUSED(event))
{
    if (!grid_data || !text_ctrl_filter)
        return;

    wxString query = text_ctrl_filter->GetValue();
    if (query.IsEmpty())
    {
        timerFilterDebounceM.Stop();
        triggerGridFilterNow();
        return;
    }

    int debounceMs = config().get("DataGridFilterDebounceMs", 300);
    if (debounceMs <= 0)
    {
        timerFilterDebounceM.Stop();
        triggerGridFilterNow();
        return;
    }

    if (DataGridTable* table = grid_data->getDataGridTable())
        table->stopBackgroundFilter();

    timerFilterDebounceM.StartOnce(debounceMs);
    updateFilterCountLabel();
}

void ExecuteSqlFrame::OnFilterTextEnter(wxCommandEvent& WXUNUSED(event))
{
    timerFilterDebounceM.Stop();
    triggerGridFilterNow();
}

void ExecuteSqlFrame::OnFilterDebounceTimer(wxTimerEvent& WXUNUSED(event))
{
    timerFilterDebounceM.Stop();
    triggerGridFilterNow();
}

void ExecuteSqlFrame::triggerGridFilterNow()
{
    if (!grid_data || !text_ctrl_filter)
        return;
    DataGridTable* table = grid_data->getDataGridTable();
    if (table)
    {
        table->startFilterRowsAsync(text_ctrl_filter->GetValue());
        grid_data->AdjustScrollbars();
        grid_data->ForceRefresh();
        updateFilterCountLabel();
    }
}

void ExecuteSqlFrame::OnFilterClearClick(wxCommandEvent& WXUNUSED(event))
{
    timerFilterDebounceM.Stop();
    if (text_ctrl_filter)
        text_ctrl_filter->ChangeValue(wxEmptyString);
    if (grid_data)
    {
        DataGridTable* table = grid_data->getDataGridTable();
        if (table)
        {
            table->clearFilterAndSort();
            grid_data->AdjustScrollbars();
            grid_data->ForceRefresh();
            updateFilterCountLabel();
        }
    }
}

void ExecuteSqlFrame::updateFilterCountLabel()
{
    if (!grid_data || !label_filter_count)
        return;
    DataGridTable* table = grid_data->getDataGridTable();
    if (!table)
        return;

    if (table->isFiltering())
    {
        setStaticTextAndRelayout(label_filter_count,
            _("Filtering..."), notebook_pane_2);
        return;
    }

    int filtered = table->GetNumberRows();
    int total = table->getTotalRowCount();
    if (table->isBackgroundFetching())
    {
        wxString txt = (filtered == total)
            ? wxString::Format(_("Fetching... (%d rows)"), total)
            : wxString::Format(_("Filtered: %d / %d rows (fetching...)"), filtered, total);
        setStaticTextAndRelayout(label_filter_count, txt, notebook_pane_2);
        return;
    }
    setStaticTextAndRelayout(label_filter_count,
        formatFilterCountLabel(filtered, total), notebook_pane_2);
}

void ExecuteSqlFrame::populateConnectionSwitcher()
{
    if (!choice_connection_switcher)
        return;

    typedef std::pair<DatabasePtr, wxString> DbPtrLabelPair;
    std::vector<DbPtrLabelPair> databasesWithLabels;

    ServerPtr serverPtr = databaseM ? databaseM->getServer() : nullptr;
    Root* root = serverPtr ? dynamic_cast<Root*>(serverPtr->getParent()) : nullptr;
    if (root)
    {
        for (const ServerPtr& s : root->getServers())
            for (const DatabasePtr& db : s->getDatabases())
            {
                if (!db)
                    continue;

                wxString serverLabel = s->getConnectionString();
                if (serverLabel.IsEmpty())
                    serverLabel = s->getName_();
                wxString label = db->getName_() + db->getEnvironmentSuffix();
                if (!serverLabel.IsEmpty())
                    label += " (" + serverLabel + ")";
                databasesWithLabels.push_back(std::make_pair(db, label));
            }
    }

    availableDatabasesM.clear();
    if (databasesWithLabels.empty())
    {
        choice_connection_switcher->Clear();
    }
    else
    {
        // sort pairs by label of database (case-insensitive with deterministic tie-breaker)
        std::sort(databasesWithLabels.begin(), databasesWithLabels.end(),
            [](const DbPtrLabelPair& p1, const DbPtrLabelPair& p2)
            {
                int cmp = p1.second.CmpNoCase(p2.second);
                return cmp != 0 ? cmp < 0 : p1.second < p2.second;
            });

        // get sorted vectors of databases and labels from sorted vector of pairs
        wxArrayString labels;
        int selectedIdx = -1;
        for (auto& [db, label] : databasesWithLabels)
        {
            if (databaseM == db.get())
                selectedIdx = labels.GetCount();

            availableDatabasesM.push_back(db);
            labels.push_back(label);
        }

        // update list of databases in the choice control (when necessary) and update selection
        if (choice_connection_switcher->GetStrings() != labels)
            choice_connection_switcher->Set(labels);
        if (selectedIdx >= 0 && choice_connection_switcher->GetSelection() != selectedIdx)
            choice_connection_switcher->SetSelection(selectedIdx);
    }
}

void ExecuteSqlFrame::OnConnectionSwitcherSelect(wxCommandEvent& WXUNUSED(event))
{
    if (!choice_connection_switcher)
        return;
    if (isExecutingM || inParseStatementsM)
    {
        populateConnectionSwitcher();
        return;
    }

    int sel = choice_connection_switcher->GetSelection();
    if (sel < 0 || sel >= (int)availableDatabasesM.size())
        return;

    DatabasePtr newDbPtr = availableDatabasesM[sel];
    if (!newDbPtr || newDbPtr.get() == databaseM)
        return;

    if (isTransactionStarted())
    {
        int res = ::wxMessageBox(
            _("You have an active transaction on the current database connection. Do you want to commit changes before switching connections?"),
            _("Switch Database Connection"),
            wxYES_NO | wxCANCEL | wxICON_QUESTION, this);
        if (res == wxCANCEL)
        {
            populateConnectionSwitcher(); // Revert selection
            return;
        }
        bool txOk = (res == wxYES) ? commitTransaction() : rollbackTransaction();
        if (!txOk)
        {
            populateConnectionSwitcher();
            return;
        }
    }

    if (!newDbPtr->isConnected())
    {
        try
        {
            if (!connectDatabase(newDbPtr.get(), this) || !newDbPtr->isConnected())
            {
                populateConnectionSwitcher();
                return;
            }
        }
        catch (const std::exception& e)
        {
            ::wxMessageBox(wxString::FromUTF8(e.what()), _("Connection Failed"), wxOK | wxICON_ERROR, this);
            populateConnectionSwitcher();
            return;
        }
    }

    timerFilterDebounceM.Stop();
    if (text_ctrl_filter)
        text_ctrl_filter->ChangeValue(wxEmptyString);

    closeBlobEditor(false);
    if (editBlobDlgM)
    {
        editBlobDlgM->Destroy();
        editBlobDlgM = nullptr;
    }

    if (grid_data && grid_data->getDataGridTable())
    {
        grid_data->getDataGridTable()->stopBackgroundFilter();
        grid_data->getDataGridTable()->stopBackgroundFetch(true);
        grid_data->getDataGridTable()->setStatement(nullptr);
    }
    if (statementM)
    {
        try { statementM->close(); } catch (...) {}
        statementM = nullptr;
    }
    transactionM = nullptr;
    executedStatementsM.clear();
    inTransaction(false);

    // calling detachObserver() on the current database will close the frame, so let's not do that
    Database* prevDatabase = databaseM;
    databasePtrM = newDbPtr;
    databaseM = newDbPtr.get();

    if (prevDatabase)
        prevDatabase->detachObserver(this);
    databaseM->attachObserver(this, false);

    if (grid_data)
    {
        grid_data->ClearGrid();
        grid_data->onTableCleared();
        grid_data->SetTable(new DataGridTable(statementM, databaseM), true);
        grid_data->SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
        grid_data->setupStyles();
    }
    if (grid_profiler_psql && grid_profiler_psql->getDataGridTable())
    {
        grid_profiler_psql->getDataGridTable()->setStatement(nullptr);
        grid_profiler_psql->ClearGrid();
        grid_profiler_psql->onTableCleared();
        grid_profiler_psql->SetTable(new DataGridTable(nullptr, databaseM), true);
    }
    if (grid_profiler_rs && grid_profiler_rs->getDataGridTable())
    {
        grid_profiler_rs->getDataGridTable()->setStatement(nullptr);
        grid_profiler_rs->ClearGrid();
        grid_profiler_rs->onTableCleared();
        grid_profiler_rs->SetTable(new DataGridTable(nullptr, databaseM), true);
    }

    profilerCheckedM = false;
    profilerAvailableM = false;
    relationNameCacheM.clear();
    updateProfilerTabVisibility();

    historyPositionM = StatementHistory::get(databaseM).size();
    localBuffer.clear();
    clearStatsHistoryNavigationHighlight();

    if (statusbar_1)
    {
        wireCryptStatusM.clear();
        updateConnectionStatus();
        CallAfter(&ExecuteSqlFrame::updateSecurityStatus);
        statusbar_1->SetStatusText("Rows fetched", 1);
        statusbar_1->SetStatusText("Transaction status", 3);
    }

    updateEnvironmentBanner();
    populateConnectionSwitcher();
    setKeywords();
    updateFilterCountLabel();

    if (tree_query_plan)
        tree_query_plan->DeleteAllItems();
}


void ExecuteSqlFrame::OnMenuUpdateGridHasSelection(wxUpdateUIEvent& event)
{
    event.Enable(grid_data->IsSelection());
}

void ExecuteSqlFrame::OnMenuUpdateGridFetchAll(wxUpdateUIEvent& event)
{
    DataGridTable* table = grid_data->getDataGridTable();
    event.Enable(table && table->canFetchMoreRows()
        && !table->getFetchAllRows());
}

void ExecuteSqlFrame::OnMenuUpdateGridCancelFetchAll(wxUpdateUIEvent& event)
{
    DataGridTable* table = grid_data->getDataGridTable();
    event.Enable(table && table->canFetchMoreRows()
        && table->getFetchAllRows());
}

void ExecuteSqlFrame::OnMenuUpdateGridCanSetFieldToNULL(wxUpdateUIEvent& event)
{
    // The set-to-NULL menu item needs the grid to have data AND at least
    // one column that is both writable and nullable. The selection itself
    // is not inspected here — that lookup is expensive, and the actual
    // command re-validates per cell when invoked.
    DataGridTable* dgt = grid_data->getDataGridTable();
    if (dgt && grid_data->GetNumberRows() > 0)
    {
        int cols = grid_data->GetNumberCols();
        for (int i = 0; i < cols; ++i)
        {
            if (!dgt->isReadonlyColumn(i) && dgt->isNullableColumn(i))
            {
                event.Enable(true);
                return;
            }
        }
    }
    event.Enable(false);
}

bool ExecuteSqlFrame::loadSqlFile(const wxString& filename)
{
    if (filenameM.IsOk() && styled_text_ctrl_sql->GetModify())
    {
        Raise();
        int res = showQuestionDialog(this, _("Do you want to save changes to the file?"),
            wxString::Format(_("You have made changes to the file\n\n%s\n\nwhich will be lost if you load another file."),
            filenameM.GetFullPath().c_str()),
            AdvancedMessageDialogButtonsYesNoCancel(_("&Save"), _("Do&n't Save")));
        if (res != wxYES && res != wxNO)
            return false;
        if (res == wxYES && !styled_text_ctrl_sql->SaveFile(filenameM.GetFullPath()))
            return false;
    }

    if (!styled_text_ctrl_sql->LoadFile(filename))
        return false;
    filenameM = filename;
    filenameModificationTimeM = wxFileName(filenameM).GetModificationTime();
    updateFrameTitleM = true;
    return true;
}

//! enable/disable and show/hide controls depending of transaction status
void ExecuteSqlFrame::inTransaction(bool started)
{
    inTransactionM = started;
    splitScreen();
    if (started)
    {
        wxString il = isolationLevelToString(transactionIsolationLevelM);
        statusbar_1->SetStatusText(wxString::Format(_("Transaction started (%s)"), il.c_str()), 3);
    }
    else
    {
        bgFetchUiActiveM = false;
        bgFetchCancelledM = false;
        if (button_status_cancel && !isExecutingM)
            button_status_cancel->Hide();
        grid_data->ClearGrid();
        statusbar_1->SetStatusText(wxEmptyString, 1);
    }
}

bool ExecuteSqlFrame::setSql(wxString sql)
{
    if (filenameM.IsOk() && styled_text_ctrl_sql->GetModify())
    {
        Raise();
        int res = showQuestionDialog(this, _("Do you want to save changes to the file?"),
            wxString::Format(_("You have made changes to the file\n\n%s\n\nwhich will be lost if you set a different statement."),
            filenameM.GetFullPath().c_str()),
            AdvancedMessageDialogButtonsYesNoCancel(_("&Save"), _("Do&n't Save")));
        if (res != wxYES && res != wxNO)
            return false;
        if (res == wxYES && !styled_text_ctrl_sql->SaveFile(filenameM.GetFullPath()))
            return false;
    }

    styled_text_ctrl_sql->SetText(sql);
    styled_text_ctrl_sql->EmptyUndoBuffer();

    filenameM = wxEmptyString;
    filenameModificationTimeM = wxDateTime();
    updateFrameTitleM = true;
    return true;
}

void ExecuteSqlFrame::setupStyles()
{
    styled_text_ctrl_sql->setupStyles();

    if (styled_text_ctrl_stats)
        styled_text_ctrl_stats->setupStyles();
    if (styled_text_ctrl_stats_history)
        styled_text_ctrl_stats_history->setupStyles();

    grid_data->SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
    grid_data->setupStyles();
    if (grid_profiler_psql)
    {
        grid_profiler_psql->SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
        grid_profiler_psql->setupStyles();
    }
    if (grid_profiler_rs)
    {
        grid_profiler_rs->SetBackgroundColour(stylerManager().getDefaultStyle()->getbgColor());
        grid_profiler_rs->setupStyles();
    }
}

void ExecuteSqlFrame::forEachStatsCtrl(
    const std::function<void(StatsOutputCtrl*)>& fn)
{
    if (styled_text_ctrl_stats)
        fn(styled_text_ctrl_stats);
    if (styled_text_ctrl_stats_history)
        fn(styled_text_ctrl_stats_history);
}

StatsOutputCtrl* ExecuteSqlFrame::getActiveStatsCtrl() const
{
    wxWindow* focused = FindFocus();
    if (focused == styled_text_ctrl_stats_history)
        return styled_text_ctrl_stats_history;
    if (focused == styled_text_ctrl_stats)
        return styled_text_ctrl_stats;
    if (notebook_1 && notebook_pane_stats_history)
    {
        int histIdx = notebook_1->FindPage(notebook_pane_stats_history);
        if (histIdx != wxNOT_FOUND && notebook_1->GetSelection() == histIdx)
            return styled_text_ctrl_stats_history;
    }
    return styled_text_ctrl_stats;
}

void ExecuteSqlFrame::updateStatsHistoryTabVisibility()
{
    if (!notebook_1 || !notebook_pane_stats_history)
        return;
    bool showHist = config().get("SQLEditorShowStatsHistory", true);
    int histIdx = notebook_1->FindPage(notebook_pane_stats_history);
    if (showHist && histIdx == wxNOT_FOUND)
    {
        int statsIdx = notebook_1->FindPage(notebook_pane_1);
        size_t insertPos = (statsIdx != wxNOT_FOUND)
            ? static_cast<size_t>(statsIdx + 1) : 1;
        notebook_1->InsertPage(insertPos, notebook_pane_stats_history,
            _("Statistics History"));
    }
    else if (!showHist && histIdx != wxNOT_FOUND)
    {
        notebook_1->RemovePage(static_cast<size_t>(histIdx));
        notebook_pane_stats_history->Hide();
    }
}

void ExecuteSqlFrame::updateProfilerTabVisibility()
{
    if (!notebook_1 || !notebook_pane_3)
        return;
    bool showProfilerTab = databaseM && databaseM->getODSVersion().isFB50OrHigher();
    int profIdx = notebook_1->FindPage(notebook_pane_3);
    if (showProfilerTab && profIdx == wxNOT_FOUND)
    {
        notebook_pane_3->Show();
        notebook_1->AddPage(notebook_pane_3, _("Profiler"));
    }
    else if (!showProfilerTab && profIdx != wxNOT_FOUND)
    {
        notebook_1->RemovePage(static_cast<size_t>(profIdx));
        notebook_pane_3->Hide();
    }
}

void ExecuteSqlFrame::syncStatsHistoryWithStatementHistory(
    StatementHistory::Position pos, const wxString& sql)
{
    if (!styled_text_ctrl_stats_history)
        return;

    const SessionStatsRunRecord* rec =
        statsHistoryIndexM.findMatchingRun(pos, sql);
    if (rec)
    {
        styled_text_ctrl_stats_history->highlightLineRange(
            rec->startLine, rec->endLine);
        if (label_stats_history_status)
        {
            label_stats_history_status->SetLabel(wxString::Format(
                _("History match: #%d (%s)"),
                rec->runId, rec->timeStr.c_str()));
        }
    }
    else
    {
        styled_text_ctrl_stats_history->clearHistoryHighlight();
        if (label_stats_history_status)
        {
            label_stats_history_status->SetLabel(
                _("No statistics in current session for selected history item"));
        }
    }
    if (notebook_pane_stats_history)
        notebook_pane_stats_history->Layout();
}

void ExecuteSqlFrame::clearStatsHistoryNavigationHighlight()
{
    if (styled_text_ctrl_stats_history)
        styled_text_ctrl_stats_history->clearHistoryHighlight();
    if (label_stats_history_status)
        label_stats_history_status->SetLabel(_("Session execution history"));
    if (notebook_pane_stats_history)
        notebook_pane_stats_history->Layout();
}

void ExecuteSqlFrame::OnStatsExpandAll(wxCommandEvent& WXUNUSED(event))
{
    if (styled_text_ctrl_stats)
        styled_text_ctrl_stats->expandAll();
}

void ExecuteSqlFrame::OnStatsCollapseAll(wxCommandEvent& WXUNUSED(event))
{
    if (styled_text_ctrl_stats)
        styled_text_ctrl_stats->collapseAll(currentRunStatementTotalM > 1);
}

void ExecuteSqlFrame::OnStatsHistoryExpandAll(wxCommandEvent& WXUNUSED(event))
{
    if (styled_text_ctrl_stats_history)
        styled_text_ctrl_stats_history->expandAll();
}

void ExecuteSqlFrame::OnStatsHistoryCollapseAll(wxCommandEvent& WXUNUSED(event))
{
    if (styled_text_ctrl_stats_history)
        styled_text_ctrl_stats_history->collapseAll(true);
}

void ExecuteSqlFrame::OnStatsHistoryClear(wxCommandEvent& WXUNUSED(event))
{
    if (styled_text_ctrl_stats_history)
        styled_text_ctrl_stats_history->clearAllContent();
    statsHistoryIndexM.clear();
    clearStatsHistoryNavigationHighlight();
}

void ExecuteSqlFrame::clearLogBeforeExecution()
{
    ++sessionStatsRunCounterM;
    currentRunStatementIndexM = 0;
    currentRunStatementTotalM = 1;
    executionRunStartedM = true;
    logFlushThrottlerM.reset();
    clearStatsHistoryNavigationHighlight();

    if (config().get("SQLEditorClearStatsOnExecute", true) && styled_text_ctrl_stats)
        styled_text_ctrl_stats->clearAllContent();
}

void ExecuteSqlFrame::prepareAndExecute(bool prepareOnly, bool fetchAll)
{
    if (!prepareOnly && databaseM && databaseM->isProductionEnvironment())
    {
        wxString sqlText = styled_text_ctrl_sql->GetSelectedText();
        if (sqlText.Trim().IsEmpty())
            sqlText = styled_text_ctrl_sql->GetText();

        wxString cleanSql = sqlText.Upper();
        cleanSql.Trim(false);
        if (cleanSql.StartsWith("INSERT") || cleanSql.StartsWith("UPDATE") ||
            cleanSql.StartsWith("DELETE") || cleanSql.StartsWith("DROP") ||
            cleanSql.StartsWith("ALTER") || cleanSql.StartsWith("TRUNCATE") ||
            cleanSql.StartsWith("CREATE") || cleanSql.StartsWith("RECREATE") ||
            cleanSql.StartsWith("EXECUTE PROCEDURE"))
        {
            int res = ::wxMessageBox(
                wxString::Format(_("ATTENTION: You are about to execute a modification query on PRODUCTION database '%s'.\n\nStatement snippet:\n%s\n\nAre you sure you want to proceed?"),
                    databaseM->getName_().c_str(), sqlText.Mid(0, 150).c_str()),
                _("Confirm Execution on Production Database"),
                wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
            if (res != wxYES)
                return;
        }
    }

    bool hasSelection = styled_text_ctrl_sql->GetSelectionStart()
        != styled_text_ctrl_sql->GetSelectionEnd();
    bool ok;
    if (hasSelection && config().get("OnlyExecuteSelected", false))
    {
        if (config().get("TreatAsSingleStatement", false))
        {
            ok = execute(styled_text_ctrl_sql->GetSelectedText(), ";",
                prepareOnly, fetchAll);
        }
        else
        {
            ok = parseStatements(styled_text_ctrl_sql->GetSelectedText(),
                false, prepareOnly, styled_text_ctrl_sql->GetSelectionStart(), fetchAll);
        }
    }
    else
    {
        ok = parseStatements(styled_text_ctrl_sql->GetText(), false,
            prepareOnly, 0, fetchAll);
    }

    if (ok || config().get("historyStoreUnsuccessful", true))
    {
        // add to history
        StatementHistory& sh = StatementHistory::get(databaseM);
        wxString histSql = styled_text_ctrl_sql->GetText();
        sh.add(histSql);
        historyPositionM = sh.size();
        if (historyPositionM > 0 && sessionStatsRunCounterM > 0)
        {
            statsHistoryIndexM.bindRunToHistory(
                sessionStatsRunCounterM, historyPositionM - 1, histSql);
        }
    }
    executionRunStartedM = false;

    if (!inTransactionM)
        setViewMode(false, vmEditor);
}

//! adapted so we don't have to change all the other code that utilizes SQL editor
void ExecuteSqlFrame::executeAllStatements(bool closeWhenDone)
{
    clearLogBeforeExecution();
    bool ok = parseStatements(styled_text_ctrl_sql->GetText(), closeWhenDone);
    if (config().get("historyStoreGenerated", true) &&
        (ok || config().get("historyStoreUnsuccessful", true)))
    {
        // add buffer to history
        StatementHistory& sh = StatementHistory::get(databaseM);
        wxString histSql = styled_text_ctrl_sql->GetText();
        sh.add(histSql);
        historyPositionM = sh.size();
        if (historyPositionM > 0 && sessionStatsRunCounterM > 0)
        {
            statsHistoryIndexM.bindRunToHistory(
                sessionStatsRunCounterM, historyPositionM - 1, histSql);
        }
    }
    executionRunStartedM = false;

    if (closeWhenDone && autoCommitM && !inTransactionM)
        Close();
}

//! Parses all sql statements in STC
//! when autoexecute is TRUE, program just waits user to click Commit/Rollback and closes window
//! when autocommit DDL is also set then frame is closed at once if commit was successful
bool ExecuteSqlFrame::parseStatements(const wxString& statements,
    bool closeWhenDone, bool prepareOnly, int selectionOffset, bool fetchAll)
{
    // Re-entrancy guard. The periodic YieldFor() calls below allow the UI
    // event loop to dispatch any *queued* events; even though we filter to
    // wxEVT_CATEGORY_UI (no user input), some UI paths (e.g. menu accelerator
    // synthesised events, idle events) can still re-enter this frame. If
    // we'd already begun parsing, return early rather than nesting.
    if (inParseStatementsM || isExecutingM)
        return false;
    inParseStatementsM = true;
    cancelExecutionM.store(false);
    if (choice_connection_switcher)
        choice_connection_switcher->Enable(false);
    struct ResetGuard
    {
        ExecuteSqlFrame* frame;
        ~ResetGuard()
        {
            frame->inParseStatementsM = false;
            if (frame->choice_connection_switcher && !frame->isExecutingM)
                frame->choice_connection_switcher->Enable(true);
            if (frame->closeRequestedM && !frame->isExecutingM)
            {
                frame->closeRequestedM = false;
                frame->CallAfter([f = frame]() { f->Close(); });
            }
        }
    } g{this};

    // Hold a weak ref to ourselves so we can detect window destruction
    // across a Yield without deferencing a freed pointer in the loop body.
    wxWeakRef<wxWindow> selfRef(this);

    wxBusyCursor cr;
    if (!executionRunStartedM)
        clearLogBeforeExecution();
    {
        MultiStatement countMs(statements);
        int totalStmts = 0;
        while (true)
        {
            SingleStatement css = countMs.getNextStatement();
            if (!css.isValid())
                break;
            wxString dummy;
            if (!css.isCommitStatement() && !css.isRollbackStatement()
                && !css.isSetTermStatement(dummy) && !css.isSetAutoDDLStatement(dummy)
                && !css.isEmptyStatement())
            {
                ++totalStmts;
            }
        }
        currentRunStatementTotalM = (totalStmts > 0) ? totalStmts : 1;
    }

    MultiStatement ms(statements);
    int statementsSinceYield = 0;
    while (true)
    {
        if (cancelExecutionM.load())
        {
            ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);
            log(_("Script execution cancelled by user."), ttError);
            recoverAfterCancel();
            return false;
        }

        SingleStatement ss = ms.getNextStatement();
        if (!ss.isValid())
            break;

        wxString newTerminator, autoDDLSetting;
        if (ss.isCommitStatement())
        {
            if (!commitTransaction())
                return false;
        }
        else if (ss.isRollbackStatement())
            rollbackTransaction();
        else if (ss.isSetTermStatement(newTerminator))
        {
            if (newTerminator.empty())
            {
                ::wxMessageBox(_("SET TERM command found without terminator.\nStopping further execution."),
                    _("Warning"), wxOK | wxICON_WARNING);
                return false;
            }
        }
        else if (ss.isSetAutoDDLStatement(autoDDLSetting))
        {
            if (autoDDLSetting.CmpNoCase("ON") == 0)
                autoCommitM = true;
            else if (autoDDLSetting.CmpNoCase("OFF") == 0)
                autoCommitM = false;
            else if (autoDDLSetting.empty())
                autoCommitM = !autoCommitM;
            else
            {
                ::wxMessageBox(_("SET AUTODDL command found with invalid parameter (has to be \"ON\" or \"OFF\").\nStopping further execution."),
                    _("Warning"), wxOK | wxICON_WARNING);
                return false;
            }
        }
        else if (!ss.isEmptyStatement()
            && !execute(ss.getSql(), ms.getTerminator(), prepareOnly, fetchAll))
        {
            if (!selfRef)
                return false;
            int stmtStart = selectionOffset + ms.getStart();
            // STC uses UTF-8 internally in Unicode build
            // account for possible differences in string length
            // if system charset != UTF-8
            std::string stmt(wx2std(ss.getSql(), &wxConvUTF8));
            int stmtEnd = stmtStart + stmt.size();
            styled_text_ctrl_sql->markText(stmtStart, stmtEnd);
            styled_text_ctrl_sql->SetFocus();
            return false;
        }

        if (!selfRef)
            return false;

        // Long scripts (hundreds-to-thousands of statements) blocked the UI
        // thread for so long that the OS marked the window as "Not
        // Responding". Pump the event loop periodically so the log pane
        // repaints and the window stays responsive. YieldFor with
        // wxEVT_CATEGORY_UI processes UI events only — repaints and other
        // visual updates flow but user-input events (keypresses, clicks)
        // are deferred. Combined with the re-entrancy guard above, this
        // keeps the loop safe. Throttle to every 100 statements so yield
        // cost doesn't dominate runtime. Use the active event loop rather
        // than wxApp because wxApp::YieldFor is not exposed on every wx
        // port.
        if (++statementsSinceYield >= 100)
        {
            if (wxEventLoopBase* loop = wxEventLoopBase::GetActive())
                loop->YieldFor(wxEVT_CATEGORY_UI);
            statementsSinceYield = 0;
            // If the window was destroyed while we yielded (e.g. user
            // closed the parent frame from a non-input event), stop
            // before we touch any of our members.
            if (!selfRef)
                return false;
        }
    }

    if (closeWhenDone)
    {
        closeWhenTransactionDoneM = true;
        // TODO: HOWTO focus toolbar button? button_commit->SetFocus();
    }

    ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);
    if (currentRunStatementTotalM > 1)
        log(_("Script execution finished."));
    return true;
}

void ExecuteSqlFrame::OnMenuUpdateWhenExecutePossible(wxUpdateUIEvent& event)
{
    event.Enable(!closeWhenTransactionDoneM && !isExecutingM
        && !inParseStatementsM && !isGridBackgroundFetching());
}

std::vector<StatsTableActivityItem> ExecuteSqlFrame::collectTableActivity(
    std::map<int, fr::CountInfo>& one,
    std::map<int, fr::CountInfo>& two)
{
    std::vector<StatsTableActivityItem> result;
    fr::IStatementPtr lookupStmt;
    for (auto const& [relId, r1] : two)
    {
        auto i2 = one.find(relId);
        fr::CountInfo r2;
        if (i2 != one.end())
            r2 = i2->second;

        StatsTableActivityItem item;
        if (r1.inserts > r2.inserts)
            item.inserts = r1.inserts - r2.inserts;
        if (r1.updates > r2.updates)
            item.updates = r1.updates - r2.updates;
        if (r1.deletes > r2.deletes)
            item.deletes = r1.deletes - r2.deletes;
        if (r1.readIndex > r2.readIndex)
            item.indexedReads = r1.readIndex - r2.readIndex;
        if (r1.readSequence > r2.readSequence)
            item.sequentialReads = r1.readSequence - r2.readSequence;

        if (item.inserts > 0 || item.updates > 0 || item.deletes > 0
            || item.indexedReads > 0 || item.sequentialReads > 0)
        {
            auto cacheIt = relationNameCacheM.find(relId);
            if (cacheIt != relationNameCacheM.end())
            {
                item.relationName = cacheIt->second;
            }
            else
            {
                try
                {
                    if (!lookupStmt)
                    {
                        lookupStmt = databaseM->getDALDatabase()->createStatement(transactionM);
                        lookupStmt->prepare(
                            "select rdb$relation_name "
                            "from rdb$relations where rdb$relation_id = ?");
                    }
                    lookupStmt->setInt32(0, relId);
                    lookupStmt->execute();
                    if (lookupStmt->fetch())
                    {
                        item.relationName = std2wxIdentifier(
                            lookupStmt->getString(0), databaseM->getCharsetConverter());
                        if (!item.relationName.IsEmpty())
                            relationNameCacheM[relId] = item.relationName;
                    }
                    lookupStmt->close();
                }
                catch (...)
                {
                    lookupStmt.reset();
                }
            }
            if (item.relationName.IsEmpty())
                item.relationName.Format(_("Relation #%d"), relId);
            result.push_back(item);
        }
    }
    return result;
}

void ExecuteSqlFrame::compareCounts(std::map<int, fr::CountInfo>& one,
    std::map<int, fr::CountInfo>& two)
{
    auto items = collectTableActivity(one, two);
    if (!items.empty())
    {
        StatsExpandPrefs prefs = loadStatsExpandPrefs(config());
        auto groupLines = StatsFormatter::formatTableActivityGroup(
            items, prefs.expandTableReads);
        forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
            ctrl->appendGroupLines(groupLines);
        });
    }
}

wxString millisToTimeString(long millis)
{
    if (millis >= 60 * 1000)
    {
        // round to nearest second by adding 500 millis before truncating
        millis += 500;
        int hh = millis / (60 * 60 * 1000);
        millis -= 60 * 60 * 1000 * hh;
        int mm = millis / (60 * 1000);
        millis -= 60 * 1000 * mm;
        int ss = millis / 1000;
        return wxString::Format("%d:%.2d:%.2d (hh:mm:ss)", hh, mm, ss);
    }
    else
        return wxString::Format("%.3fs", 0.001 * millis);
}

SqlWorkerResult ExecuteSqlFrame::runOnWorkerThread(const std::function<void()>& task)
{
    // Race-free signal shared between the persistent worker and the UI thread.
    // If the task finishes within kFastWaitMs (the common case for fast DDL/DML
    // in multi-statement scripts), we return immediately without spawning an OS
    // thread, creating a nested wxGUIEventLoop/wxTimer, toggling the cancel
    // button, or running two full UpdateWindowUI() passes.
    struct CompletionSignal
    {
        std::mutex mutex;
        bool done = false;
        wxEvtHandler* handler = nullptr;
        std::shared_ptr<wxGUIEventLoop> loop;
    };

    constexpr auto kFastWait = std::chrono::milliseconds(15);
    auto signal = std::make_shared<CompletionSignal>();
    wxStopWatch swElapsed;

    isExecutingM = true;
    struct FastExecutingGuard
    {
        ExecuteSqlFrame* frame;
        ~FastExecutingGuard() { frame->isExecutingM = false; }
    } fastGuard{this};

    executionWorkerM.submit(task, cancelExecutionM, [signal]() {
        wxEvtHandler* handler = nullptr;
        std::shared_ptr<wxGUIEventLoop> loop;
        {
            std::lock_guard<std::mutex> lock(signal->mutex);
            signal->done = true;
            handler = signal->handler;
            loop = signal->loop;
        }
        if (handler && loop)
        {
            handler->CallAfter([loop]() {
                if (loop->IsRunning())
                    loop->Exit(0);
            });
        }
    });

    SqlWorkerResult fastResult;
    if (executionWorkerM.waitFor(kFastWait, fastResult))
        return fastResult;

    // Statement exceeded the fast-wait threshold: enter responsive UI wait
    // with cancel button, elapsed timer, and nested event loop.
    if (choice_connection_switcher)
        choice_connection_switcher->Enable(false);

    wxString prevStatusText;
    if (statusbar_1)
        prevStatusText = statusbar_1->GetStatusText(3);

    if (button_status_cancel)
    {
        positionStatusBarCancelButton();
        button_status_cancel->Enable(!cancelExecutionM.load());
        button_status_cancel->Show();
    }
    if (statusbar_1)
    {
        statusbar_1->SetStatusText(
            wxString::Format(_("Executing... (%s)"),
                wxString::FromUTF8(formatExecutionTimerText(swElapsed.Time()))), 3);
    }

    struct SlowUiGuard
    {
        ExecuteSqlFrame* frame;
        wxString savedStatusText;
        ~SlowUiGuard()
        {
            frame->isExecutingM = false;
            if (frame->button_status_cancel)
            {
                frame->button_status_cancel->SetLabel(_("Cancel"));
                frame->button_status_cancel->SetToolTip(
                    CommandManager::get().getToolbarHint(_("Cancel execution or fetch"), Cmds::Query_Cancel));
                frame->button_status_cancel->Hide();
            }
            if (frame->statusbar_1 && !frame->cancelExecutionM.load())
                frame->statusbar_1->SetStatusText(savedStatusText, 3);
            if (frame->choice_connection_switcher && !frame->inParseStatementsM)
                frame->choice_connection_switcher->Enable(true);
            frame->UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
        }
    } slowGuard{this, prevStatusText};

    UpdateWindowUI(wxUPDATE_UI_FROMIDLE);

    auto loop = std::make_shared<wxGUIEventLoop>();
    bool alreadyDone = false;
    {
        std::lock_guard<std::mutex> lock(signal->mutex);
        if (signal->done)
        {
            alreadyDone = true;
        }
        else
        {
            signal->handler = GetEventHandler();
            signal->loop = loop;
        }
    }

    if (!alreadyDone)
    {
        long lastDisplayedSeconds = swElapsed.Time() / 1000;
        wxTimer pollTimer;
        pollTimer.Bind(wxEVT_TIMER, [this, signal, loop, &swElapsed, &lastDisplayedSeconds](wxTimerEvent&) {
            bool done = false;
            {
                std::lock_guard<std::mutex> lock(signal->mutex);
                done = signal->done;
            }
            if (done)
            {
                if (loop->IsRunning())
                    loop->Exit(0);
                return;
            }
            long elapsedMs = swElapsed.Time();
            long elapsedSec = elapsedMs / 1000;
            if (elapsedSec != lastDisplayedSeconds && statusbar_1 && !cancelExecutionM.load())
            {
                lastDisplayedSeconds = elapsedSec;
                statusbar_1->SetStatusText(
                    wxString::Format(_("Executing... (%s)"),
                        wxString::FromUTF8(formatExecutionTimerText(elapsedMs))), 3);
            }
        });
        pollTimer.Start(50);
        {
            std::lock_guard<std::mutex> lock(signal->mutex);
            alreadyDone = signal->done;
        }
        if (!alreadyDone)
            loop->Run();
        pollTimer.Stop();
    }

    return executionWorkerM.wait();
}

void ExecuteSqlFrame::cancelExecution()
{
    if (!isExecutingM && !inParseStatementsM)
    {
        if (grid_data && isGridBackgroundFetching())
        {
            bgFetchCancelledM = true;
            if (statusbar_1)
                statusbar_1->SetStatusText(_("Cancelling fetch..."), 3);
            grid_data->cancelFetchAll();
            UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
        }
        return;
    }

    // If a graceful cancel (fb_cancel_raise) was already requested and the
    // engine is still blocked (e.g. inside an uninterruptible sort/DISTINCT
    // phase), offer to forcibly abort the connection via fb_cancel_abort.
    if (cancelExecutionM.load() && isExecutingM && databaseM && databaseM->getDALDatabase())
    {
        int res = ::wxMessageBox(
            _("The Firebird server has not responded to the graceful cancel request yet.\n\nDo you want to forcibly abort the database connection (fb_cancel_abort)?"),
            _("Force Abort Connection"),
            wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
        if (res == wxYES)
        {
            abortRequestedM = true;
            statusbar_1->SetStatusText(_("Aborting connection..."), 3);
            if (button_status_cancel)
                button_status_cancel->Enable(false);
            try
            {
                databaseM->getDALDatabase()->cancelOperation(true);
            }
            catch (const std::exception& e)
            {
                ScrollAtEnd sae(styled_text_ctrl_stats);
                log(wxString::Format(_("Force abort failed: %s"),
                    wxString::FromUTF8(e.what())), ttError);
            }
            catch (...)
            {
            }
        }
        return;
    }

    cancelExecutionM.store(true);
    if (button_status_cancel)
    {
        button_status_cancel->SetLabel(_("Abort"));
        button_status_cancel->SetToolTip(_("Force abort connection (fb_cancel_abort) if server does not respond"));
        positionStatusBarCancelButton();
    }
    statusbar_1->SetStatusText(_("Cancelling execution..."), 3);
    UpdateWindowUI(wxUPDATE_UI_FROMIDLE);

    if (isExecutingM && databaseM && databaseM->getDALDatabase())
    {
        try
        {
            databaseM->getDALDatabase()->cancelOperation(false);
        }
        catch (const std::exception& e)
        {
            ScrollAtEnd sae(styled_text_ctrl_stats);
            log(wxString::Format(_("Cancel request failed: %s"),
                wxString::FromUTF8(e.what())), ttError);
        }
        catch (...)
        {
        }
    }
}

void ExecuteSqlFrame::recoverAfterCancel()
{
    statementM = nullptr;
    bool needReconnect = abortRequestedM;
    if (isTransactionStarted())
    {
        if (!rollbackTransaction())
            needReconnect = true;
    }
    transactionM = nullptr;
    statementM = nullptr;
    inTransaction(false);
    executedStatementsM.clear();
    abortRequestedM = false;

    if (needReconnect && databaseM && databaseM->getDALDatabase())
    {
        // Re-establish the attachment at DAL level only, so that other open
        // editors are not closed by a Database::setDisconnected() notification.
        try
        {
            try { databaseM->getDALDatabase()->disconnect(); } catch (...) {}
            databaseM->getDALDatabase()->connect();
            log(_("Statement cancelled by user - connection re-established."));
        }
        catch (const std::exception& e)
        {
            log(wxString::Format(_("Could not re-establish connection: %s"),
                wxString::FromUTF8(e.what())), ttError);
        }
    }
}

bool ExecuteSqlFrame::execute(wxString sql, const wxString& terminator,
    bool prepareOnly, bool fetchAll)
{
    if (isExecutingM)
        return false;
    if (!inParseStatementsM)
    {
        cancelExecutionM.store(false);
        abortRequestedM = false;
    }
    else if (cancelExecutionM.load())
        return false;

    struct CloseAfterExecuteGuard
    {
        ExecuteSqlFrame* frame;
        ~CloseAfterExecuteGuard()
        {
            if (!frame->inParseStatementsM && frame->closeRequestedM && !frame->isExecutingM)
            {
                frame->closeRequestedM = false;
                frame->CallAfter([f = frame]() { f->Close(); });
            }
        }
    } closeGuard{this};

    if (grid_data && grid_data->getDataGridTable())
    {
        grid_data->getDataGridTable()->stopBackgroundFilter();
        grid_data->getDataGridTable()->stopBackgroundFetch(true);
    }

    if (!inParseStatementsM && !executionRunStartedM)
        clearLogBeforeExecution();

    ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);

    // check if sql only contains comments
    SqlTokenizer tk(sql);
    bool hasStatements = false;
    do
    {
        SqlTokenType stt = tk.getCurrentToken();
        if (stt != tkWHITESPACE && stt != tkCOMMENT && stt != tkEOF)
        {
            hasStatements = true;
            break;
        }
    }
    while (tk.nextToken());
    if (!hasStatements)
    {
        log(_("Parsed statement: ") + sql, ttSql);
        log(_("Empty statement detected, bailing out..."));
        if (!inParseStatementsM)
            executionRunStartedM = false;
        return true;
    }
    

    SqlStatement stm(sql, databaseM, terminator);

    if ((stm.getAction() == actCONNECT) || (stm.getAction() == actCREATE_DATABASE))
    {
        log(_("Cannot use 'CONNECT' or 'CREATE DATABASE' statement in a SQL script"), ttError);
        splitScreen();
        if (!inParseStatementsM)
            executionRunStartedM = false;
        return false;
    }
    else if (stm.getAction() == actDISCONNECT)
    {
        log(_("Cannot use 'DISCONNECT' statement in a SQL script"), ttError);
        splitScreen();
        if (!inParseStatementsM)
            executionRunStartedM = false;
        return false;
    }
    if (styled_text_ctrl_sql->isCompletionListActive())
        styled_text_ctrl_sql->cancelCompletionList();    // remove the list if needed
    int statsPageIdx = notebook_1->FindPage(notebook_pane_1);
    if (statsPageIdx != wxNOT_FOUND)
        notebook_1->SetSelection(statsPageIdx);

    const StatsExpandPrefs expandPrefs = loadStatsExpandPrefs(config());
    ++currentRunStatementIndexM;
    const wxString runLabel = StatsFormatter::formatRunLabel(
        sessionStatsRunCounterM, currentRunStatementIndexM, currentRunStatementTotalM);
    const wxString runTimeStr = wxDateTime::Now().Format("%H:%M:%S");
    const wxString sqlPreview = StatsFormatter::extractSqlPreview(sql);

    if (styled_text_ctrl_stats)
        styled_text_ctrl_stats->beginStatementRun(runLabel, runTimeStr, sqlPreview);
    if (styled_text_ctrl_stats_history)
    {
        int histStartLine = styled_text_ctrl_stats_history->beginStatementRun(
            runLabel, runTimeStr, sqlPreview);
        statsHistoryIndexM.startRun(
            sessionStatsRunCounterM, runTimeStr, histStartLine);
    }
    statementStatsBlockOpenM = true;

    wxStopWatch swTotal;
    bool retval = true;
    bool wasCancelled = false;
    long waitForParameterInputTime = 0;

    struct StatementStatsGuard
    {
        ExecuteSqlFrame* frame;
        wxStopWatch* sw;
        long* waitTime;
        bool* ok;
        bool* cancelled;
        bool prepareOnlyFlag;
        ~StatementStatsGuard()
        {
            if (frame->statementStatsBlockOpenM)
            {
                wxString totalStr = millisToTimeString(sw->Time() - *waitTime);
                wxString headerStatus = totalStr;
                if (*cancelled)
                    headerStatus += " - " + wxString(_("CANCELLED"));
                else if (!*ok)
                    headerStatus += " - " + wxString(_("ERROR"));
                else if (prepareOnlyFlag)
                    headerStatus += " - " + wxString(_("prepared"));

                if (!prepareOnlyFlag)
                {
                    wxString totalLine = wxString::Format(
                        _("  Total execution time: %s"), totalStr.c_str());
                    frame->forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                        ctrl->appendStandaloneLine(
                            totalLine, StatsStyle::GroupHeader, 1);
                    });
                }

                frame->forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                    ctrl->finishStatementRun(headerStatus, !*ok || *cancelled);
                });
                frame->statementStatsBlockOpenM = false;
            }
            if (frame->styled_text_ctrl_stats_history && frame->sessionStatsRunCounterM > 0)
            {
                frame->statsHistoryIndexM.updateRunEndLine(
                    frame->sessionStatsRunCounterM,
                    frame->styled_text_ctrl_stats_history->getLastContentLine());
            }
            if (!frame->inParseStatementsM)
                frame->executionRunStartedM = false;
        }
    } statsGuard{this, &swTotal, &waitForParameterInputTime, &retval, &wasCancelled, prepareOnly};

    try
    {
        // Tear down any previous statement, open cursor, and row/BLOB buffers
        // BEFORE starting a new transaction or preparing the next statement (#779).
        timerFilterDebounceM.Stop();
        if (text_ctrl_filter)
            text_ctrl_filter->ChangeValue(wxEmptyString);
        if (grid_data)
        {
            if (DataGridTable* prevTb = grid_data->getDataGridTable())
                prevTb->setStatement(nullptr);
            grid_data->ClearGrid();
        }
        if (statementM)
        {
            try { statementM->close(); } catch (...) {}
            statementM = nullptr;
        }

        bool startedTransactionNow = false;
        if (!isTransactionStarted())
        {
            startedTransactionNow = true;

            if (transactionM == nullptr)
                transactionM = databaseM->getDALDatabase()->createTransaction();

            // the access mode the transaction is started with: editing the
            // grid must be disabled for a read-only transaction (issue #828)
            fr::TransactionAccessMode startedMode = transactionAccessModeM;
            if (!transactionM->isActive())
            {
                fr::TransactionIsolationLevel level = transactionIsolationLevelM;
                fr::TransactionAccessMode mode = transactionAccessModeM;
                fr::TransactionLockResolution resolution = transactionLockResolutionM;

                // For SELECTs from system and monitoring tables use a
                // read-only Read Committed (or Read Consistency on FB4+)
                // transaction for better stability and to avoid hangs with
                // Snapshot isolation. Only look at the tables read: system
                // columns like RDB$DB_KEY of user tables don't count, those
                // rows must stay editable (issue #828).
                if (SqlTokenizer::isSystemTableSelect(sql))
                {
                    if (level != fr::TransactionIsolationLevel::ReadCommitted &&
                        level != fr::TransactionIsolationLevel::ReadConsistency &&
                        level != fr::TransactionIsolationLevel::ReadDirty)
                    {
                        level = fr::TransactionIsolationLevel::ReadCommitted;
                    }
                    mode = fr::TransactionAccessMode::Read;
                    resolution = fr::TransactionLockResolution::NoWait;
                }
                transactionM->setAccessMode(mode);
                startedMode = mode;
                transactionM->setIsolationLevel(level);
                transactionM->setLockResolution(resolution);
            }
            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->beginPrepareGroup(sql, startedTransactionNow);
            });
            sae.scroll();
            flushLogView();
            transactionM->start();
            inTransaction(true);

            grid_data->EnableEditing(startedMode == fr::TransactionAccessMode::Write);
        }

        int fetch1 = 0, mark1 = 0, read1 = 0, write1 = 0, ins1 = 0, upd1 = 0,
            del1 = 0, ridx1 = 0, rseq1 = 0, mem1 = 0;
        int fetch2, mark2, read2, write2, ins2, upd2, del2, ridx2, rseq2, mem2;
        std::map<int, fr::CountInfo> counts1, counts2;
        bool doShowStats = showStatisticsM;
        if (!prepareOnly && doShowStats)
        {
            databaseM->getDALDatabase()->getStatistics(&fetch1, &mark1, &read1, &write1, &mem1);
            databaseM->getDALDatabase()->getCounts(&ins1, &upd1, &del1, &ridx1, &rseq1);
            databaseM->getDALDatabase()->getDetailedCounts(counts1);
        }
        statementM = databaseM->getDALDatabase()->createStatement(transactionM);
        if (!startedTransactionNow)
        {
            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->beginPrepareGroup(sql, false);
            });
            sae.scroll();
            flushLogView();
        }
        {
            std::string stdSql = wx2std(sql, databaseM->getCharsetConverter());
            SqlWorkerResult prepRes = runOnWorkerThread([this, &stdSql]() {
                statementM->prepare(stdSql);
            });
            if (prepRes.outcome == SqlExecutionOutcome::Cancelled)
            {
                wasCancelled = true;
                splitScreen();
                log(_("Statement execution cancelled by user."), ttError);
                recoverAfterCancel();
                statusbar_1->SetStatusText(_("Execution cancelled"), 3);
                retval = false;
                return retval;
            }
            else if (prepRes.outcome == SqlExecutionOutcome::Error)
            {
                throw std::runtime_error(prepRes.errorMessage);
            }
            else if (prepRes.outcome == SqlExecutionOutcome::SystemError)
            {
                splitScreen();
                log(_("SYSTEM ERROR!"), ttError);
                retval = false;
                return retval;
            }
            wxString prepTimeStr = millisToTimeString(prepRes.elapsedMillis);
            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->completePrepareGroup(
                    sql, startedTransactionNow, prepTimeStr, expandPrefs.expandPrepare);
            });
        }

        bool hasColumns = false;
        try
        {
            int cols = statementM->getColumnCount();
            hasColumns = cols > 0;
            if (doShowStats && cols > 0)
            {
                std::vector<wxString> fieldLines;
                fieldLines.reserve(static_cast<size_t>(cols));
                for (int i = 0; i < cols; i++)
                {
                    wxString tablename(std2wxIdentifier(statementM->getColumnTable(i),
                        databaseM->getCharsetConverter()));
                    wxString colname(std2wxIdentifier(statementM->getColumnName(i),
                        databaseM->getCharsetConverter()));
                    wxString aliasname(std2wxIdentifier(statementM->getColumnAlias(i),
                        databaseM->getCharsetConverter()));
                    fieldLines.push_back(wxString::Format(
                        _("Field #%02d: %s.%s Alias:%s Type:%s len: %d scale: %d"),
                        i + 1, tablename.c_str(), colname.c_str(), aliasname.c_str(),
                        DALtype2string(
                            databaseM,
                            statementM->getColumnType(i),
                            statementM->getColumnSubtype(i),
                            statementM->getColumnSize(i),
                            statementM->getColumnScale(i)).c_str(),
                        statementM->getColumnSize(i),
                        statementM->getColumnScale(i)));
                }
                auto fldGroup = StatsFormatter::formatFieldsGroup(
                    fieldLines, expandPrefs.expandFields);
                forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                    ctrl->appendGroupLines(fldGroup);
                });
            }
        }
        catch(std::exception&)    // reading column info might fail,
        {                          // but we still want to show the plan
        }                          // so we have separate exception handlers

        try
        {
            std::string plan = statementM->getPlan();
            wxString planStr(plan.c_str(), *databaseM->getCharsetConverter());
            auto planGroup = StatsFormatter::formatPlanGroup(
                planStr, expandPrefs.expandPlan);
            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->appendGroupLines(planGroup);
            });
            updateQueryPlanTree(planStr);
        }
        catch(std::exception&)
        {
            auto planGroup = StatsFormatter::formatPlanGroup(
                _("Plan not available."), expandPrefs.expandPlan);
            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->appendGroupLines(planGroup);
            });
        }

        // The "Statement prepared" text and the plan must be painted before
        // the blocking execute() call below freezes the UI (#747).
        sae.scroll();
        flushLogView();

        if (prepareOnly)
            return true;

        int paramCount = statementM->getParameterCount();
        auto paramGroup = StatsFormatter::formatParametersGroup(
            paramCount, expandPrefs.expandParameters);
        forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
            ctrl->appendGroupLines(paramGroup);
        });
        //Define parameters here:
        if (paramCount > 0)
        {
            //Insert parameters here:
            InsertParametersDialog id(this, statementM,
                databaseM, parameterSaveList, parameterSaveListOptionNull);
            int dlgRes = id.ShowModal();
            waitForParameterInputTime = id.swWaitForParameterInputTime.Time();
            if (id.isFetchAllRequested())
                fetchAll = true;
            if (dlgRes != wxID_OK)
            {
                wasCancelled = true;
                splitScreen();
                log(_("Statement execution cancelled by user."), ttError);
                try { statementM->close(); } catch (...) {}
                statementM = nullptr;
                if (startedTransactionNow)
                    rollbackTransaction();
                statusbar_1->SetStatusText(_("Execution cancelled"), 3);
                retval = false;
                return retval;
            }
        }

        int64_t profileSessionId = 0;
        bool profilingStarted = false;
        bool profilerEnabled = config().get("SQLEditorEnableProfiler", false);
        if (profilerEnabled && showProfilerM && databaseM->getODSVersion().isFB50OrHigher())
        {
            // Extra check to see if RDB$PROFILER package is actually available
            if (!profilerCheckedM)
            {
                profilerCheckedM = true;
                wxLogDebug("ExecuteSqlFrame::execute() - Checking if RDB$PROFILER is available.");
                try {
                    fr::ITransactionPtr trCheck = databaseM->getDALDatabase()->createTransaction();
                    trCheck->setAccessMode(fr::TransactionAccessMode::Read);
                    trCheck->start();
                    {
                        fr::IStatementPtr stCheck = databaseM->getDALDatabase()->createStatement(trCheck);
                        stCheck->prepare("SELECT 1 FROM RDB$PACKAGES WHERE RDB$PACKAGE_NAME = 'RDB$PROFILER'");
                        stCheck->execute();
                        profilerAvailableM = stCheck->fetch();
                    }
                    trCheck->commit();
                } catch(...) {
                    profilerAvailableM = false;
                }
                wxLogDebug("ExecuteSqlFrame::execute() - RDB$PROFILER available: %d", (int)profilerAvailableM);
            }

            if (profilerAvailableM)
            {
                wxLogDebug("ExecuteSqlFrame::execute() - Starting profiler session.");
                try {
                    fr::IStatementPtr stProf = databaseM->getDALDatabase()->createStatement(transactionM);
                    stProf->prepare("SELECT RDB$PROFILER.START_SESSION(?) FROM RDB$DATABASE");
                    stProf->setString(0, "FlameRobin");
                    wxLogDebug("ExecuteSqlFrame::execute() - Executing profiler start statement.");
                    stProf->execute();
                    wxLogDebug("ExecuteSqlFrame::execute() - Fetching profiler session ID.");
                    if (stProf->fetch())
                        profileSessionId = stProf->getInt64(0);
                    profilingStarted = (profileSessionId != 0);
                    wxLogDebug("ExecuteSqlFrame::execute() - Profiler session ID: %lld", (long long)profileSessionId);
                } catch(const std::exception& e) {
                    wxLogDebug("ExecuteSqlFrame::execute() - Profiler start failed: %s", e.what());
                } catch(...) {
                    wxLogDebug("ExecuteSqlFrame::execute() - Profiler start failed with unknown error.");
                }
            }
            else
            {
                wxLogDebug("ExecuteSqlFrame::execute() - RDB$PROFILER package not found or disabled, skipping profiling.");
            }
        }
        else if (!profilerEnabled)
        {
            wxLogDebug("ExecuteSqlFrame::execute() - Profiling disabled by configuration.");
        }

        forEachStatsCtrl([](StatsOutputCtrl* ctrl) {
            ctrl->beginExecutionGroup();
        });
        sae.scroll();
        flushLogView();
        wxString execElapsedStr;
        {
            SqlWorkerResult execRes = runOnWorkerThread([this]() {
                statementM->execute();
            });
            if (execRes.outcome == SqlExecutionOutcome::Cancelled)
            {
                wasCancelled = true;
                splitScreen();
                log(_("Statement execution cancelled by user."), ttError);
                recoverAfterCancel();
                statusbar_1->SetStatusText(_("Execution cancelled"), 3);
                retval = false;
                return retval;
            }
            else if (execRes.outcome == SqlExecutionOutcome::Error)
            {
                throw std::runtime_error(execRes.errorMessage);
            }
            else if (execRes.outcome == SqlExecutionOutcome::SystemError)
            {
                splitScreen();
                log(_("SYSTEM ERROR!"), ttError);
                retval = false;
                return retval;
            }
            execElapsedStr = millisToTimeString(execRes.elapsedMillis);
        }

        if (profilingStarted)
        {
            try {
                fr::IStatementPtr stProf = databaseM->getDALDatabase()->createStatement(transactionM);
                stProf->prepare("EXECUTE PROCEDURE RDB$PROFILER.FINISH_SESSION(TRUE)");
                stProf->execute();
                
                // PSQL Stats
                fr::IStatementPtr stPsql = databaseM->getDALDatabase()->createStatement(transactionM);
                std::string reqNameCol = "REQUEST_NAME";
                try {
                    stPsql->prepare("SELECT REQUEST_NAME FROM PLG$PROF_REQUESTS WHERE 1=0");
                } catch(...) {
                    reqNameCol = "NAME";
                }

                stPsql->prepare("SELECT REQ." + reqNameCol + ", STAT.LINE_NUM, STAT.COLUMN_NUM, STAT.COUNTER, STAT.TOTAL_TIME / 1000000.0, STAT.MAX_TIME / 1000000.0 "
                                "FROM PLG$PROF_PSQL_STATS STAT "
                                "JOIN PLG$PROF_REQUESTS REQ ON STAT.PROFILE_ID = REQ.PROFILE_ID AND STAT.REQUEST_ID = REQ.REQUEST_ID "
                                "WHERE STAT.PROFILE_ID = ? "
                                "ORDER BY STAT.TOTAL_TIME DESC");
                stPsql->setInt64(0, profileSessionId);
                stPsql->execute();
                
                DataGridTable* tbPsql = new DataGridTable(stPsql, databaseM);
                if (grid_profiler_psql)
                {
                    grid_profiler_psql->SetTable(tbPsql, true);
                    grid_profiler_psql->fetchData(true);
                }
                else
                    delete tbPsql;

                // Record Source Stats
                fr::IStatementPtr stRs = databaseM->getDALDatabase()->createStatement(transactionM);
                stRs->prepare("SELECT RS.SOURCE_NAME, RSS.COUNTER, RSS.TOTAL_TIME / 1000000.0 "
                               "FROM PLG$PROF_RECORD_SOURCE_STATS RSS "
                               "JOIN PLG$PROF_RECORD_SOURCES RS ON RSS.PROFILE_ID = RS.PROFILE_ID AND RSS.CURSOR_ID = RS.CURSOR_ID AND RSS.SOURCE_ID = RS.SOURCE_ID "
                               "WHERE RSS.PROFILE_ID = ? "
                               "ORDER BY RSS.TOTAL_TIME DESC");
                stRs->setInt64(0, profileSessionId);
                stRs->execute();
                
                DataGridTable* tbRs = new DataGridTable(stRs, databaseM);
                if (grid_profiler_rs)
                {
                    grid_profiler_rs->SetTable(tbRs, true);
                    grid_profiler_rs->fetchData(true);
                }
                else
                    delete tbRs;
            } catch(...) {}
        }
        fr::StatementType type = statementM->getType();
        if (hasColumns)            // for select statements: show data
        {
            if (text_ctrl_filter && !text_ctrl_filter->IsEmpty())
                text_ctrl_filter->ChangeValue(wxEmptyString);

            DataGridTable* tb = grid_data->getDataGridTable();
            if (tb)
            {
                tb->clearFilterAndSort();
                tb->setStatement(statementM);
            }
            grid_data->fetchData(
                transactionAccessModeM == fr::TransactionAccessMode::Read,
                false);
            setViewMode(vmGrid);
            updateFilterCountLabel();
            grid_data->AdjustScrollbars();
            grid_data->ForceRefresh();
        }

        wxString affectedRowsSummary;
        if (type != fr::StatementType::Select && !hasColumns)
        {
            if (type == fr::StatementType::Insert || type == fr::StatementType::Delete
                || type == fr::StatementType::ExecProcedure || type == fr::StatementType::Update
                || type == fr::StatementType::Merge)
            {
                try
                {
                    int affectedRows = statementM->getAffectedRows();
                    wxString addon = (affectedRows % 10 != 1) ? "s" : "";
                    affectedRowsSummary = wxString::Format(
                        _("%d row%s affected directly."), affectedRows, addon.c_str());
                    statusbar_1->SetStatusText(affectedRowsSummary, 1);
                }
                catch (std::exception&)
                {
                }
            }
        }
        else if (type != fr::StatementType::Select && hasColumns)
        {
            try
            {
                int affectedRows = statementM->getAffectedRows();
                wxString addon = (affectedRows % 10 != 1) ? "s" : "";
                affectedRowsSummary = wxString::Format(
                    _("%d row%s affected directly."), affectedRows, addon.c_str());
            }
            catch (...) {}
        }

        forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
            ctrl->completeExecutionGroup(
                execElapsedStr, affectedRowsSummary, expandPrefs.expandExecution);
        });

        if (doShowStats)
        {
            databaseM->getDALDatabase()->getStatistics(
                &fetch2, &mark2, &read2, &write2, &mem2);
            databaseM->getDALDatabase()->getCounts(
                &ins2, &upd2, &del2, &ridx2, &rseq2);

            auto bufGroup = StatsFormatter::formatBufferMetricsGroup(
                fetch2 - fetch1, read2 - read1, write2 - write1, mark2 - mark1,
                expandPrefs.expandBufferMetrics);
            auto recGroup = StatsFormatter::formatRecordMetricsGroup(
                ridx2 - ridx1, rseq2 - rseq1, expandPrefs.expandRecordMetrics);
            auto dmlGroup = StatsFormatter::formatDmlMetricsGroup(
                ins2 - ins1, upd2 - upd1, del2 - del1, expandPrefs.expandDmlMetrics);
            auto memGroup = StatsFormatter::formatMemoryMetricsGroup(
                mem2 - mem1, expandPrefs.expandMemoryMetrics);

            forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
                ctrl->appendGroupLines(bufGroup);
                ctrl->appendGroupLines(recGroup);
                ctrl->appendGroupLines(dmlGroup);
                ctrl->appendGroupLines(memGroup);
            });

            databaseM->getDALDatabase()->getDetailedCounts(counts2);
            compareCounts(counts1, counts2);
        }

        if (hasColumns && grid_data)
        {
            if (DataGridTable* tb = grid_data->getDataGridTable())
            {
                if (fetchAll || tb->getFetchAllRows())
                    grid_data->fetchAll();
                else if (tb->canFetchMoreRows())
                    grid_data->enableIdleFetch();
            }
        }

        if (type != fr::StatementType::Select && !hasColumns) // for other statements: show rows affected
        {   // left trim
            wxString::size_type p = sql.find_first_not_of(" \n\t\r");
            if (p != wxString::npos && p > 0)
                sql.erase(0, p);
            if (stm.isDDL())
                type = fr::StatementType::DDL;
            if (type == fr::StatementType::DDL)
                relationNameCacheM.clear();
            executedStatementsM.push_back(stm);
            setViewMode(vmEditor);
            if (type == fr::StatementType::DDL && autoCommitM)
            {
                if (!commitTransaction())
                    retval = false;
            }
        }
        else if (type != fr::StatementType::Select && hasColumns)
        {
            executedStatementsM.push_back(stm);
        }
    }
    catch(const std::exception& e)
    {
        splitScreen();
        wxString msg(wxString::FromUTF8(e.what()));
        log(_("Error: ") + msg, ttError);
        retval = false;
    }
    catch (...)
    {
        splitScreen();
        log(_("SYSTEM ERROR!"), ttError);
        retval = false;
    }

    // Note: autofit-on-execute is handled inside DataGrid::fetchData,
    // which is the single place a fresh result set is rendered. A second
    // pass here would just resize the same already-sized columns.

    return retval;
}

void ExecuteSqlFrame::splitScreen()
{
    if (!splitter_window_1->IsSplit()) // split screen if needed
    {
        splitter_window_1->SplitHorizontally(styled_text_ctrl_sql, notebook_1, sashPositionM);
        ::wxYield();
    }
}

void ExecuteSqlFrame::OnMenuTransactionIsolationLevel(wxCommandEvent& event)
{
    if (event.GetId() == Cmds::Query_TransactionConcurrency)
        transactionIsolationLevelM = fr::TransactionIsolationLevel::Concurrency;
    else if (event.GetId() == Cmds::Query_TransactionConsistency)
        transactionIsolationLevelM = fr::TransactionIsolationLevel::Consistency;
    else if (event.GetId() == Cmds::Query_TransactionReadCommitted)
        transactionIsolationLevelM = fr::TransactionIsolationLevel::ReadCommitted;
    else if (event.GetId() == Cmds::Query_TransactionReadConsistency)
        transactionIsolationLevelM = fr::TransactionIsolationLevel::ReadConsistency;
    else if (event.GetId() == Cmds::Query_TransactionReadDirty)
        transactionIsolationLevelM = fr::TransactionIsolationLevel::ReadDirty;

    wxCHECK_RET(!isTransactionStarted(),
        "Can't change transaction isolation level while started");
    transactionM = nullptr;
}

void ExecuteSqlFrame::OnMenuUpdateTransactionIsolationLevel(
    wxUpdateUIEvent& event)
{
    event.Enable(!isExecutingM && !inParseStatementsM && !isTransactionStarted());
    if (event.GetId() == Cmds::Query_TransactionConcurrency)
        event.Check(transactionIsolationLevelM == fr::TransactionIsolationLevel::Concurrency);
    else if (event.GetId() == Cmds::Query_TransactionConsistency)
        event.Check(transactionIsolationLevelM == fr::TransactionIsolationLevel::Consistency);
    else if (event.GetId() == Cmds::Query_TransactionReadCommitted)
        event.Check(transactionIsolationLevelM == fr::TransactionIsolationLevel::ReadCommitted);
    else if (event.GetId() == Cmds::Query_TransactionReadConsistency)
        event.Check(transactionIsolationLevelM == fr::TransactionIsolationLevel::ReadConsistency);
    else if (event.GetId() == Cmds::Query_TransactionReadDirty)
        event.Check(transactionIsolationLevelM == fr::TransactionIsolationLevel::ReadDirty);
}

void ExecuteSqlFrame::OnMenuTransactionLockResolution(wxCommandEvent& event)
{
    transactionLockResolutionM =
        event.IsChecked() ? fr::TransactionLockResolution::Wait : fr::TransactionLockResolution::NoWait;

    wxCHECK_RET(!isTransactionStarted(),
        "Can't change transaction lock resolution while started");
    transactionM = nullptr;
}

void ExecuteSqlFrame::OnMenuUpdateTransactionLockResolution(
    wxUpdateUIEvent& event)
{
    event.Enable(!isExecutingM && !inParseStatementsM && !isTransactionStarted());
    event.Check(transactionLockResolutionM == fr::TransactionLockResolution::Wait);
}

void ExecuteSqlFrame::OnMenuTransactionReadOnly(wxCommandEvent& event)
{
    transactionAccessModeM = event.IsChecked() ? fr::TransactionAccessMode::Read : fr::TransactionAccessMode::Write;

    wxCHECK_RET(!isTransactionStarted(),
        "Can't change transaction access mode while started");
    transactionM = nullptr;
}

void ExecuteSqlFrame::OnMenuUpdateTransactionReadOnly(wxUpdateUIEvent& event)
{
    event.Enable(!isExecutingM && !inParseStatementsM && !isTransactionStarted());
    event.Check(transactionAccessModeM == fr::TransactionAccessMode::Read);
}

void ExecuteSqlFrame::OnMenuCommit(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    // we need this because sometimes, somehow, Close() which is called in
    // commitTransaction() can destroy the object (at least, with wxGTK 2.8.8)
    // before closeWhenTransactionDoneM is checked and if the dummy memory
    // location returns false, we have a crash
    bool doClose = closeWhenTransactionDoneM;
    if (commitTransaction() && !doClose)
        setViewMode(false, vmEditor);
}

bool ExecuteSqlFrame::commitTransaction()
{
    if (grid_data && grid_data->getDataGridTable())
    {
        grid_data->getDataGridTable()->stopBackgroundFilter();
        grid_data->getDataGridTable()->stopBackgroundFetch(true);
    }
    if (!isTransactionStarted())    // check
    {
        inTransaction(false);
        return true;    // nothing to commit, but it wasn't error
    }

    closeBlobEditor(true);

    wxBusyCursor cr;
    ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);

    try
    {
        log(_("Committing transaction..."));
        sae.scroll();
        flushLogView(true);
        {
            wxStopWatch sw;
            if (grid_data)
            {
                if (DataGridTable* tb = grid_data->getDataGridTable())
                    tb->setStatement(nullptr);
                grid_data->ClearGrid();
            }
            if (statementM != 0)
            {
                statementM->close();
                statementM = nullptr;
            }
            transactionM->commit();
            log(wxString::Format(_("Transaction committed (elapsed time: %s)."),
                millisToTimeString(sw.Time()).c_str()));
        }
        statusbar_1->SetStatusText(_("Transaction committed"), 3);
        inTransaction(false);

        SubjectLocker locker(databaseM);
        // log statements, done before parsing in case parsing crashes FR
        if (menuBarM->IsChecked(Cmds::History_EnableLogging))
        {
            for (std::vector<SqlStatement>::const_iterator it =
                executedStatementsM.begin(); it != executedStatementsM.end();
                ++it)
            {
                if (!Logger::logStatement(*it, databaseM))
                    break;
            }
        }

        // parse all successfully executed statements
        for (std::vector<SqlStatement>::const_iterator it =
            executedStatementsM.begin(); it != executedStatementsM.end(); ++it)
        {
            databaseM->parseCommitedSql(*it);
        }

        // possible future version (see database.cpp file for details: ONLY IF FIRST solution is used from database.cpp)
        //for (std::vector<wxString>::const_iterator it = executedStatementsM.begin(); it != executedStatementsM.end(); ++it)
        //    databaseM->addCommitedSql(*it);
        //databaseM->parseAll();

        executedStatementsM.clear();

        // workaround for STC bug with 100% CPU load during Idle(),
        // it was supposed to be fixed in wxWidgets versions 2.5.4 and later,
        // but it looks like it is not (at least for gtk1)
        styled_text_ctrl_stats->SetWrapMode(wxSTC_WRAP_WORD);
        if (closeWhenTransactionDoneM)
        {
            sae.cancel();
            Close();
            return true;
        }
    }
    catch (const std::exception& e)
    {
        splitScreen();
        log(wxString(e.what(), *databaseM->getCharsetConverter()), ttError);
        if (!isTransactionStarted())
        {
            statementM = nullptr;
            transactionM = nullptr;
            executedStatementsM.clear();
            inTransaction(false);
        }
        return false;
    }

    int statsIdx = notebook_1->FindPage(notebook_pane_1);
    if (statsIdx != wxNOT_FOUND)
        notebook_1->SetSelection(statsIdx);

    // apparently is has to be at the end to have any effect
    setViewMode(vmEditor);
    return true;
}

void ExecuteSqlFrame::OnMenuRollback(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM)
        return;
    wxBusyCursor cr;
    // see comments for OnMenuCommit to learn why this temp. variable is needed
    bool closeIt = closeWhenTransactionDoneM;
    if (rollbackTransaction() && !closeIt)
        setViewMode(false, vmEditor);
}

void ExecuteSqlFrame::OnMenuReconnect(wxCommandEvent& WXUNUSED(event))
{
    if (isExecutingM || inParseStatementsM || !databaseM)
        return;
    if (reconnectDatabase(databaseM, this))
    {
        updateSecurityStatus();
        log(_("Database connection re-established."));
    }
}

void ExecuteSqlFrame::OnMenuUpdateReconnect(wxUpdateUIEvent& event)
{
    event.Enable(!isExecutingM && !inParseStatementsM && databaseM != nullptr);
}

bool ExecuteSqlFrame::rollbackTransaction()
{
    relationNameCacheM.clear();
    if (grid_data && grid_data->getDataGridTable())
    {
        grid_data->getDataGridTable()->stopBackgroundFilter();
        grid_data->getDataGridTable()->stopBackgroundFetch(true);
    }
    if (!isTransactionStarted())    // check
    {
        executedStatementsM.clear();
        inTransaction(false);
        return true;
    }

    closeBlobEditor(false);

    ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);

    try
    {
        log(_("Rolling back the transaction..."));
        sae.scroll();
        flushLogView(true);
        {
            wxStopWatch sw;
            if (grid_data)
            {
                if (DataGridTable* tb = grid_data->getDataGridTable())
                    tb->setStatement(nullptr);
                grid_data->ClearGrid();
            }
            if (statementM != 0)
            {
                statementM->close();
                statementM = nullptr;
            }
            transactionM->rollback();
            log(wxString::Format(_("Transaction rolled back (elapsed time: %s)."),
                millisToTimeString(sw.Time()).c_str()));
        }
        statusbar_1->SetStatusText(_("Transaction rolled back"), 3);
        inTransaction(false);
        executedStatementsM.clear();

        if (closeWhenTransactionDoneM)
        {
            sae.cancel();
            Close();
            return true;
        }
    }
    catch (const std::exception& e)
    {
        splitScreen();
        log(wxString(e.what(), *databaseM->getCharsetConverter()), ttError);
        transactionM = nullptr;
        statementM = nullptr;
        inTransaction(false);
        executedStatementsM.clear();
        return false;
    }
    catch (...)
    {
        splitScreen();
        log(_("ERROR!\nA non-IBPP C++ runtime exception occurred !"), ttError);
        transactionM = nullptr;
        statementM = nullptr;
        inTransaction(false);
        executedStatementsM.clear();
        return false;
    }

    int statsIdx = notebook_1->FindPage(notebook_pane_1);
    if (statsIdx != wxNOT_FOUND)
        notebook_1->SetSelection(statsIdx);
    setViewMode(vmEditor);
    return true;
}


void ExecuteSqlFrame::toggleBlockComment()
{
    // Get the current selection
    int start = styled_text_ctrl_sql->GetSelectionStart();
    int end = styled_text_ctrl_sql->GetSelectionEnd();

    int startLine = styled_text_ctrl_sql->LineFromPosition(start);
    int endLine = styled_text_ctrl_sql->LineFromPosition(end);

    // If the selection ends at the start of the next line, don't include that line
    if (end > start && styled_text_ctrl_sql->PositionFromLine(endLine) == end)
        endLine--;

    // Determine if we should uncomment (if first selected line starts with "--")
    bool shouldUncomment = false;
    wxString firstLine = styled_text_ctrl_sql->GetLine(startLine);
    if (firstLine.Trim(false).StartsWith("--"))
        shouldUncomment = true;

    styled_text_ctrl_sql->BeginUndoAction();

    for (int line = startLine; line <= endLine; ++line)
    {
        int lineStart = styled_text_ctrl_sql->PositionFromLine(line);
        int lineEnd = styled_text_ctrl_sql->GetLineEndPosition(line);
        wxString text = styled_text_ctrl_sql->GetTextRange(lineStart, lineEnd);

        if (shouldUncomment)
        {
            // Remove '--' if present at the beginning (ignoring leading whitespace)
            wxString trimmed = text.Trim(false);
            if (trimmed.StartsWith("--"))
            {
                int idx = text.Find("--");
                if (idx != wxNOT_FOUND)
                {
                    styled_text_ctrl_sql->SetTargetStart(lineStart + idx);
                    styled_text_ctrl_sql->SetTargetEnd(lineStart + idx + 2);
                    styled_text_ctrl_sql->ReplaceTarget("");
                }
            }
        }
        else
        {
            styled_text_ctrl_sql->InsertText(lineStart, "--");
        }
    }

    styled_text_ctrl_sql->EndUndoAction();

    // Move caret or restore selection
    if (startLine == endLine)
    {
        // Single line: move caret to the start of the next line
        int nextLine = startLine + 1;
        int lineCount = styled_text_ctrl_sql->GetLineCount();
        int newPos;
        if (nextLine < lineCount)
            newPos = styled_text_ctrl_sql->PositionFromLine(nextLine);
        else
            newPos = styled_text_ctrl_sql->GetLength();
        styled_text_ctrl_sql->SetSelection(newPos, newPos);
    }
    else
    {
        // Multi-line: keep selection over the affected block
        int maxLine = styled_text_ctrl_sql->GetLineCount() - 1;
        if (endLine > maxLine)
            endLine = maxLine;

        int newStart = styled_text_ctrl_sql->PositionFromLine(startLine);
        int newEnd = styled_text_ctrl_sql->GetLineEndPosition(endLine);
        styled_text_ctrl_sql->SetSelection(newStart, newEnd);
    }
}

void ExecuteSqlFrame::OnMenuUpdateGridInsertRow(wxUpdateUIEvent& event)
{
    DataGridTable* tb = grid_data->getDataGridTable();
    event.Enable(!isExecutingM && !inParseStatementsM
        && inTransactionM && tb && tb->canInsertRows());
}

void ExecuteSqlFrame::OnMenuUpdateGridHasData(wxUpdateUIEvent& event)
{
    event.Enable(grid_data->getDataGridTable()
        && grid_data->GetNumberRows());
}

void ExecuteSqlFrame::OnMenuUpdateGridDeleteRow(wxUpdateUIEvent& event)
{
    DataGridTable *tb = grid_data->getDataGridTable();
    if (!tb || !grid_data->GetNumberRows())
    {
        event.Enable(false);
        return;
    }

    // Issue #390: this update handler runs for every menu item every
    // time wxGrid emits a UI update (including before showing the
    // context menu). The previous implementation built a full
    // wxArrayInt of every selected row index via getSelectedGridRows()
    // and then per-row canRemoveRow() calls — with 100k+ selected
    // rows the menu took 8 seconds to appear (300k → ~115s).
    //
    // canRemoveRow(0) answers "does the underlying statement support
    // row deletion at all" in O(1) (it's a property of the SQL, not
    // the selection, and is cached after the first call). The real
    // delete handler re-validates per row before deleting, so it is
    // safe to use that cheap probe here. This also resolves the
    // #444 case where Ctrl+A previously disabled the menu item
    // because both rows AND columns were reported as selected.
    event.Enable(tb->canRemoveRow(0));
    // Issue #444: when the user does Ctrl+A or clicks the corner cell,
    // wxGrid reports both rows AND columns as selected. The previous
    // colsSelected short-circuit then disabled the delete-row button,
    // even though getSelectedGridRows correctly returns every row in
    // that case. Compute selRows first; only block when it is purely a
    // column selection (no row data identified).
    wxArrayInt selRows(getSelectedGridRows(grid_data));
    bool deletableRows = false;
    for (size_t i = 0; !deletableRows && i < selRows.GetCount(); ++i)
    {
        if (tb->canRemoveRow(selRows[i]))
            deletableRows = true;
    }

    event.Enable(deletableRows);
}

void ExecuteSqlFrame::OnGridCellChange(wxGridEvent& event)
{
    event.Skip();
    // Start timer-event (for updating the blob-value) only if
    // - the blob-dialog is created and visible AND
    // - a different col/row is selected
    if ((editBlobDlgM) && (editBlobDlgM->IsShown()) &&
        ((event.GetCol() != grid_data->GetGridCursorCol()) ||
         (event.GetRow() != grid_data->GetGridCursorRow())))
        timerBlobEditorM.Start(500, true);
}

void ExecuteSqlFrame::OnGridInvalidateAttributeCache(wxCommandEvent& event)
{
    event.Skip();
    grid_data->refreshAndInvalidateAttributes();
}

void ExecuteSqlFrame::OnGridRowCountChanged(wxCommandEvent& event)
{
    long rowsFetched = event.GetExtraLong();
    bool bgFetching = isGridBackgroundFetching();
    wxString s = formatGridFetchStatusText(rowsFetched, bgFetching);
    statusbar_1->SetStatusText(s, 1);

    if (bgFetching)
    {
        if (!bgFetchUiActiveM)
        {
            bgFetchUiActiveM = true;
            bgFetchCancelledM = false;
            if (!isExecutingM && statusbar_1)
                statusBeforeBgFetchM = statusbar_1->GetStatusText(3);
        }
        if (!isExecutingM)
        {
            if (statusbar_1)
                statusbar_1->SetStatusText(s, 3);
            if (button_status_cancel)
            {
                positionStatusBarCancelButton();
                button_status_cancel->SetLabel(_("Cancel"));
                button_status_cancel->Enable(true);
                button_status_cancel->Show();
            }
            UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
        }
    }
    else if (bgFetchUiActiveM)
    {
        bgFetchUiActiveM = false;
        bool wasCancelled = bgFetchCancelledM;
        bgFetchCancelledM = false;
        if (!isExecutingM)
        {
            if (button_status_cancel)
                button_status_cancel->Hide();
            if (statusbar_1)
            {
                if (wasCancelled)
                {
                    statusbar_1->SetStatusText(
                        wxString::Format(_("Fetch stopped (%ld row(s) loaded)"), rowsFetched), 3);
                }
                else if (inTransactionM)
                {
                    wxString il = isolationLevelToString(transactionIsolationLevelM);
                    statusbar_1->SetStatusText(
                        wxString::Format(_("Transaction started (%s)"), il.c_str()), 3);
                }
                else
                {
                    statusbar_1->SetStatusText(statusBeforeBgFetchM, 3);
                }
            }
            UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
        }
    }

    updateFilterCountLabel();

    // TODO: we could make some bool flag, so that this happens only once per execute()
    //       to fix the problem when user does the select, unsplits the window
    //       and then browses the grid, which fetches more records and unsplits again
    if (!splitter_window_1->IsSplit())    // already ok
        return;
    bool selectMaximizeGrid = false;
    config().getValue("SelectMaximizeGrid", selectMaximizeGrid);
    if (selectMaximizeGrid)
    {
        int rowsNeeded = 10;    // default
        config().getValue("MaximizeGridRowsNeeded", rowsNeeded);
        if (rowsFetched >= rowsNeeded)
        {
            //splitScreen();    // not needed atm, might be later (see TODO above)
            setViewMode(false, vmGrid);
        }
    }
}

void ExecuteSqlFrame::OnGridStatementExecuted(wxCommandEvent& event)
{
    ScrollAtEnd sae(styled_text_ctrl_stats, styled_text_ctrl_stats_history);
    log(event.GetString(), ttSql);
    if (menuBarM->IsChecked(Cmds::DataGrid_Log_changes))
    {
        SqlStatement stm(event.GetString(), databaseM);
        executedStatementsM.push_back(stm);
    }
}

void ExecuteSqlFrame::OnGridSum(wxCommandEvent& event)
{
    statusbar_1->SetStatusText(event.GetString(), 3);
}

void ExecuteSqlFrame::OnGridLabelLeftDClick(wxGridEvent& event)
{
    if (isExecutingM || inParseStatementsM)
        return;
    DataGridTable* table = grid_data->getDataGridTable();
    if (!table)
        return;

    int column = 1 + event.GetCol();
    if (column < 1 || column > table->GetNumberCols())
    {
        if (event.GetCol() == -1 && event.GetRow() >= 0)
        {
            grid_data->AutoSizeRow(event.GetRow(), false);
        }
        else if (event.GetCol() == -1 && event.GetRow() == -1)
        {
            grid_data->autofitRows();
        }
        return;
    }
    if (!statementM || !databaseM)
        return;

    SelectStatement sstm(wxString(statementM->getSql().c_str(),
        *databaseM->getCharsetConverter()));

    // rebuild SQL statement with different ORDER BY clause
    sstm.orderBy(column);

    clearLogBeforeExecution();
    execute(sstm.getStatement(), wxEmptyString);
}

void ExecuteSqlFrame::OnSplitterUnsplit(wxSplitterEvent& WXUNUSED(event))
{
    sashPositionM = splitter_window_1->GetSashPosition();
    if (splitter_window_1->GetWindow1() == styled_text_ctrl_sql)
        setViewMode(vmEditor);
    else if (splitter_window_1->GetWindow1() == notebook_1)
    {
        int dataIdx = notebook_1->FindPage(notebook_pane_2);
        if (notebook_1->GetSelection() == dataIdx)
            setViewMode(vmGrid);
        else
            setViewMode(vmLogCtrl);
    }
}

void ExecuteSqlFrame::update(Subject* subject)
{
    if (databaseM && !databaseM->isConnected())
    {
        Close();
        return;
    }

    bool fromDatabase = subject == databaseM;
    bool fromConfig = subject == &config();
    bool fromStylerManager = subject == &stylerManager();
    bool doItAnyway = !fromDatabase && !fromConfig && !fromStylerManager;

    if (fromDatabase && (transactionM != nullptr || statementM != nullptr)
        && !isTransactionStarted())
    {
        // When Database::reconnect() establishes a new attachment, any
        // transaction or open cursor from the old attachment generation is no
        // longer active. Detach stale handles while keeping unsaved SQL text
        // and already-fetched grid rows intact (issue #862).
        closeBlobEditor(false);
        if (grid_data && grid_data->getDataGridTable())
            grid_data->getDataGridTable()->setStatement(nullptr);
        statementM = nullptr;
        transactionM = nullptr;
        executedStatementsM.clear();
        inTransaction(false);
    }

    if (fromDatabase || doItAnyway)
        updateConnectionStatus();
    if (fromDatabase || fromConfig || doItAnyway)
    {
        updateEnvironmentBanner();
        populateConnectionSwitcher();
        updateStatsHistoryTabVisibility();
        updateProfilerTabVisibility();
    }
    if (fromStylerManager || doItAnyway)
        setupStyles();
}

//! closes window if database is removed (unregistered)
void ExecuteSqlFrame::subjectRemoved(Subject* subject)
{
    if (subject == databaseM)
    {
        // databasePtrM keeps the database until the frame is destroyed, it
        // must not be deleted while it notifies its observers
        databaseM = nullptr;
        Close();
    }
}

static int CaseUnsensitiveCompare(const wxString& one, const wxString& two)
{
    // Compare using upper-cased characters so '_' (95) consistently sorts
    // after 'A'..'Z' (65..90), matching Scintilla's case-insensitive
    // autocompletion ordering while providing a strict weak ordering for
    // binary search and linear merge.
    const size_t len1 = one.length();
    const size_t len2 = two.length();
    const size_t minLen = std::min(len1, len2);
    for (size_t i = 0; i < minLen; ++i)
    {
        wxUniChar c1 = wxToupper(one[i]);
        wxUniChar c2 = wxToupper(two[i]);
        if (c1 != c2)
            return (c1 < c2) ? -1 : 1;
    }
    if (len1 < len2)
        return -1;
    if (len1 > len2)
        return 1;
    return 0;
}
//! Creates a list for autocomplete feature

//! The list consists of:
//! - sql keywords
//! - names of database objects (tables, views, etc.)
//
void ExecuteSqlFrame::setKeywords()
{
    // TODO:
    // we can also make ExecuteSqlFrame observer of YTables/YViews/... objects
    // so it can reload this list if something changes

    int odsMajor = databaseM->getODSVersion().Major();
    int odsMinor = databaseM->getODSVersion().Minor();

    wxArrayString as(SqlTokenizer::getKeywords(SqlTokenizer::kwDefaultCase,
        odsMajor, odsMinor));

    // Update syntax highlighting keywords
    styled_text_ctrl_sql->setKeywords(odsMajor, odsMinor);

    // get list od database objects' names
    std::vector<Identifier> v;
    databaseM->getIdentifiers(v);
    for (std::vector<Identifier>::const_iterator it = v.begin(); it != v.end(); ++it)
        as.Add((*it).getQuoted());
    // The list has to be sorted for autocomplete to work properly
    as.Sort(CaseUnsensitiveCompare);

    sortedKeywordsM.clear();
    sortedKeywordsM.reserve(as.GetCount());
    keywordsM.clear();                          // create final wxString from array
    keywordsM.Alloc(20480);     // preallocate 20kB
    for (size_t i = 0; i < as.GetCount(); ++i)  // separate words with spaces
    {
        const wxString& word = as.Item(i);
        if (word.IsEmpty())
            continue;
        if (!sortedKeywordsM.empty()
            && CaseUnsensitiveCompare(sortedKeywordsM.back(), word) == 0)
        {
            continue;
        }
        if (!keywordsM.IsEmpty())
            keywordsM += " ";
        keywordsM += word;
        sortedKeywordsM.push_back(word);
    }
}

//! logs all activity to text control
// this is made a separate function, so we can change the control to any other
// or we can also log to some .txt file, etc.
void ExecuteSqlFrame::log(wxString s, TextType type)
{
    StatsStyle style = StatsStyle::Default;
    if (type == ttError)
        style = StatsStyle::Error;
    else if (type == ttSql)
        style = StatsStyle::Sql;

    int foldDepth = statementStatsBlockOpenM ? 1 : 0;
    wxString normalized = s;
    normalized.Replace("\r\n", "\n");
    normalized.Replace("\r", "\n");
    if (normalized.EndsWith("\n"))
        normalized.RemoveLast();

    wxArrayString lines = wxSplit(normalized, '\n', '\0');
    if (lines.empty())
        lines.Add(wxEmptyString);

    for (const wxString& line : lines)
    {
        wxString prefixed = (foldDepth > 0 && !line.empty()) ? ("  " + line) : line;
        forEachStatsCtrl([&](StatsOutputCtrl* ctrl) {
            ctrl->appendStandaloneLine(prefixed, style, foldDepth);
        });
    }
    if (statementStatsBlockOpenM && styled_text_ctrl_stats_history
        && sessionStatsRunCounterM > 0)
    {
        statsHistoryIndexM.updateRunEndLine(
            sessionStatsRunCounterM,
            styled_text_ctrl_stats_history->getLastContentLine());
    }
}

//! Synchronously repaints the log and plan views (issue #747).
//! Call this after logging and before a blocking database call (prepare,
//! execute, commit, ...) so the "Statement prepared" text and the plan are
//! visible first instead of appearing only after the frozen UI unblocks.
//! Unlike Yield(), Update() only processes pending paint events for the
//! window itself, so it cannot re-enter event handlers or destroy this frame.
void ExecuteSqlFrame::flushLogView(bool force)
{
    const bool effectiveForce = force || (currentRunStatementTotalM <= 1);
    const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    if (!logFlushThrottlerM.shouldFlush(nowMs, effectiveForce))
        return;

    if (styled_text_ctrl_stats && styled_text_ctrl_stats->IsShownOnScreen())
    {
        styled_text_ctrl_stats->Refresh();
        styled_text_ctrl_stats->Update();
    }
    if (styled_text_ctrl_stats_history
        && styled_text_ctrl_stats_history->IsShownOnScreen())
    {
        styled_text_ctrl_stats_history->Refresh();
        styled_text_ctrl_stats_history->Update();
    }
    if (tree_query_plan && tree_query_plan->IsShownOnScreen())
    {
        tree_query_plan->Refresh();
        tree_query_plan->Update();
    }
}

const wxString ExecuteSqlFrame::getName() const
{
    return "ExecuteSqlFrame";
}

const wxString ExecuteSqlFrame::getStorageName() const
{
    // the hidden frame of a tab has no position and size worth keeping
    return embeddedM ? wxString() : getName();
}

void ExecuteSqlFrame::SetTitle(const wxString& title)
{
    BaseFrame::SetTitle(title);
    if (!embeddedShownM)
        return;
    SqlEditorHost* host = SqlEditorHost::get();
    if (!host)
        return;

    wxString label(title);
    if (label.length() > 40)
        label = label.Left(37) + "...";
    wxString tooltip(title);
    if (databaseM)
    {
        label = databaseM->getName_() + ": " + label;
        tooltip = databaseM->getName_() + ": " + tooltip;
        if (config().get("ShowEnvironmentInTabs", true))
        {
            tooltip = addEnvironmentToToolTip(
                databaseM->getEnvironmentProfile(), tooltip);
        }
    }
    host->setSqlEditorTitle(panel_contents, label, tooltip);
}

void ExecuteSqlFrame::Raise()
{
    if (embeddedShownM)
    {
        if (SqlEditorHost* host = SqlEditorHost::get())
        {
            host->selectSqlEditor(panel_contents);
            wxTheApp->GetTopWindow()->Raise();
            return;
        }
    }
    BaseFrame::Raise();
}

void ExecuteSqlFrame::activateEmbedded()
{
    // check for changes of the file by other programs, as on activation
    wxActivateEvent event(wxEVT_ACTIVATE, true, GetId());
    event.SetEventObject(this);
    GetEventHandler()->ProcessEventLocally(event);
}

void ExecuteSqlFrame::OnMenuMoveToWindow(wxCommandEvent& WXUNUSED(event))
{
    // not while the menu of the menu bar that moves is still handled
    wxWeakRef<ExecuteSqlFrame> self(this);
    CallAfter([self]()
        {
            if (!self || self->isDestroyed())
                return;
            if (self->embeddedM)
                self->moveToSeparateWindow();
            else
                self->moveToMainWindow();
        });
}

void ExecuteSqlFrame::OnMenuResetWindowLayout(wxCommandEvent& WXUNUSED(event))
{
    if (SqlEditorHost* host = SqlEditorHost::get())
        host->resetWindowLayout();
}

void ExecuteSqlFrame::moveToSeparateWindow()
{
    SqlEditorHost* host = SqlEditorHost::get();
    if (!embeddedShownM || !host)
        return;
    // zoom and sash position are read again when the window is shown
    doWriteConfigSettings(getName());
    host->removeSqlEditor(this, panel_contents);
    panel_contents->Reparent(this);
    // the notebook hides a page that it removes
    panel_contents->Show();
    embeddedShownM = false;
    embeddedM = false;
    SetMenuBar(menuBarM);
    menuBarM->SetLabel(Cmds::View_MoveToWindow, _("Move to &main window"));
    Show();
    SendSizeEvent();
    updateFrameTitle();
    Raise();
    styled_text_ctrl_sql->SetFocus();
}

void ExecuteSqlFrame::moveToMainWindow()
{
    if (embeddedM || !canMoveToTabM || !SqlEditorHost::get())
        return;
    // position and size of the window, zoom and sash position
    writeConfigSettings();
    Hide();
    // the main window shows the menu bar while the tab has the focus
    SetMenuBar(nullptr);
    menuBarM->SetLabel(Cmds::View_MoveToWindow, _("Move to separate &window"));
    embeddedM = true;
    Show();
    styled_text_ctrl_sql->SetFocus();
}

bool ExecuteSqlFrame::Destroy()
{
    if (embeddedShownM)
    {
        // zoom and sash position, as getStorageName() is empty
        doWriteConfigSettings(getName());
        if (SqlEditorHost* host = SqlEditorHost::get())
            host->removeSqlEditor(this, panel_contents);
        if (panel_contents->GetParent() != this)
            panel_contents->Reparent(this);
        embeddedShownM = false;
    }
    return BaseFrame::Destroy();
}

ExecuteSqlFrame::~ExecuteSqlFrame()
{
    // the menu bar of a tab belongs to no frame while the tree has the focus
    if (embeddedM && menuBarM && !menuBarM->GetFrame())
        delete menuBarM;
}

void ExecuteSqlFrame::doReadConfigSettings(const wxString& prefix)
{
    BaseFrame::doReadConfigSettings(prefix);
    int zoom;
    if (config().getValue(prefix + Config::pathSeparator + "zoom", zoom))
        styled_text_ctrl_sql->SetZoom(zoom);
    config().getValue(prefix + Config::pathSeparator + "sashPosition", sashPositionM);
}

void ExecuteSqlFrame::doWriteConfigSettings(const wxString& prefix) const
{
    BaseFrame::doWriteConfigSettings(prefix);
    config().setValue(prefix + Config::pathSeparator + "zoom",
        styled_text_ctrl_sql->GetZoom());

    int sashPos = sashPositionM;
    if (splitter_window_1->IsSplit())
        sashPos = splitter_window_1->GetSashPosition();
    config().setValue(prefix + Config::pathSeparator + "sashPosition", sashPos);
}

const wxRect ExecuteSqlFrame::getDefaultRect() const
{
    return wxRect(-1, -1, 528, 486);
}

void ExecuteSqlFrame::OnHighlightDebounceTimer(wxTimerEvent& WXUNUSED(event))
{
    if (!highlightWordText || loadingM || !styled_text_ctrl_sql)
        return;
    if (inHighlightUpdateM)
        return;

    struct ReentrancyGuard {
        bool& flagM;
        explicit ReentrancyGuard(bool& flag) : flagM(flag) { flagM = true; }
        ~ReentrancyGuard() { flagM = false; }
    };
    ReentrancyGuard guard(inHighlightUpdateM);

    highlightOccurrences(pendingHighlightWordM);
}

void ExecuteSqlFrame::highlightOccurrences(const wxString& word)
{
    if (word.find_first_not_of(wxT(" \t\r\n")) == wxString::npos)
    {
        styled_text_ctrl_sql->clearHighlights();
        return;
    }

    const int wordByteLen = static_cast<int>(word.ToUTF8().length());
    if (wordByteLen <= 0)
    {
        styled_text_ctrl_sql->clearHighlights();
        return;
    }

    const HighlightLineWindow win = computeHighlightLineWindow(
        styled_text_ctrl_sql->GetFirstVisibleLine(),
        styled_text_ctrl_sql->LinesOnScreen(),
        styled_text_ctrl_sql->GetLineCount());
    const int scanStart = styled_text_ctrl_sql->PositionFromLine(win.firstLine);
    const int scanEnd = styled_text_ctrl_sql->GetLineEndPosition(win.lastLine);
    const int textLen = styled_text_ctrl_sql->GetTextLength();

    wxWindowUpdateLocker noUpdates(styled_text_ctrl_sql);
    styled_text_ctrl_sql->clearHighlights();

    constexpr int kMaxHighlights = 500;
    const int flags = (highlightWordTextMatchCase ? wxSTC_FIND_MATCHCASE : 0);
    int pos = scanStart;
    int occurrenceCount = 0;

    while (pos < scanEnd && occurrenceCount < kMaxHighlights)
    {
        int start = styled_text_ctrl_sql->FindText(pos, scanEnd, word, flags);
        if (start == wxSTC_INVALID_POSITION)
            break;
        int end = start + wordByteLen;
        if (end <= start) // safety: prevent infinite loop
            break;
        styled_text_ctrl_sql->highlightText(start, end);
        pos = end;
        occurrenceCount++;
    }

    // If only one match appeared in the visible window on a moderately sized
    // script, check whether another match exists elsewhere in the document
    // before clearing the single highlight.
    bool hasMultiple = (occurrenceCount >= 2);
    if (occurrenceCount == 1 && textLen <= 256 * 1024)
    {
        if (scanStart > 0
            && styled_text_ctrl_sql->FindText(0, scanStart, word, flags) != wxSTC_INVALID_POSITION)
        {
            hasMultiple = true;
        }
        else if (scanEnd < textLen
            && styled_text_ctrl_sql->FindText(scanEnd, textLen, word, flags) != wxSTC_INVALID_POSITION)
        {
            hasMultiple = true;
        }
    }

    if (!hasMultiple)
        styled_text_ctrl_sql->clearHighlights();

    lastHighlightedWordM = word;
    lastHighlightRangeStartM = scanStart;
    lastHighlightRangeEndM = scanEnd;
}

bool ExecuteSqlFrame::Show(bool show)
{
    if (embeddedM)
    {
        SqlEditorHost* host = SqlEditorHost::get();
        if (!show || !host)
            return false;
        if (!embeddedShownM)
        {
            embeddedShownM = true;
            // zoom and sash position, but not the size of the hidden frame
            doReadConfigSettings(getName());
            host->addSqlEditor(this, panel_contents);
            updateTabEnvironment();
        }
        host->selectSqlEditor(panel_contents);
        focusSqlEditorLater();
        return true;
    }

    bool retval = BaseFrame::Show(show);
    // bug reported 2008-08-19 by Valdir Marcos: status bar position wrong
    // when ExecuteSqlFrame is created in maximized state
    if (IsMaximized())
        SendSizeEvent();
    if (show)
        focusSqlEditorLater();
    return retval;
}

void ExecuteSqlFrame::focusSqlEditorLater()
{
    // A new editor gets the keyboard, not the tree or the editor that opened
    // it (#883). Do it later: the command that showed the editor, like a
    // double click in the tree, can still move the focus after it.
    wxWeakRef<ExecuteSqlFrame> self(this);
    CallAfter([self]()
        {
            if (!self || self->isDestroyed())
                return;
            // keep it where it is in the editor, like the grid of
            // statements that were executed right away
            wxWindow* focus = FindFocus();
            if (focus && self->panel_contents->IsDescendant(focus))
                return;
            self->styled_text_ctrl_sql->SetFocus();
        });
}

void ExecuteSqlFrame::setViewMode(ViewMode mode)
{
    setViewMode(splitter_window_1->IsSplit(), mode);
}

void ExecuteSqlFrame::setViewMode(bool splitView, ViewMode mode)
{
    wxCHECK_RET(mode == vmEditor || mode == vmLogCtrl || mode == vmGrid,
        "Try to set invalid view mode");
    viewModeM = mode;

    // select notebook pane first (could still be invisible)
    if (mode == vmLogCtrl)
    {
        int curSel = notebook_1->GetSelection();
        int histIdx = notebook_pane_stats_history
            ? notebook_1->FindPage(notebook_pane_stats_history) : wxNOT_FOUND;
        int statsIdx = notebook_1->FindPage(notebook_pane_1);
        if (curSel != histIdx && statsIdx != wxNOT_FOUND)
            notebook_1->SetSelection(statsIdx);
    }
    else if (mode == vmGrid)
    {
        int dataIdx = notebook_1->FindPage(notebook_pane_2);
        if (dataIdx != wxNOT_FOUND)
            notebook_1->SetSelection(dataIdx);
    }

    // split if necessary
    if (splitView && !splitter_window_1->IsSplit())
    {
        styled_text_ctrl_sql->Show();
        notebook_1->Show();
        splitter_window_1->SplitHorizontally(styled_text_ctrl_sql,
            notebook_1, sashPositionM);
    }

    // unsplit or switch panes if necessary
    if (!splitView)
    {
        if (splitter_window_1->IsSplit())
            sashPositionM = splitter_window_1->GetSashPosition();

        if (mode == vmEditor)
        {
            if (splitter_window_1->IsSplit())
                splitter_window_1->Unsplit(notebook_1);
            else if (splitter_window_1->GetWindow1() == notebook_1)
            {
                splitter_window_1->ReplaceWindow(notebook_1,
                    styled_text_ctrl_sql);
            }
            styled_text_ctrl_sql->Show();
            notebook_1->Hide();
        }
        else
        {
            if (splitter_window_1->IsSplit())
                splitter_window_1->Unsplit(styled_text_ctrl_sql);
            else if (splitter_window_1->GetWindow1() == styled_text_ctrl_sql)
            {
                splitter_window_1->ReplaceWindow(styled_text_ctrl_sql,
                    notebook_1);
            }
            notebook_1->Show();
            styled_text_ctrl_sql->Hide();
        }
    }

    if (mode == vmEditor)
        styled_text_ctrl_sql->SetFocus();
    else if (mode == vmLogCtrl)
    {
        if (StatsOutputCtrl* sc = getActiveStatsCtrl())
            sc->SetFocus();
    }
    else if (mode == vmGrid)
    {
        if (notebook_pane_2 && notebook_pane_2->GetSizer())
            notebook_pane_2->Layout();
        grid_data->SetFocus();
        grid_data->AdjustScrollbars();
        grid_data->ForceRefresh();
    }
}

void ExecuteSqlFrame::updateViewMode()
{
    doUpdateFocusedControlM = false;

    wxWindow* focused = FindFocus();
    if (focused == styled_text_ctrl_sql)
        viewModeM = vmEditor;
    else if (focused == styled_text_ctrl_stats
        || focused == styled_text_ctrl_stats_history)
    {
        viewModeM = vmLogCtrl;
    }
    else if (focused == grid_data || grid_data->IsCellEditControlEnabled()
        || focused == grid_data->GetGridWindow()
        || focused == grid_data->GetGridColLabelWindow()
        || focused == grid_data->GetGridRowLabelWindow()
        || focused == grid_data->GetGridCornerLabelWindow())
    {
        viewModeM = vmGrid;
    }
}

void ExecuteSqlFrame::updateFrameTitle()
{
    if (filenameM.IsOk())
    {
        wxString title(filenameM.GetFullName());
        if (styled_text_ctrl_sql->GetModify())
            title += "*";
        SetTitle(title);
        return;
    }

    const wxString text(styled_text_ctrl_sql->GetText());
    if (text.empty())
    {
        SetTitle(_("Execute SQL Statements"));
        return;
    }

    static const wxString Marker = wxString("@FR-TITLE@");
    static const size_t MarkerLen = Marker.Length();

    size_t p = text.find(Marker);
    if (p != wxString::npos && text.Length() > p + MarkerLen)
    {
        const size_t start = p + MarkerLen;
        const size_t endComment = text.find("*/", start);
        const size_t endLine = text.find_first_of("\n\r", start);
        const size_t q = (endComment < endLine) ? endComment : endLine;

        wxString customTitle = (q != wxString::npos)
            ? text.substr(start, q - start)
            : text.substr(start);
        customTitle.Trim(true).Trim(false);
        if (!customTitle.empty())
        {
            SetTitle(customTitle);
            return;
        }
    }

    SqlTokenizer tk(text);
    const SqlTokenType lookfor[] = {
        kwALTER, kwCREATE, kwDECLARE, kwDROP, kwEXECUTE, kwINSERT,
        kwRECREATE, kwREVOKE, kwGRANT, kwSELECT, kwUPDATE, kwDELETE,
        tkIDENTIFIER
    };
    const wxString namesShort[] = {
        "alt", "cre", "dclr", "drop", "exec",
        "ins", "recr", "rvk", "grnt", "sel",
        "upd", "del"
    };
    const wxString namesVeryShort[] = {
        "a", "c", "decl", "drop", "x",
        "i", "recr", "rev", "grnt", "s",
        "u", "del"
    };
    const wxString* names = 0;
    int setting = config().get("sqlEditorWindowKeywords", 1);
    if (setting == 1)
        names = &namesShort[0];
    else if (setting == 2)
        names = &namesVeryShort[0];

    int cnt = 0;
    wxString title;
    do
    {
        SqlTokenType stt = tk.getCurrentToken();
        for (unsigned int i=0; i<sizeof(lookfor)/sizeof(SqlTokenType); i++)
        {
            if (lookfor[i] == stt)
            {
                if (setting == 3)   // entire statement till end of line
                {
                    p = tk.getCurrentTokenPosition();
                    size_t q = text.find_first_of("\n\r;", p);
                    if (q == wxString::npos)
                        title = text.substr(p);
                    else
                        title = text.substr(p, q-p);
                    cnt = 10;   // flag to exit outer do..while loop
                    break;
                }
                if (cnt == 1)
                    title += " ";
                if (stt == tkIDENTIFIER || setting == 0)
                    title += tk.getCurrentTokenString();
                else
                    title += names[i];
                if (stt == kwSELECT)    // special case, find table name
                    while (tk.getCurrentToken() != kwFROM)
                        if (!tk.jumpToken(true))
                            break;
                if (stt == kwGRANT || stt == kwREVOKE)   // find grantee
                    while (tk.getCurrentToken() != kwON)
                        if (!tk.jumpToken(true))
                            break;
                if (++cnt == 2) // use 2 tokens for title
                    break;
            }
        }
    }
    while (cnt < 2 && tk.jumpToken(true /* skip parenthesis */));
    SetTitle(title);
}

void ExecuteSqlFrame::OnBlobEditorUpdate(wxTimerEvent& WXUNUSED(event))
{
    updateBlobEditor();
}

//! also used to drop constraints
class DropColumnHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    DropColumnHandler() {}
    bool handleURI(URI& uri);
private:
    static const DropColumnHandler handlerInstance;
};

const DropColumnHandler DropColumnHandler::handlerInstance;

bool DropColumnHandler::handleURI(URI& uri)
{
    if (uri.action != "drop_field" && uri.action != "drop_constraint")
        return false;

    MetadataItem* c = extractMetadataItemFromURI<MetadataItem>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!c || !w)
        return true;

    Table *t = 0;
    if (uri.action == "drop_field")
    {
        if (Column *cp = dynamic_cast<Column *>(c))
            t = cp->getTable();
    }
    else
    {
        if (Constraint *cs = dynamic_cast<Constraint *>(c))
            t = cs->getTable();
    }
    if (!t)
        return true;

    wxString sql = "ALTER TABLE " + t->getQuotedName() + " DROP ";
    if (uri.action == "drop_constraint")
        sql += "CONSTRAINT ";
    sql += c->getQuotedName();

    wxString msg(wxString::Format(
        _("Are you sure you wish to drop the %s %s?"),
        c->getTypeName().Lower().c_str(),
        c->getName_().c_str()));
    if (wxOK != showQuestionDialog(w, msg,
        _("Once you drop the object it is permanently removed from database."),
        AdvancedMessageDialogButtonsOkCancel(_("&Drop")),
        config(), "DIALOG_ConfirmDrop", _("Always drop without asking")))
    {
        return true;
    }
    execSql(w, _("Dropping field"), c->getDatabase(), sql, true);
    return true;
}

//! drop multiple columns
class DropColumnsHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    DropColumnsHandler() {}
    bool handleURI(URI& uri);
private:
    static const DropColumnsHandler handlerInstance;
};

const DropColumnsHandler DropColumnsHandler::handlerInstance;

bool DropColumnsHandler::handleURI(URI& uri)
{
    if (uri.action != "drop_fields")
        return false;

    Table* t = extractMetadataItemFromURI<Table>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!t || !w)
        return true;

    // get list of columns
    wxString sql;
    std::vector<wxString> list;
    if (selectRelationColumnsIntoVector(t, w, list))
    {
        for (std::vector<wxString>::iterator it = list.begin();
            it != list.end(); ++it)
        {
            Identifier temp(*it);
            sql += "ALTER TABLE " + t->getQuotedName() + " DROP "
                + temp.getQuoted() + ";\n";
        }
        execSql(w, _("Dropping fields"), t->getDatabase(), sql, true);
    }
    return true;
}

//! drop any metadata item
class DropObjectHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    DropObjectHandler() {}
    bool handleURI(URI& uri);
private:
    static const DropObjectHandler handlerInstance;
};

const DropObjectHandler DropObjectHandler::handlerInstance;

bool DropObjectHandler::handleURI(URI& uri)
{
    if (uri.action != "drop_object")
        return false;

    MetadataItem* m = extractMetadataItemFromURI<MetadataItem>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!m || !w)
        return true;

    wxString msg(wxString::Format(
        _("Are you sure you wish to drop the %s %s?"),
        m->getTypeName().Lower().c_str(),
        m->getName_().c_str()));
    if (wxOK != showQuestionDialog(w, msg,
        _("Once you drop the object it is permanently removed from database."),
        AdvancedMessageDialogButtonsOkCancel(_("&Drop")),
        config(), "DIALOG_ConfirmDrop", _("Always drop without asking")))
    {
        return true;
    }
    execSql(w, _("DROP"), m->getDatabase(), m->getDropSqlStatement(), true);
    return true;
}

//! show DDL in SQL editor
class EditDDLHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditDDLHandler() {}
    bool handleURI(URI& uri);
private:
    static const EditDDLHandler handlerInstance;
};

const EditDDLHandler EditDDLHandler::handlerInstance;

bool EditDDLHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_ddl")
        return false;

    MetadataItem* m = extractMetadataItemFromURI<MetadataItem>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!m || !w)
        return true;

    // use a single read-only transaction for metadata loading
    DatabasePtr db = m->getDatabase();
    MetadataLoaderTransaction tr(db->getMetadataLoader());

    ProgressDialog pd(w, _("Extracting DDL Definitions"), 2);
    pd.doShow();
    CreateDDLVisitor cdv(&pd);
    m->acceptVisitor(&cdv);
    if (pd.isCanceled())
        return true;

    ExecuteSqlFrame* eff = new ExecuteSqlFrame(wxTheApp->GetTopWindow(), -1,
        "DDL", db);
    eff->setSql(cdv.getSql());
    // ProgressDialog needs to be hidden before ExecuteSqlFrame is shown,
    // otherwise the HTML frame will be raised over the ExecuteSqlFrame
    // when original Z-order is restored after pd has been destroyed
    pd.doHide();
    eff->Show();
    return true;
}

class EditProcedureHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditProcedureHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditProcedureHandler handlerInstance;
};

const EditProcedureHandler EditProcedureHandler::handlerInstance;

bool EditProcedureHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_procedure")
        return false;

    Procedure* p = extractMetadataItemFromURI<Procedure>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!p || !w)
        return true;

    CreateDDLVisitor cdv;
    p->acceptVisitor(&cdv);
    showSql(w->GetParent(), _("Editing stored procedure"), p->getDatabase(),
        cdv.getSuffixSql());
    return true;
}

class EditFunctionHandler : public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditFunctionHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditFunctionHandler handlerInstance;
};

const EditFunctionHandler EditFunctionHandler::handlerInstance;

bool EditFunctionHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_function")
        return false;

    FunctionSQL* f = extractMetadataItemFromURI<FunctionSQL>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!f || !w)
        return true;

    CreateDDLVisitor cdv;
    f->acceptVisitor(&cdv);
    showSql(w->GetParent(), _("Editing stored function"), f->getDatabase(),
        cdv.getSuffixSql());
    return true;
}

class AlterViewHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    AlterViewHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const AlterViewHandler handlerInstance;
};

const AlterViewHandler AlterViewHandler::handlerInstance;

bool AlterViewHandler::handleURI(URI& uri)
{
    if (uri.action != "alter_relation"
        && uri.action != "alter_field")
    {
        return false;
    }

    Relation* r;
    wxString column;
    if (uri.action == "alter_relation")
        r = extractMetadataItemFromURI<Relation>(uri);
    else
    {
        Column* c = extractMetadataItemFromURI<Column>(uri);
        r = c->getTable();
        column = c->getName_();
    }
    wxWindow* w = getParentWindow(uri);
    if (!r || !w)
        return true;

    showSql(w->GetParent(), _("Altering dependent objects"), r->getDatabase(),
        r->getRebuildSql(column));
    return true;
}

class EditTriggerHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditTriggerHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditTriggerHandler handlerInstance;
};

const EditTriggerHandler EditTriggerHandler::handlerInstance;

bool EditTriggerHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_trigger")
        return false;

    Trigger* t = extractMetadataItemFromURI<Trigger>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!t || !w)
        return true;

    showSql(w->GetParent(), _("Editing trigger"), t->getDatabase(),
        t->getAlterSql());
    return true;
}

class EditGeneratorValueHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditGeneratorValueHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditGeneratorValueHandler handlerInstance;
};

const EditGeneratorValueHandler EditGeneratorValueHandler::handlerInstance;

bool EditGeneratorValueHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_generator_value")
        return false;

    Generator* g = extractMetadataItemFromURI<Generator>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!g || !w)
        return true;

    g->invalidate();
    int64_t oldvalue = g->getValue();
    DatabasePtr db = g->getDatabase();

    wxString value = wxGetTextFromUser(_("Changing sequence value"),
        _("Enter new value"),
#ifndef wxLongLong
    // MH: I have no idea if this works on all systems... but it should be better
    // MB: we'll use wxLongLong wherever it is available
        wxLongLong(oldvalue).ToString(), w);
#else
        wxString::Format("%d"), oldvalue), w);
#endif

    if (value != "")
    {
        wxString sql = "ALTER SEQUENCE " + g->getQuotedName()
            + " RESTART WITH " + value + ";";
        execSql(w, sql, db, sql, true);
    }
    return true;
}

class EditExceptionHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditExceptionHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditExceptionHandler handlerInstance;
};

const EditExceptionHandler EditExceptionHandler::handlerInstance;

bool EditExceptionHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_exception")
        return false;

    Exception* e = extractMetadataItemFromURI<Exception>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!e || !w)
        return true;

    showSql(w->GetParent(), _("Editing exception"), e->getDatabase(),
        e->getAlterSql());
    return true;
}

class IndexActionHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    IndexActionHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const IndexActionHandler handlerInstance;
};

const IndexActionHandler IndexActionHandler::handlerInstance;

bool IndexActionHandler::handleURI(URI& uri)
{
    if (uri.action != "index_action")
        return false;

    Index* i = extractMetadataItemFromURI<Index>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!i || !w)
        return true;

    wxString sql;
    wxString type = uri.getParam("type");        // type of operation
    if (type == "DROP")
    {
        wxString msg(wxString::Format(
            _("Are you sure you wish to drop the index %s?"),
            i->getName_().c_str()));
        if (wxOK != showQuestionDialog(w, msg,
            _("Once you drop the object it is permanently removed from database."),
            AdvancedMessageDialogButtonsOkCancel(_("&Drop")),
            config(), "DIALOG_ConfirmDrop", _("Always drop without asking")))
        {
            return true;
        }
        sql = "DROP INDEX " + i->getQuotedName();
    }
    else if (type == "RECOMPUTE")
        sql = "SET STATISTICS INDEX " + i->getQuotedName();
    else if (type == "TOGGLE_ACTIVE")
        sql = "ALTER INDEX " + i->getQuotedName() + (i->isActive() ? " INACTIVE" : " ACTIVE");

    execSql(w, wxEmptyString, i->getDatabase(), sql, true);
    return true;
}

class ActivateTriggersHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    ActivateTriggersHandler() {};
    bool handleURI(URI& uri);
private:
    static const ActivateTriggersHandler handlerInstance;
};

const ActivateTriggersHandler ActivateTriggersHandler::handlerInstance;

bool ActivateTriggersHandler::handleURI(URI& uri)
{
    if (uri.action != "activate_triggers"
        && uri.action != "deactivate_triggers")
    {
        return false;
    }

    MetadataItem* mi = extractMetadataItemFromURI<MetadataItem>(uri);
    Relation* r = dynamic_cast<Relation*>(mi);
    Database* d = dynamic_cast<Database*>(mi);
    wxWindow* w = getParentWindow(uri);
    if ((!r && !d) || !w)
        return true;

    std::vector<Trigger*> list;
    if (r)
    {
        r->getTriggers(list, Trigger::afterIUD);
        r->getTriggers(list, Trigger::beforeIUD);
    }
    else
        d->getDatabaseTriggers(list);
    // don't show empty SQL editor if no triggers found
    if (list.empty())
        return true;

    wxString sql;
    for (std::vector<Trigger*>::iterator it = list.begin(); it != list.end();
        ++it)
    {
        sql += "ALTER TRIGGER " + (*it)->getQuotedName() + " ";
        if (uri.action == "deactivate_triggers")
            sql += "IN";
        sql += "ACTIVE;\n";
    }

    execSql(w, wxEmptyString, mi->getDatabase(), sql, true);
    return true;
}

class ActivateTriggerHandler: public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    ActivateTriggerHandler() {}
    bool handleURI(URI& uri);
private:
    static const ActivateTriggerHandler handlerInstance;
};

const ActivateTriggerHandler ActivateTriggerHandler::handlerInstance;

bool ActivateTriggerHandler::handleURI(URI& uri)
{
    if (uri.action != "activate_trigger" && uri.action != "deactivate_trigger")
        return false;

    Trigger* t = extractMetadataItemFromURI<Trigger>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!t || !w)
        return true;

    wxString sql = "ALTER TRIGGER " + t->getQuotedName() + " ";
    if (uri.action == "deactivate_trigger")
        sql += "IN";
    sql += "ACTIVE;\n";

    execSql(w, wxEmptyString, t->getDatabase(), sql, true);
    return true;
}

class EditPackageHeaderHandler : public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditPackageHeaderHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditPackageHeaderHandler handlerInstance;
};

const EditPackageHeaderHandler EditPackageHeaderHandler::handlerInstance;

bool EditPackageHeaderHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_package_header")
        return false;

    Package* p = extractMetadataItemFromURI<Package>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!p || !w)
        return true;

    CreateDDLVisitor cdv;
    p->acceptVisitor(&cdv);
    showSql(w->GetParent(), _("Editing Package Header"), p->getDatabase(),
        p->getAlterHeader());
    return true;
}

class EditPackageBodyHandler : public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditPackageBodyHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditPackageBodyHandler handlerInstance;
};

const EditPackageBodyHandler EditPackageBodyHandler::handlerInstance;

bool EditPackageBodyHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_package_body")
        return false;

    Package* p = extractMetadataItemFromURI<Package>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!p || !w)
        return true;

    CreateDDLVisitor cdv;
    p->acceptVisitor(&cdv);
    showSql(w->GetParent(), _("Editing Package Body"), p->getDatabase(),
        p->getAlterBody());
    return true;
}


class EditCollationHandler : public URIHandler,
    private MetadataItemURIHandlerHelper, private GUIURIHandlerHelper
{
public:
    EditCollationHandler() {}
    bool handleURI(URI& uri);
private:
    // singleton; registers itself on creation.
    static const EditCollationHandler handlerInstance;
};

const EditCollationHandler EditCollationHandler::handlerInstance;

bool EditCollationHandler::handleURI(URI& uri)
{
    if (uri.action != "edit_collation")
        return false;

    Collation* c = extractMetadataItemFromURI<Collation>(uri);
    wxWindow* w = getParentWindow(uri);
    if (!c || !w)
        return true;

    CreateDDLVisitor cdv;
    c->acceptVisitor(&cdv);
    showSql(w->GetParent(), _("Editing Collation"), c->getDatabase(),
        c->getAlterSql());
    return true;
}

namespace {
inline wxString trimmed(wxString s)
{
    s.Trim(true);
    s.Trim(false);
    return s;
}

struct PlanNode
{
    wxString label;
    wxString detail;
    bool isNaturalScan = false;
    bool isIndexScan = false;
    bool isJoinOrSort = false;
    std::vector<PlanNode> children;
};

PlanNode parsePlanText(const wxString& rawPlan)
{
    PlanNode root;
    root.label = _("Query Execution Plan");

    wxString plan = trimmed(rawPlan);
    if (plan.StartsWith("PLAN "))
    {
        plan = plan.Mid(5);
        plan = trimmed(plan);
    }
    else if (plan.StartsWith("plan "))
    {
        plan = plan.Mid(5);
        plan = trimmed(plan);
    }

    auto parseTokens = [](auto& self, const wxString& text) -> std::vector<PlanNode> {
        std::vector<PlanNode> nodes;
        wxString s = trimmed(text);
        if (s.IsEmpty())
            return nodes;

        if (s.StartsWith("(") && s.EndsWith(")"))
        {
            int depth = 0;
            bool entireWrapped = true;
            for (size_t i = 0; i < s.length() - 1; ++i)
            {
                if (s[i] == '(') depth++;
                else if (s[i] == ')') depth--;
                if (depth == 0 && i > 0)
                {
                    entireWrapped = false;
                    break;
                }
            }
            if (entireWrapped)
                s = trimmed(s.Mid(1, s.length() - 2));
        }

        std::vector<wxString> parts;
        wxString current;
        int depth = 0;
        for (size_t i = 0; i < s.length(); ++i)
        {
            wxChar ch = s[i];
            if (ch == '(') depth++;
            else if (ch == ')') depth--;

            if (ch == ',' && depth == 0)
            {
                wxString item = trimmed(current);
                if (!item.IsEmpty())
                    parts.push_back(item);
                current.Clear();
            }
            else
            {
                current += ch;
            }
        }
        wxString lastItem = trimmed(current);
        if (!lastItem.IsEmpty())
            parts.push_back(lastItem);

        for (const auto& part : parts)
        {
            PlanNode node;
            wxString p = trimmed(part);

            if (p.StartsWith("JOIN") || p.StartsWith("join"))
            {
                node.label = "JOIN (Nested Loop)";
                node.isJoinOrSort = true;
                node.children = self(self, trimmed(p.Mid(4)));
            }
            else if (p.StartsWith("MERGE") || p.StartsWith("merge"))
            {
                node.label = "MERGE (Sort Merge Join)";
                node.isJoinOrSort = true;
                node.children = self(self, trimmed(p.Mid(5)));
            }
            else if (p.StartsWith("HASH") || p.StartsWith("hash"))
            {
                node.label = "HASH Join";
                node.isJoinOrSort = true;
                node.children = self(self, trimmed(p.Mid(4)));
            }
            else if (p.StartsWith("SORT") || p.StartsWith("sort"))
            {
                node.label = "SORT Operation";
                node.isJoinOrSort = true;
                node.children = self(self, trimmed(p.Mid(4)));
            }
            else
            {
                if (p.Contains("NATURAL") || p.Contains("natural"))
                {
                    node.isNaturalScan = true;
                    wxString tbl = trimmed(p.BeforeFirst(' '));
                    if (tbl.IsEmpty()) tbl = p;
                    node.label = wxString::Format(_("[!] Full Table Scan (NATURAL): %s"), tbl.c_str());
                    node.detail = p;
                }
                else if (p.Contains("INDEX") || p.Contains("index"))
                {
                    node.isIndexScan = true;
                    wxString tbl = trimmed(p.BeforeFirst(' '));
                    if (tbl.IsEmpty()) tbl = p;
                    wxString idx = trimmed(p.AfterFirst('(').BeforeLast(')'));
                    if (idx.IsEmpty()) idx = p.AfterFirst(' ');
                    node.label = wxString::Format(_("[IDX] Index Scan: %s (%s)"), tbl.c_str(), idx.c_str());
                    node.detail = p;
                }
                else
                {
                    node.label = p;
                }
            }
            nodes.push_back(node);
        }
        return nodes;
    };

    if (rawPlan.Contains("\n") && !rawPlan.StartsWith("PLAN") && !rawPlan.StartsWith("plan"))
    {
        wxArrayString lines = wxStringTokenize(rawPlan, "\r\n");
        for (const auto& line : lines)
        {
            if (trimmed(line).IsEmpty()) continue;
            size_t firstChar = line.find_first_not_of(" \t->+|");
            wxString text = (firstChar != wxString::npos) ? trimmed(line.Mid(firstChar)) : trimmed(line);
            PlanNode node;
            if (text.Contains("NATURAL") || text.Contains("Table Scan"))
            {
                node.isNaturalScan = true;
                node.label = "[!] " + text;
            }
            else if (text.Contains("INDEX") || text.Contains("Index Scan"))
            {
                node.isIndexScan = true;
                node.label = "[IDX] " + text;
            }
            else
            {
                node.label = text;
            }
            root.children.push_back(node);
        }
    }
    else
    {
        root.children = parseTokens(parseTokens, plan);
    }

    return root;
}
} // namespace

void ExecuteSqlFrame::updateQueryPlanTree(const wxString& planText)
{
    if (!tree_query_plan)
        return;

    tree_query_plan->DeleteAllItems();
    if (trimmed(planText).IsEmpty())
        return;

    PlanNode rootNode = parsePlanText(planText);

    wxTreeItemId rootId = tree_query_plan->AddRoot(rootNode.label);
    tree_query_plan->SetItemBold(rootId, true);

    auto populateTree = [this](auto& self, wxTreeItemId parentId, const std::vector<PlanNode>& children) -> void {
        for (const auto& child : children)
        {
            wxTreeItemId itemId = tree_query_plan->AppendItem(parentId, child.label);
            if (child.isNaturalScan)
            {
                tree_query_plan->SetItemTextColour(itemId, *wxRED);
                tree_query_plan->SetItemBold(itemId, true);
            }
            else if (child.isIndexScan)
            {
                tree_query_plan->SetItemTextColour(itemId, wxColour(0, 128, 0));
            }
            else if (child.isJoinOrSort)
            {
                tree_query_plan->SetItemBold(itemId, true);
            }

            if (!child.children.empty())
            {
                self(self, itemId, child.children);
                tree_query_plan->Expand(itemId);
            }
        }
    };

    populateTree(populateTree, rootId, rootNode.children);
    tree_query_plan->ExpandAll();
}
