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

#include <wx/filename.h>
#include <wx/gbsizer.h>

#include "config/Config.h"
#include "SecretStore.h"
#include "core/StringUtils.h"
#include "gui/controls/DndTextControls.h"
#include "gui/DatabaseRegistrationDialog.h"
#include "gui/StyleGuide.h"
#include "metadata/database.h"
#include "metadata/server.h"

DatabaseRegistrationDialog::DatabaseRegistrationDialog(wxWindow* parent,
        const wxString& title, bool createDB, bool connectAs)
    : BaseDialog(parent, wxID_ANY, title)
{
    createM = createDB;
    connectAsM = connectAs;
    isDefaultNameM = true;

    createControls();
    setControlsProperties();
    layoutControls();
    updateButtons();
}

//! implementation details
void DatabaseRegistrationDialog::createControls()
{
    label_name = new wxStaticText(getControlsPanel(), -1, _("Display name:"));
    text_ctrl_name = new wxTextCtrl(getControlsPanel(),
        ID_textcontrol_name, wxEmptyString);

    label_dbpath = new wxStaticText(getControlsPanel(), -1,
        _("Database path:"));
    text_ctrl_dbpath = new FileTextControl(getControlsPanel(),
        ID_textcontrol_dbpath, wxEmptyString);
    button_browse = new wxButton(getControlsPanel(), ID_button_browse,
        "...", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);

    label_authentication = new wxStaticText(getControlsPanel(), -1,
        _("Authentication:"));
    choice_authentication = new wxChoice(getControlsPanel(),
        ID_choice_authentication, wxDefaultPosition, wxDefaultSize,
        getAuthenticationChoices());

    label_username = new wxStaticText(getControlsPanel(), -1, _("User name:"));
    text_ctrl_username = new wxTextCtrl(getControlsPanel(),
        ID_textcontrol_username, wxEmptyString);
    label_password = new wxStaticText(getControlsPanel(), -1, _("Password:"));
    text_ctrl_password = new wxTextCtrl(getControlsPanel(),
        ID_textcontrol_password, wxEmptyString, wxDefaultPosition,
        wxDefaultSize, wxTE_PASSWORD);

    label_charset = new wxStaticText(getControlsPanel(), -1, _("Charset:"));
    long comboStyle =  wxCB_DROPDOWN;
#ifndef __WXMAC__
    // Not supported on OSX/Cocoa presently
    comboStyle |= wxCB_SORT;
#endif
    combobox_charset = new wxComboBox(getControlsPanel(), -1, "NONE",
        wxDefaultPosition, wxDefaultSize, getDatabaseCharsetChoices(), comboStyle);

    label_role = new wxStaticText(getControlsPanel(), -1, _("Role:"));
    text_ctrl_role = new wxTextCtrl(getControlsPanel(), -1, "");

    label_environment = new wxStaticText(getControlsPanel(), -1, _("Environment:"));
    wxArrayString envChoices;
    envChoices.Add(_("Not set"));
    envChoices.Add(_("Development (Green)"));
    envChoices.Add(_("Staging (Orange)"));
    envChoices.Add(_("Production (Red)"));
    choice_environment = new wxChoice(getControlsPanel(), -1, wxDefaultPosition, wxDefaultSize, envChoices);

    label_keydata = new wxStaticText(getControlsPanel(), -1,
        _("Encryption key data:"));
    text_ctrl_keydata = new wxTextCtrl(getControlsPanel(),
        ID_textcontrol_keydata, wxEmptyString);

    label_library = new wxStaticText(getControlsPanel(), -1,
        _("Client library:"));
    text_ctrl_library = new FileTextControl(getControlsPanel(),
        ID_textcontrol_library, wxEmptyString);
    text_ctrl_library->SetHint(_("Default client library"));
    button_browse_library = new wxButton(getControlsPanel(), ID_button_browse_library,
        "...", wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);

    if (createM)
    {
        label_pagesize = new wxStaticText(getControlsPanel(), -1,
            _("Page size:"));
        choice_pagesize = new wxChoice(getControlsPanel(), -1,
            wxDefaultPosition, wxDefaultSize, getDatabasePagesizeChoices());
        label_dialect = new wxStaticText(getControlsPanel(), -1,
            _("SQL dialect:"));
        choice_dialect = new wxChoice(getControlsPanel(), -1,
            wxDefaultPosition, wxDefaultSize, getDatabaseDialectChoices());

        label_owner = new wxStaticText(getControlsPanel(), -1,
            _("Owner:"));
        text_ctrl_owner = new wxTextCtrl(getControlsPanel(), -1, wxEmptyString);

        label_initialuser = new wxStaticText(getControlsPanel(), -1,
            _("Initial user:"));
        text_ctrl_initialuser = new wxTextCtrl(getControlsPanel(), -1, wxEmptyString);
    }

    button_ok = new wxButton(getControlsPanel(), wxID_SAVE,
        (createM ? _("Create") : _("Save")));
    button_cancel = new wxButton(getControlsPanel(), wxID_CANCEL, _("Cancel"));
}

wxArrayString DatabaseRegistrationDialog::getAuthenticationChoices() const
{
    wxArrayString choices;
    if (connectAsM)
        choices.Add(_("Enter user name and password"));
    else
    {
        choices.Add(_("Use saved user name and password"));
        choices.Add(_("Use saved user name and encrypted password"));
        if (isSecretStoreAvailable())
            choices.Add(_("Use saved user name and password in OS vault"));
        choices.Add(_("Use saved user name, but always enter password"));
        choices.Add(_("Use trusted user authentication"));
    }
    return choices;
}

wxArrayString DatabaseRegistrationDialog::getDatabaseCharsetChoices() const
{
    const wxString charset_choices[] = {
        "NONE", "ASCII", "BIG_5", "CYRL",

        "DOS437", "DOS737", "DOS775", "DOS850",
        "DOS852", "DOS857", "DOS858", "DOS860",
        "DOS861", "DOS862", "DOS863", "DOS864",
        "DOS865", "DOS866", "DOS869",

        "EUCJ_0208", "GB_2312",

        "ISO8859_1", "ISO8859_2", "ISO8859_3", "ISO8859_4",
        "ISO8859_5", "ISO8859_6", "ISO8859_7", "ISO8859_8",
        "ISO8859_9", "ISO8859_13",

        "KSC_5601", "NEXT", "OCTETS", "SJIS_0208",

        "UNICODE_FSS", "UTF8",

        "WIN1250", "WIN1251", "WIN1252", "WIN1253",
        "WIN1254", "WIN1255", "WIN1256", "WIN1257", "WIN1258", 
         
        "KOI8R", "KOI8U" , "TIS620", "GBK", "GB18030", "CP943C"
    };
    const size_t cnt = sizeof(charset_choices) / sizeof(wxString);

    wxArrayString choices;
    choices.Alloc(cnt);
    for (size_t i = 0; i < cnt; i++)
        choices.Add(charset_choices[i]);
    return choices;
}

wxArrayString DatabaseRegistrationDialog::getDatabaseDialectChoices() const
{
    wxArrayString choices;
    choices.Alloc(2);
    // only dialects 1 and 3 are valid for database creation
    choices.Add("1");
    choices.Add("3");
    return choices;
}

wxArrayString DatabaseRegistrationDialog::getDatabasePagesizeChoices() const
{
    wxArrayString choices;
    choices.Alloc(7);
    choices.Add(_("Default"));
    choices.Add("1024");
    choices.Add("2048");
    choices.Add("4096");
    choices.Add("8192");
    choices.Add("16384");
    choices.Add("32768");
    return choices;
}

void DatabaseRegistrationDialog::doReadConfigSettings(const wxString& prefix)
{
    BaseDialog::doReadConfigSettings(prefix);

    if (createM)
    {
        int idx = config().get(
            prefix + Config::pathSeparator + "createDialogAuthentication",
            wxNOT_FOUND);
        bool indexValid = idx >= 0
            && idx < static_cast<int>(choice_authentication->GetCount());
        if (indexValid)
            choice_authentication->SetSelection(idx);

        wxString selection, empty;
        selection = config().get(
            prefix + Config::pathSeparator + "createDialogCharset",
            empty);
        if (!selection.empty())
            combobox_charset->SetStringSelection(selection);

        selection = config().get(
            prefix + Config::pathSeparator + "createDialogPageSize",
            empty);
        if (!selection.empty())
            choice_pagesize->SetStringSelection(selection);

        selection = config().get(
            prefix + Config::pathSeparator + "createDialogDialect",
            empty);
        if (!selection.empty())
            choice_dialect->SetStringSelection(selection);

        updateAuthenticationMode();
        updateButtons();
        updateColors();
    }
}

void DatabaseRegistrationDialog::doWriteConfigSettings(
    const wxString& prefix) const
{
    BaseDialog::doWriteConfigSettings(prefix);
    if (createM && GetReturnCode() == wxID_OK)
    {
        config().setValue(
            prefix + Config::pathSeparator + "createDialogAuthentication",
            choice_authentication->GetSelection());
        config().setValue(
            prefix + Config::pathSeparator + "createDialogCharset",
            combobox_charset->GetStringSelection());
        config().setValue(
            prefix + Config::pathSeparator + "createDialogPageSize",
            choice_pagesize->GetStringSelection());
        config().setValue(
            prefix + Config::pathSeparator + "createDialogDialect",
            choice_dialect->GetStringSelection());
    }
}

const wxString DatabaseRegistrationDialog::getName() const
{
    // don't use different names here, force minimal height instead
    // this way it will work for all combinations of control visibility
    return "DatabaseRegistrationDialog";
}

bool DatabaseRegistrationDialog::getConfigStoresHeight() const
{
    return false;
}

void DatabaseRegistrationDialog::layoutControls()
{
    // create sizer for controls
    wxGridBagSizer* sizerControls = new wxGridBagSizer(styleguide().getRelatedControlMargin(wxVERTICAL),
        styleguide().getControlLabelMargin());

    sizerControls->Add(label_name, wxGBPosition(0, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(text_ctrl_name, wxGBPosition(0, 1), wxGBSpan(1, 3), wxALIGN_CENTER_VERTICAL | wxEXPAND);

    sizerControls->Add(label_dbpath, wxGBPosition(1, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* sizer_r1c1_3 = new wxBoxSizer(wxHORIZONTAL);
    sizer_r1c1_3->Add(text_ctrl_dbpath, 1, wxALIGN_CENTER_VERTICAL);
    sizer_r1c1_3->Add(button_browse, 0, wxLEFT | wxALIGN_CENTER_VERTICAL, styleguide().getBrowseButtonMargin());
    sizerControls->Add(sizer_r1c1_3, wxGBPosition(1, 1), wxGBSpan(1, 3), wxEXPAND);

    sizerControls->Add(label_authentication, wxGBPosition(2, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(choice_authentication, wxGBPosition(2, 1), wxGBSpan(1, 3), wxALIGN_CENTER_VERTICAL | wxEXPAND);

    int dx = styleguide().getUnrelatedControlMargin(wxHORIZONTAL) - styleguide().getControlLabelMargin();
    if (dx < 0)
        dx = 0;

    sizerControls->Add(label_username, wxGBPosition(3, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(text_ctrl_username, wxGBPosition(3, 1), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);
    sizerControls->Add(label_password, wxGBPosition(3, 2), wxDefaultSpan, wxLEFT | wxALIGN_CENTER_VERTICAL, dx);
    sizerControls->Add(text_ctrl_password, wxGBPosition(3, 3), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);

    sizerControls->Add(label_charset, wxGBPosition(4, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(combobox_charset, wxGBPosition(4, 1), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);
    sizerControls->Add(label_role, wxGBPosition(4, 2), wxDefaultSpan, wxLEFT | wxALIGN_CENTER_VERTICAL, dx);
    sizerControls->Add(text_ctrl_role, wxGBPosition(4, 3), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);

    sizerControls->Add(label_environment, wxGBPosition(5, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(choice_environment, wxGBPosition(5, 1), wxGBSpan(1, 3), wxALIGN_CENTER_VERTICAL | wxEXPAND);

    sizerControls->Add(label_keydata, wxGBPosition(6, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    sizerControls->Add(text_ctrl_keydata, wxGBPosition(6, 1), wxGBSpan(1, 3), wxALIGN_CENTER_VERTICAL | wxEXPAND);

    sizerControls->Add(label_library, wxGBPosition(7, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* sizer_r1c1_4 = new wxBoxSizer(wxHORIZONTAL);
    sizer_r1c1_4->Add(text_ctrl_library, 1, wxALIGN_CENTER_VERTICAL);
    sizer_r1c1_4->Add(button_browse_library, 0, wxLEFT | wxALIGN_CENTER_VERTICAL, styleguide().getBrowseButtonMargin());
    sizerControls->Add(sizer_r1c1_4, wxGBPosition(7, 1), wxGBSpan(1, 3), wxEXPAND);

    if (createM)
    {
        sizerControls->Add(label_pagesize, wxGBPosition(8, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
        sizerControls->Add(choice_pagesize, wxGBPosition(8, 1), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);
        sizerControls->Add(label_dialect, wxGBPosition(8, 2), wxDefaultSpan, wxLEFT | wxALIGN_CENTER_VERTICAL, dx);
        sizerControls->Add(choice_dialect, wxGBPosition(8, 3), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);

        sizerControls->Add(label_owner, wxGBPosition(9, 0), wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
        sizerControls->Add(text_ctrl_owner, wxGBPosition(9, 1), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);
        sizerControls->Add(label_initialuser, wxGBPosition(9, 2), wxDefaultSpan, wxLEFT | wxALIGN_CENTER_VERTICAL, dx);
        sizerControls->Add(text_ctrl_initialuser, wxGBPosition(9, 3), wxDefaultSpan, wxALIGN_CENTER_VERTICAL | wxEXPAND);
    }

    sizerControls->AddGrowableCol(1);
    sizerControls->AddGrowableCol(3);

    // create sizer for buttons -> styleguide class will align it correctly
    wxSizer* sizerButtons = styleguide().createButtonSizer(button_ok, button_cancel);
    // use method in base class to set everything up
    layoutSizers(sizerControls, sizerButtons);
}

void DatabaseRegistrationDialog::setControlsProperties()
{
    int wh = text_ctrl_dbpath->GetMinHeight();
    button_browse->SetSize(wh, wh);
    button_browse_library->SetSize(wh, wh);

    choice_authentication->SetSelection(DatabaseAuthenticationMode::UseSavedPassword);
    combobox_charset->SetStringSelection("NONE");
    if (createM)
    {
        choice_pagesize->SetStringSelection("Default");
        choice_dialect->SetStringSelection("3");
    }

    button_ok->SetDefault();
}

void DatabaseRegistrationDialog::setDatabase(DatabasePtr db)
{
    wxASSERT(db);
    databaseM = db;
    /* this could be reactivated if there is a dialog with "Don't show me again"
    if (databaseM->isConnected())
    ::wxMessageBox(_("Properties of connected database cannot be changed."), _("Warning"), wxOK |wxICON_INFORMATION );
    */
    text_ctrl_name->SetValue(databaseM->getName_());
    text_ctrl_dbpath->SetValue(databaseM->getPath());
    // Issue #238: read default username / charset / role from config so
    // the user does not have to retype them for every new registration.
    // Saved-per-database values still take precedence.
    //
    // Only apply defaults to NEW registrations. The database path is the
    // load-bearing field — it is empty for a fresh "Register existing
    // database" / "Create new database" / "Connect as" dialog and non-
    // empty when editing a saved entry. Without this gate, opening an
    // existing entry that intentionally has an empty username (e.g.
    // trusted-auth) would silently rewrite it to the configured default
    // on the next Save.
    bool isNewRegistration = databaseM->getPath().IsEmpty();

    wxString savedUsername = databaseM->getUsername();
    if (isNewRegistration && savedUsername.IsEmpty())
        savedUsername = config().get("databaseDefaultUsername", wxString("SYSDBA"));
    // Issue #451: pre-fill the username with the universally-default
    // SYSDBA when the database has no saved value yet. We deliberately
    // do NOT pre-fill the password — modern Firebird installs (FB 2+ on
    // Posix, FB 3+ on Windows) prompt for an admin password during setup,
    // so the legacy "masterkey" default is rarely correct anymore.
    if (savedUsername.IsEmpty())
        savedUsername = "SYSDBA";
    text_ctrl_username->SetValue(savedUsername);
    text_ctrl_password->SetValue(databaseM->getDecryptedPassword());
    wxString savedRole = databaseM->getRole();
    if (isNewRegistration && savedRole.IsEmpty())
        savedRole = config().get("databaseDefaultRole", wxString());
    text_ctrl_role->SetValue(savedRole);
    text_ctrl_keydata->SetValue(databaseM->getCryptKeyData());

    if (databaseM->isProductionEnvironment())
        choice_environment->SetSelection(3);
    else if (databaseM->isStagingEnvironment())
        choice_environment->SetSelection(2);
    else if (databaseM->isDevelopmentEnvironment())
        choice_environment->SetSelection(1);
    else
        choice_environment->SetSelection(0);

    text_ctrl_library->SetValue(databaseM->getClientLibrary());

    wxString charset(databaseM->getConnectionCharset());
    if (charset.IsEmpty())
    {
        // For a new registration, prefer the user-configured default
        // (which itself defaults to "NONE"). For an existing entry with
        // an empty stored charset, preserve the original UI behaviour
        // of showing "NONE" so the combobox isn't blank — that was the
        // visible default before the configurable default existed.
        charset = isNewRegistration
            ? config().get("databaseDefaultCharset", wxString("NONE"))
            : wxString("NONE");
    }
    combobox_charset->SetValue(charset);
    if (createM)
        suggestDefaultPageSizeByServerVersion();
    // see whether the database has an empty or default name; knowing that will be
    // useful to keep the name in sync when other attributes change.
    updateIsDefaultDatabaseName();

    // enable controls depending on operation and database connection status
    // use SetEditable() for edit controls to allow copying text to clipboard
    bool isConnected = databaseM->isConnected();
    text_ctrl_name->SetEditable(!connectAsM);
    text_ctrl_dbpath->SetEditable(!connectAsM && !isConnected);
    button_browse->Enable(!connectAsM && !isConnected);
    choice_authentication->Enable(!connectAsM && !isConnected);
    combobox_charset->Enable(!isConnected);
    text_ctrl_role->SetEditable(!isConnected);
    text_ctrl_keydata->SetEditable(!isConnected);
    text_ctrl_library->SetEditable(!isConnected);
    button_browse_library->Enable(!isConnected);
    if (connectAsM)
        button_ok->SetLabel(_("Connect"));
    else
    {
        choice_authentication->SetSelection(
            modeToIndex(databaseM->getAuthenticationMode().getMode()));
    }

    updateAuthenticationMode();
    updateButtons();
    updateColors();

    // Focus the first empty editable field so the user can start typing
    // immediately on dialog open. The username field is always non-empty
    // here (the SYSDBA pre-fill above), so it is skipped. The password
    // emptiness check prevents an already-populated password field from
    // stealing focus from the path field.
    if (text_ctrl_dbpath->IsEditable() && text_ctrl_dbpath->GetValue().IsEmpty())
        text_ctrl_dbpath->SetFocus();
    else if (text_ctrl_password->IsEditable() && text_ctrl_password->GetValue().IsEmpty())
        text_ctrl_password->SetFocus();
}

void DatabaseRegistrationDialog::suggestDefaultPageSizeByServerVersion()
{
    if (choice_pagesize->GetSelection() != 0)
        return;

    int pageSize = getSuggestedPageSizeByServerVersion();
    if (pageSize <= 0)
        return;

    choice_pagesize->SetStringSelection(wxString::Format("%d", pageSize));
}

int DatabaseRegistrationDialog::getSuggestedPageSizeByServerVersion() const
{
    if (!databaseM)
        return 0;

    ServerPtr server(databaseM->getServer());
    if (!server)
        return 0;

    try
    {
        fr::IServicePtr service = server->getDALService(nullptr, false);
        if (!service)
            return 0;

        return service->versionIsHigherOrEqualTo(3, 0) ? 8192 : 4096;
    }
    catch (...)
    {
        // Version detection is best-effort; keep existing default on failure.
    }
    return 0;
}

int DatabaseRegistrationDialog::modeToIndex(int mode) const
{
    if (connectAsM)
        return 0;

    int index = 0;
    if (mode == DatabaseAuthenticationMode::UseSavedPassword) return 0;
    index++;
    if (mode == DatabaseAuthenticationMode::UseSavedEncryptedPwd) return index;
    index++;
    if (isSecretStoreAvailable())
    {
        if (mode == DatabaseAuthenticationMode::UseSecretStore) return index;
        index++;
    }
    if (mode == DatabaseAuthenticationMode::AlwaysEnterPassword) return index;
    index++;
    if (mode == DatabaseAuthenticationMode::TrustedUser) return index;
    return 0;
}

int DatabaseRegistrationDialog::indexToMode(int index) const
{
    if (connectAsM)
        return DatabaseAuthenticationMode::AlwaysEnterPassword;

    int current = 0;
    if (index == current) return DatabaseAuthenticationMode::UseSavedPassword;
    current++;
    if (index == current) return DatabaseAuthenticationMode::UseSavedEncryptedPwd;
    current++;
    if (isSecretStoreAvailable())
    {
        if (index == current) return DatabaseAuthenticationMode::UseSecretStore;
        current++;
    }
    if (index == current) return DatabaseAuthenticationMode::AlwaysEnterPassword;
    current++;
    if (index == current) return DatabaseAuthenticationMode::TrustedUser;
    return DatabaseAuthenticationMode::UseSavedPassword;
}

void DatabaseRegistrationDialog::updateAuthenticationMode()
{
    bool isConnected = databaseM->isConnected();
    int sel = choice_authentication->GetSelection();
    int mode = indexToMode(sel);

    // user name not for trusted user authentication
    text_ctrl_username->SetEditable(!isConnected
        && mode != DatabaseAuthenticationMode::TrustedUser);
    // password not if always to be entered
    // password not for trusted user authentication
    text_ctrl_password->SetEditable(!isConnected
        && mode != DatabaseAuthenticationMode::AlwaysEnterPassword
        && mode != DatabaseAuthenticationMode::TrustedUser);
    updateButtons();
}

void DatabaseRegistrationDialog::updateButtons()
{
    if (button_ok->IsShown())
    {
        bool missingUserName = text_ctrl_username->IsEditable()
            && text_ctrl_username->GetValue().IsEmpty();
        button_ok->Enable(!text_ctrl_dbpath->GetValue().IsEmpty()
            && !text_ctrl_name->GetValue().IsEmpty()
            && !missingUserName);
    }
}

wxString DatabaseRegistrationDialog::getDefaultDatabaseName() const
{
    return Database::extractNameFromConnectionString(
        text_ctrl_dbpath->GetValue());
}

void DatabaseRegistrationDialog::updateIsDefaultDatabaseName()
{
    wxString name(text_ctrl_name->GetValue());
    isDefaultNameM = name.empty() || name == getDefaultDatabaseName();
}

//! event handling
BEGIN_EVENT_TABLE(DatabaseRegistrationDialog, BaseDialog)
    EVT_BUTTON(DatabaseRegistrationDialog::ID_button_browse, DatabaseRegistrationDialog::OnBrowseButtonClick)
    EVT_BUTTON(DatabaseRegistrationDialog::ID_button_browse_library, DatabaseRegistrationDialog::OnBrowseLibraryButtonClick)
    EVT_BUTTON(wxID_SAVE, DatabaseRegistrationDialog::OnOkButtonClick)
    EVT_TEXT(DatabaseRegistrationDialog::ID_textcontrol_dbpath, DatabaseRegistrationDialog::OnSettingsChange)
    EVT_TEXT(DatabaseRegistrationDialog::ID_textcontrol_name, DatabaseRegistrationDialog::OnNameChange)
    EVT_TEXT(DatabaseRegistrationDialog::ID_textcontrol_username, DatabaseRegistrationDialog::OnSettingsChange)
    EVT_TEXT(DatabaseRegistrationDialog::ID_textcontrol_keydata, DatabaseRegistrationDialog::OnSettingsChange)
    EVT_CHOICE(DatabaseRegistrationDialog::ID_choice_authentication, DatabaseRegistrationDialog::OnAuthenticationChange)
    EVT_TEXT(DatabaseRegistrationDialog::ID_textcontrol_library, DatabaseRegistrationDialog::OnSettingsChange)
END_EVENT_TABLE()

// `*DatabaseRegistrationDialog*` on: `OnBrowseButtonClick`
void DatabaseRegistrationDialog::OnBrowseButtonClick(wxCommandEvent& WXUNUSED(event))
{
    // Style, for whether we are creating or registering a database
    long style = createM
        ? wxFD_SAVE | wxFD_OVERWRITE_PROMPT
        : wxFD_OPEN | wxFD_FILE_MUST_EXIST;

    // Dialog title
    wxString dialogTitle = createM
        ? _("Create new database")
        : _("Register existing database");

    // Show the file selection dialog
    wxString path = ::wxFileSelector(
        dialogTitle,
        "", "", "",
        _("Firebird database files (*.fdb, *.gdb)|*.fdb;*.gdb|All files (*.*)|*.*"),
        style,
        this
    );


    // If the user selected a path
    if (!path.IsEmpty())
    {
        wxFileName fileName(path);


        // Ensure the directory exists
        if (!fileName.DirExists())
        {
            wxLogError(wxString::Format(
                _("The specified directory does not exist: %s"),
                fileName.GetPath()
            ));

            return;
        }

        // For creation mode, verify that the directory is writable
        if ((createM) && (!wxFileName::IsDirWritable(fileName.GetPath())))
        {
            wxLogError(wxString::Format(
                _("Write access denied: the specified directory is not writable: %s"),
                fileName.GetPath()
            ));

            return;
        }


        // Update the UI with the selected path
        text_ctrl_dbpath->SetValue(path);
    }
}

void DatabaseRegistrationDialog::OnBrowseLibraryButtonClick(wxCommandEvent& WXUNUSED(event))
{
    wxFileName currentLib(text_ctrl_library->GetValue());
    wxString defaultDir = currentLib.GetPath();
    wxString defaultFile = currentLib.GetFullName();

#if defined(__WXMSW__)
    wxString wildcard = _("Firebird library files (*.dll)|*.dll|All files (*.*)|*.*");
#elif defined(__WXMAC__)
    wxString wildcard = _("Firebird library files (*.dylib;libfbclient*)|*.dylib;libfbclient*|All files (*)|*");
#else
    wxString wildcard = _("Firebird library files (libfbclient*.so*;*.so)|libfbclient*.so*;*.so|All files (*)|*");
#endif

    wxString path = ::wxFileSelector(_("Select Firebird client library"),
        defaultDir, defaultFile, wxEmptyString,
        wildcard, wxFD_OPEN | wxFD_FILE_MUST_EXIST, this);
    if (!path.empty())
        text_ctrl_library->SetValue(path);
}

void DatabaseRegistrationDialog::OnOkButtonClick(wxCommandEvent& WXUNUSED(event))
{
    // TODO: This needs to be reworked. If the order of method calls is important
    //       then they must not be provided as independent methods !!!

    // Please note that the order of calls is important here:
    // setPath and setUsername and setStoreEncryptedPassword
    // must come before setEncryptedPassword.
    // The reason is that setEncryptedPassword uses those 3 values to determine
    // whether the password needs to be encrypted, and if it does need, it uses
    // them to calculate the key (using master key)
    if (!connectAsM)
    {
        int sel = choice_authentication->GetSelection();
        databaseM->getAuthenticationMode().setMode(indexToMode(sel));
    }
    {
        SubjectLocker locker(databaseM.get());
        wxBusyCursor wait;

        databaseM->setName_(text_ctrl_name->GetValue());
        databaseM->setPath(text_ctrl_dbpath->GetValue());
        databaseM->setUsername(text_ctrl_username->GetValue());
        databaseM->setEncryptedPassword(text_ctrl_password->GetValue());
        databaseM->setCryptKeyData(text_ctrl_keydata->GetValue());
        databaseM->setClientLibrary(text_ctrl_library->GetValue());

        databaseM->setConnectionCharset(combobox_charset->GetValue());
        databaseM->setRole(text_ctrl_role->GetValue());

        int envSel = choice_environment->GetSelection();
        if (envSel == 3)
            databaseM->setEnvironmentProfile("production");
        else if (envSel == 2)
            databaseM->setEnvironmentProfile("staging");
        else if (envSel == 1)
            databaseM->setEnvironmentProfile("development");
        else
            databaseM->setEnvironmentProfile(wxEmptyString);
    }

    try
    {
        if (createM)    // create new database
        {
            long ps = 0;
            if (!choice_pagesize->GetStringSelection().ToLong(&ps))
                ps = 0;
            long dialect = 3;
            if (choice_dialect->GetStringSelection() == "1")
                dialect = 1;
            databaseM->create(ps, dialect, text_ctrl_owner->GetValue(),
                text_ctrl_initialuser->GetValue());
        }
        EndModal(wxID_OK);
    }
    catch (const std::exception& e)
    {
        wxMessageBox(wxString::FromUTF8(e.what()), _("Error"), wxOK|wxICON_ERROR);
    }
    catch (...)
    {
        wxMessageBox(_("SYSTEM ERROR!"), _("Error"), wxOK|wxICON_ERROR);
    }
}

void DatabaseRegistrationDialog::OnSettingsChange(
    wxCommandEvent& WXUNUSED(event))
{
    if (IsShown())
    {
        if (isDefaultNameM)
            text_ctrl_name->SetValue(getDefaultDatabaseName());
        updateIsDefaultDatabaseName();
        updateButtons();
    }
}

void DatabaseRegistrationDialog::OnNameChange(wxCommandEvent& WXUNUSED(event))
{
    if (IsShown())
    {
        updateIsDefaultDatabaseName();
        updateButtons();
    }
}

void DatabaseRegistrationDialog::OnAuthenticationChange(
    wxCommandEvent& WXUNUSED(event))
{
    if (IsShown())
    {
        updateAuthenticationMode();
        updateColors();
    }
}
