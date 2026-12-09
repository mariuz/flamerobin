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

// Regression tests for PR #817: Windows Firebird isql.exe path discovery and
// cmd.exe command-line quoting.

#include <iostream>

#include <wx/wxprec.h>
#ifndef WX_PRECOMP
    #include <wx/wx.h>
#endif
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/init.h>

#include "gui/IsqlLauncher.h"

namespace
{

bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName << "\n";
    return condition;
}

bool touchFile(const wxString& fullPath)
{
    wxFileName fn(fullPath);
    if (!wxFileName::Mkdir(fn.GetPath(), wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL))
        return false;
    wxFFile file(fullPath, "wb");
    return file.IsOpened();
}

struct ScopedTempDir
{
    wxString path;

    ScopedTempDir()
    {
        wxString base = wxFileName::GetTempDir();
        path = wxFileName(base,
            wxString::Format("fr_isql_launcher_test_%lu",
                static_cast<unsigned long>(wxGetProcessId()))).GetFullPath();
        wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE);
        wxFileName::Mkdir(path, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    }

    ~ScopedTempDir()
    {
        if (!path.empty())
            wxFileName::Rmdir(path, wxPATH_RMDIR_RECURSIVE);
    }

    wxString subPath(const wxString& rel) const
    {
        return path + wxFileName::GetPathSeparator() + rel;
    }
};

} // namespace

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets\n";
        return 1;
    }

    bool ok = true;
    const wxUniChar sep = wxFileName::GetPathSeparator();
    ScopedTempDir temp;

    // 1. Firebird 3.0+ layout: <DefaultInstance>/isql.exe directly in root
    const wxString fb5Root = temp.subPath("Firebird_5_0");
    const wxString fb5Isql = fb5Root + sep + "isql.exe";
    ok = check(touchFile(fb5Isql), "Create mock Firebird 5 isql.exe") && ok;

    ok = check(
        resolveWindowsIsqlExecutable("", { fb5Root }) == fb5Isql,
        "Resolves <DefaultInstance>/isql.exe without trailing separator") && ok;

    ok = check(
        resolveWindowsIsqlExecutable("", { fb5Root + sep }) == fb5Isql,
        "Resolves <DefaultInstance>/isql.exe with trailing separator") && ok;

    ok = check(
        resolveWindowsIsqlExecutable("", { "  \"" + fb5Root + sep + "\"  " }) == fb5Isql,
        "Resolves <DefaultInstance>/isql.exe when registry value is quoted/padded") && ok;

    // 2. Firebird 2.5 layout: <DefaultInstance>/bin/isql.exe
    const wxString fb25Root = temp.subPath("Firebird_2_5");
    const wxString fb25Isql = fb25Root + sep + "bin" + sep + "isql.exe";
    ok = check(touchFile(fb25Isql), "Create mock Firebird 2.5 bin/isql.exe") && ok;

    ok = check(
        resolveWindowsIsqlExecutable("", { fb25Root }) == fb25Isql,
        "Resolves <DefaultInstance>/bin/isql.exe when root lacks isql.exe") && ok;

    // 3. Multi-view WOW64 fallback order
    const wxString missingRoot = temp.subPath("NonExistentFirebird");
    ok = check(
        resolveWindowsIsqlExecutable("", { "", missingRoot, fb25Root, fb5Root }) == fb25Isql,
        "Falls through missing WOW64 registry views to first existing installation") && ok;

    // 4. Empty or relative paths must never pick up isql.exe from CWD
    const wxString cwdTrap = temp.subPath("cwd_trap");
    ok = check(touchFile(cwdTrap + sep + "isql.exe"), "Create CWD trap isql.exe") && ok;
    ok = check(touchFile(cwdTrap + sep + "bin" + sep + "isql.exe"),
        "Create CWD trap bin/isql.exe") && ok;

    const wxString origCwd = wxGetCwd();
    ok = check(wxSetWorkingDirectory(cwdTrap), "Switch CWD to trap directory") && ok;
    ok = check(
        resolveWindowsIsqlExecutable("", { "", "   ", ".", "bin" }) == "isql",
        "Empty and relative registry paths ignore CWD binaries and fall back to 'isql'") && ok;
    ok = check(
        resolveWindowsIsqlExecutable("fbclient.dll", {}) == "isql",
        "Relative clientLibrary name ignores CWD binaries and falls back to 'isql'") && ok;
    wxSetWorkingDirectory(origCwd);

    // 5. Configured clientLibrary takes precedence over registry DefaultInstance
    const wxString customFb = temp.subPath("Custom_FB_4_0");
    const wxString customIsql = customFb + sep + "isql.exe";
    const wxString customClient = customFb + sep + "fbclient.dll";
    ok = check(touchFile(customIsql) && touchFile(customClient),
        "Create custom Firebird installation with fbclient.dll and isql.exe") && ok;

    ok = check(
        resolveWindowsIsqlExecutable(customClient, { fb5Root }) == customIsql,
        "Database clientLibrary directory takes precedence over DefaultInstance") && ok;

    // 32-bit WOW64\fbclient.dll inside a 64-bit Firebird installation
    const wxString wow64Client = customFb + sep + "WOW64" + sep + "fbclient.dll";
    ok = check(touchFile(wow64Client), "Create WOW64/fbclient.dll") && ok;
    ok = check(
        resolveWindowsIsqlExecutable(wow64Client, { fb5Root }) == customIsql,
        "WOW64/fbclient.dll resolves parent Firebird root isql.exe") && ok;

    // Arbitrary parent directory must not be climbed when client-only folder lacks isql.exe
    const wxString parentTrap = temp.subPath("unrelated_parent");
    const wxString clientOnly = parentTrap + sep + "client_only" + sep + "fbclient.dll";
    ok = check(touchFile(parentTrap + sep + "isql.exe") && touchFile(clientOnly),
        "Create unrelated parent trap isql.exe and client_only/fbclient.dll") && ok;
    ok = check(
        resolveWindowsIsqlExecutable(clientOnly, { fb5Root }) == fb5Isql,
        "Client-only subdirectory does not climb into arbitrary parent directory") && ok;

    // 6. Windows cmd.exe command-line formatting (/s /k outer quotes + argument quoting)
    {
        wxString cmd = buildWindowsIsqlTerminalCommand(
            "C:\\Program Files\\Firebird\\Firebird_5_0\\isql.exe",
            "SYSDBA",
            "masterkey",
            "",
            "localhost:C:\\Program Files\\Firebird\\examples\\empbuild\\employee.fdb");
        wxString expected =
            "cmd.exe /s /k \"\"C:\\Program Files\\Firebird\\Firebird_5_0\\isql.exe\""
            " -u SYSDBA -p masterkey"
            " \"localhost:C:\\Program Files\\Firebird\\examples\\empbuild\\employee.fdb\"\"";
        ok = check(cmd == expected,
            "Quotes Program Files isql.exe and wraps full command for cmd.exe /s /k") && ok;
    }

    {
        wxString cmd = buildWindowsIsqlTerminalCommand(
            "C:\\Program Files (x86)\\Firebird\\Firebird_2_5\\bin\\isql.exe",
            "SYSDBA",
            "p@ss&word (1)",
            "\"My Role\"",
            "127.0.0.1/3050:C:\\db dir\\test.fdb");
        wxString expected =
            "cmd.exe /s /k \"\"C:\\Program Files (x86)\\Firebird\\Firebird_2_5\\bin\\isql.exe\""
            " -u SYSDBA -p \"p@ss&word (1)\" -role \"\"\"My Role\"\"\""
            " \"127.0.0.1/3050:C:\\db dir\\test.fdb\"\"";
        ok = check(cmd == expected,
            "Quotes Program Files (x86), cmd metacharacters in password, and dialect-3 quoted role") && ok;
    }

    {
        wxString cmd = buildWindowsIsqlTerminalCommand(
            "isql", "", "", "", "localhost:employee");
        wxString expected =
            "cmd.exe /s /k \"isql \"localhost:employee\"\"";
        ok = check(cmd == expected,
            "Preserves bare 'isql' fallback and omits empty credential switches") && ok;
    }

    return ok ? 0 : 1;
}
