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

#ifndef FR_ISQLLAUNCHER_H
#define FR_ISQLLAUNCHER_H

#include <vector>

#include <wx/string.h>

// Resolves the Firebird isql executable path on Windows:
// 1. Checks the configured client library directory (and its bin subdirectory,
//    or parent installation directory when located under WOW64/lib/x86/x64).
// 2. Checks candidate Firebird installation directories (e.g. DefaultInstance
//    from the Windows Registry and %FIREBIRD%), probing both <dir>\isql.exe
//    and <dir>\bin\isql.exe.
// 3. Falls back to "isql" so PATH lookup still works if nothing is found.
// Empty or relative paths are ignored so the current working directory is
// never searched implicitly.
wxString resolveWindowsIsqlExecutable(
    const wxString& clientLibrary,
    const std::vector<wxString>& candidateInstanceDirs,
    const wxString& exeName = "isql.exe");

#if defined(__WXMSW__)
// Queries HKLM\Software\Firebird Project\Firebird Server\Instances ->
// DefaultInstance across WOW64 registry views (Default, 64-bit, 32-bit)
// without triggering wxLogSysError popups when absent, followed by %FIREBIRD%.
std::vector<wxString> queryWindowsFirebirdInstanceDirs();
#endif

// Formats a Windows cmd.exe invocation ("cmd.exe /s /k \"...\"") that preserves
// quoted executable paths (such as "C:\Program Files (x86)\...\isql.exe")
// alongside quoted connection and credential arguments.
wxString buildWindowsIsqlTerminalCommand(
    const wxString& isqlExecutable,
    const wxString& user,
    const wxString& password,
    const wxString& role,
    const wxString& connectionString);

#endif // FR_ISQLLAUNCHER_H
