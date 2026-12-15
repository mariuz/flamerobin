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

#include <wx/file.h>
#include <wx/tokenzr.h>

#include "core/StringUtils.h"
#include "frutils.h"
#include "gui/ProgressDialog.h"
#include "gui/UsernamePasswordDialog.h"
#include "metadata/column.h"
#include "metadata/relation.h"
#include "metadata/server.h"
#include "config/Config.h"
#include "MasterPassword.h"

void adjustControlsMinWidth(std::list<wxWindow*> controls)
{
    int w = 0;
    wxSize sz;
    // find widest control
    for (std::list<wxWindow*>::iterator it = controls.begin();
        it != controls.end(); ++it)
    {
        wxASSERT(*it != 0);
        sz = (*it)->GetSize();
        w = std::max(w, sz.GetWidth());
    }
    // set minimum width of all controls
    for (std::list<wxWindow*>::iterator it = controls.begin();
        it != controls.end(); ++it)
    {
        sz = (*it)->GetSize();
        (*it)->SetSize(w, sz.GetHeight());
        (*it)->SetSizeHints(w, sz.GetHeight());
    }
}

void readBlob(fr::IStatementPtr& st, int column, wxString& result,
    wxMBConv* conv)
{
    result = "";
    if (st->isNull(column))
        return;

    std::string s = st->getString(column);
    result = wxString(s.c_str(), *conv);
}

wxString selectRelationColumns(Relation* t, wxWindow* parent)
{
    std::vector<wxString> list;
    if (!selectRelationColumnsIntoVector(t, parent, list) || list.empty())
        return wxEmptyString;

    std::vector<wxString>::iterator it = list.begin();
    wxString retval(*it);
    while ((++it) != list.end())
        retval += ", " + (*it);
    return retval;
}

bool selectRelationColumnsIntoVector(Relation* t, wxWindow* parent,
    std::vector<wxString>& list)
{
    t->ensureChildrenLoaded();

    wxArrayInt selected_columns;
    wxArrayString colNames;
    colNames.Alloc(t->getColumnCount());
    for (ColumnPtrs::const_iterator it = t->begin(); it != t->end(); ++it)
        colNames.Add((*it)->getName_());

    // set default selection.
    for (std::vector<wxString>::const_iterator it = list.begin();
        it != list.end(); ++it)
    {
        wxString::size_type i = colNames.Index((*it));
        if (i != wxNOT_FOUND)
            selected_columns.Add(i);
    }

    bool ok =
    ::wxGetSelectedChoices(selected_columns,
        _("Select one or more fields... (use ctrl key)"),  _("Table Fields"),
        colNames, parent) > 0;
    list.clear();
    if (!ok)
        return false;

    for (size_t i = 0; i < selected_columns.GetCount(); ++i)
    {
        Identifier temp(colNames[selected_columns[i]]);
        list.push_back(temp.getQuoted());
    }
    return true;
}

bool connectDatabase(Database* db, wxWindow* parent,
    ProgressDialog* progressdialog)
{
    wxString pass(db->getDecryptedPassword());
    if (db->getAuthenticationMode().getAlwaysAskForPassword())
    {
        UsernamePasswordDialog upd(parent, wxEmptyString,
            db->getUsername(), UsernamePasswordDialog::Default);
        if (upd.ShowModal() != wxID_OK)
            return false;
        pass = upd.getPassword();
    }
    else if (db->getAuthenticationMode().getUseEncryptedPassword()
        && !db->getRawPassword().IsEmpty() && pass.IsEmpty())
    {
        return false;
    }

    wxString caption(wxString::Format(_("Connecting to Database \"%s\""),
        db->getName_().c_str()));
    try
    {
        if (progressdialog)
        {
            progressdialog->setProgressMessage(caption);
            db->connect(pass, progressdialog);
        }
        else
        {
            ProgressDialog pd(parent, caption, 1);
            pd.CenterOnParent();
            pd.setProgressMessage(caption);
            db->connect(pass, &pd);
        }
    }
    catch (...)
    {
        if (db->getAuthenticationMode().getUseEncryptedPassword()
            && !MasterPassword::isVerified())
        {
            MasterPassword::reset();
        }
        throw;
    }
    return true;
}

bool reconnectDatabase(Database* db, wxWindow* parent,
    ProgressDialog* progressdialog)
{
    if (!db->isConnected())
        return connectDatabase(db, parent, progressdialog);

    wxString pass(db->getDecryptedPassword());
    if (db->getAuthenticationMode().getAlwaysAskForPassword())
    {
        UsernamePasswordDialog upd(parent, wxEmptyString,
            db->getUsername(), UsernamePasswordDialog::Default);
        if (upd.ShowModal() != wxID_OK)
            return false;
        pass = upd.getPassword();
    }
    else if (db->getAuthenticationMode().getUseEncryptedPassword()
        && !db->getRawPassword().IsEmpty() && pass.IsEmpty())
    {
        return false;
    }

    wxString caption(wxString::Format(_("Reconnecting to Database \"%s\""),
        db->getName_().c_str()));
    try
    {
        if (progressdialog)
        {
            progressdialog->setProgressMessage(caption);
            db->reconnect(pass, progressdialog);
        }
        else
        {
            ProgressDialog pd(parent, caption, 1);
            pd.CenterOnParent();
            pd.setProgressMessage(caption);
            db->reconnect(pass, &pd);
            if (pd.isCanceled())
                return false;
        }
    }
    catch (...)
    {
        if (db->getAuthenticationMode().getUseEncryptedPassword()
            && !MasterPassword::isVerified())
        {
            MasterPassword::reset();
        }
        throw;
    }
    return db->getDALDatabase() && db->getDALDatabase()->isConnected();
}

fr::IServicePtr getDALService(Server* s, ProgressIndicator* p, bool sysdba)
{
    fr::IServicePtr dalSvc = s->getDALService(p, sysdba);
    if (!dalSvc)
    {
        wxString msg;
        if (p && p->isCanceled())
            msg = _("You have canceled the search for usable existing connection credentials.");
        else
            msg = _("None of the known database connection credentials could be used.");
        if (sysdba)
            msg = msg + "\n" + _("Please enter connection credentials with administrative rights.");

        int flags = UsernamePasswordDialog::AllowTrustedUser
            | (sysdba ? 0 : UsernamePasswordDialog::AllowOtherUsername);
        UsernamePasswordDialog upd(wxGetActiveWindow(), msg, "SYSDBA",
            flags);
        if (upd.ShowModal() != wxID_OK)
            return nullptr;
        wxString username(upd.getUsername());
        wxString password(upd.getPassword());

        try
        {
            dalSvc = fr::DatabaseFactory::createService();
            dalSvc->setConnectionString(wx2std(s->getConnectionString()));
            dalSvc->setCredentials(wx2std(username), wx2std(password));
            dalSvc->connect();

            // exception might be thrown. If not, we store the credentials:
            if (sysdba || username.Upper() == "SYSDBA")
                s->setServiceSysdbaPassword(password);
            else
                s->setServiceCredentials(username, password);
        }
        catch(const std::exception& e)
        {
            wxMessageBox(wxString::FromUTF8(e.what()), _("Error"),
                wxICON_ERROR | wxOK);
            return nullptr;
        }
    }
    return dalSvc;
}

wxString getClientLibrary()
{
    /*Todo: Implement FB library per conexion */
#if defined(_WIN64)
    return config().get("x64LibraryFile", wxString(""));
#else
    return config().get("x86LibraryFile", wxString(""));
#endif

}
