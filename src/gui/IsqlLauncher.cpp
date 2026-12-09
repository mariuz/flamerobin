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

#include "wx/wxprec.h"

#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <algorithm>

#include <wx/filename.h>
#include <wx/log.h>
#include <wx/utils.h>
#if defined(__WXMSW__)
    #include <wx/msw/registry.h>
#endif

#include "gui/IsqlLauncher.h"

namespace
{

wxString cleanPathString(const wxString& raw)
{
    wxString s = raw;
    s.Trim(true).Trim(false);
    if (s.length() >= 2 && s.StartsWith("\"") && s.EndsWith("\""))
    {
        s = s.Mid(1, s.length() - 2);
        s.Trim(true).Trim(false);
    }
    return s;
}

wxString findIsqlInDirectory(const wxString& rawDir, const wxString& exeName)
{
    wxString dir = cleanPathString(rawDir);
    if (dir.empty() || exeName.empty())
        return wxEmptyString;

    wxFileName isqlFileName = wxFileName::DirName(dir);
    if (!isqlFileName.IsAbsolute())
        return wxEmptyString;

    isqlFileName.SetFullName(exeName);
    if (isqlFileName.FileExists())
        return isqlFileName.GetFullPath();

    isqlFileName.AppendDir("bin");
    if (isqlFileName.FileExists())
        return isqlFileName.GetFullPath();

    return wxEmptyString;
}

bool isClientSubdirectory(const wxString& dirName)
{
    return dirName.CmpNoCase("WOW64") == 0
        || dirName.CmpNoCase("lib") == 0
        || dirName.CmpNoCase("x86") == 0
        || dirName.CmpNoCase("x64") == 0;
}

bool needsWindowsCmdQuoting(const wxString& arg, bool isExecutable)
{
    if (arg.empty())
        return true;

    for (wxUniChar ch : arg)
    {
        switch (ch.GetValue())
        {
            case ' ':
            case '\t':
            case '"':
            case '&':
            case '|':
            case '<':
            case '>':
            case '(':
            case ')':
            case '^':
            case ';':
            case ',':
            case '=':
            case '%':
            case '!':
                return true;
            case '\\':
            case '/':
                if (isExecutable)
                    return true;
                break;
            default:
                break;
        }
    }
    return false;
}

// Quotes an argument for both cmd.exe and MSVC CRT command-line parsing.
// Inside "...", doubling embedded quotes ("") keeps cmd.exe's quote state
// balanced while UCRT decodes "" to a single literal "; doubling backslashes
// immediately preceding a quote prevents UCRT from treating \" as an escaped
// quote delimiter.
wxString quoteWindowsCmdArg(
    const wxString& arg, bool alwaysQuote, bool isExecutable = false)
{
    if (!alwaysQuote && !needsWindowsCmdQuoting(arg, isExecutable))
        return arg;

    wxString quoted = "\"";
    size_t backslashes = 0;
    for (wxUniChar ch : arg)
    {
        if (ch == '\\')
        {
            ++backslashes;
            quoted << '\\';
        }
        else if (ch == '"')
        {
            quoted.Append('\\', backslashes);
            backslashes = 0;
            quoted << "\"\"";
        }
        else
        {
            backslashes = 0;
            quoted << ch;
        }
    }
    quoted.Append('\\', backslashes);
    quoted << "\"";
    return quoted;
}

} // namespace

wxString resolveWindowsIsqlExecutable(
    const wxString& clientLibrary,
    const std::vector<wxString>& candidateInstanceDirs,
    const wxString& exeName)
{
    wxString cleanedClient = cleanPathString(clientLibrary);
    if (!cleanedClient.empty())
    {
        wxFileName clientFn = wxFileName::DirExists(cleanedClient)
            ? wxFileName::DirName(cleanedClient)
            : wxFileName(cleanedClient);
        if (clientFn.IsAbsolute())
        {
            wxString found = findIsqlInDirectory(clientFn.GetPath(), exeName);
            if (!found.empty())
                return found;

            const wxArrayString& dirs = clientFn.GetDirs();
            if (!dirs.empty() && isClientSubdirectory(dirs.back()))
            {
                wxFileName parentFn(clientFn);
                parentFn.RemoveLastDir();
                found = findIsqlInDirectory(parentFn.GetPath(), exeName);
                if (!found.empty())
                    return found;
            }
        }
    }

    for (const wxString& instanceDir : candidateInstanceDirs)
    {
        wxString found = findIsqlInDirectory(instanceDir, exeName);
        if (!found.empty())
            return found;
    }

    return "isql";
}

#if defined(__WXMSW__)
std::vector<wxString> queryWindowsFirebirdInstanceDirs()
{
    std::vector<wxString> dirs;
    wxLogNull logNo;

#if wxUSE_REGKEY
    const wxRegKey::WOW64ViewMode views[] = {
        wxRegKey::WOW64ViewMode_Default,
        wxRegKey::WOW64ViewMode_64,
        wxRegKey::WOW64ViewMode_32
    };
    const wxString instancesKeyPath =
        "Software\\Firebird Project\\Firebird Server\\Instances";

    for (wxRegKey::WOW64ViewMode view : views)
    {
        wxRegKey key(wxRegKey::HKLM, instancesKeyPath, view);
        if (!key.Exists() || !key.Open(wxRegKey::Read))
            continue;

        wxString path;
        if (key.HasValue("DefaultInstance")
            && key.QueryValue("DefaultInstance", path))
        {
            wxString cleaned = cleanPathString(path);
            if (!cleaned.empty()
                && std::find(dirs.begin(), dirs.end(), cleaned) == dirs.end())
            {
                dirs.push_back(cleaned);
            }
        }
    }
#endif

    wxString fbEnv;
    if (wxGetEnv("FIREBIRD", &fbEnv))
    {
        wxString cleaned = cleanPathString(fbEnv);
        if (!cleaned.empty()
            && std::find(dirs.begin(), dirs.end(), cleaned) == dirs.end())
        {
            dirs.push_back(cleaned);
        }
    }

    return dirs;
}
#endif

wxString buildWindowsIsqlTerminalCommand(
    const wxString& isqlExecutable,
    const wxString& user,
    const wxString& password,
    const wxString& role,
    const wxString& connectionString)
{
    wxString exe = cleanPathString(isqlExecutable);
    if (exe.empty())
        exe = "isql";

    wxString inner = quoteWindowsCmdArg(exe, false, true);
    if (!user.empty())
        inner << " -u " << quoteWindowsCmdArg(user, false);
    if (!password.empty())
        inner << " -p " << quoteWindowsCmdArg(password, false);
    if (!role.empty())
        inner << " -role " << quoteWindowsCmdArg(role, false);

    inner << " " << quoteWindowsCmdArg(connectionString, true);

    return "cmd.exe /s /k \"" + inner + "\"";
}
