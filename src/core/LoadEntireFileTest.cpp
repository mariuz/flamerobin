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

#include <clocale>
#include <iostream>
#include <string>

#include <wx/wx.h>
#include <wx/file.h>
#include <wx/filename.h>

#include "core/StringUtils.h"

namespace
{
wxString loadBytes(const std::string& bytes)
{
    wxString path = wxFileName::CreateTempFileName("fr_load_test");
    {
        wxFile f(path, wxFile::write);
        f.Write(bytes.data(), bytes.length());
    }
    wxString s = loadEntireFile(wxFileName(path));
    wxRemoveFile(path);
    return s;
}

bool check(bool condition, const char* testName)
{
    if (!condition)
        std::cerr << "FAILED: " << testName << "\n";
    return condition;
}
}

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    // "What's new" was blank when the locale did not use UTF-8
    std::setlocale(LC_ALL, "C");

    bool ok = true;
    ok = check(loadBytes("") == "", "empty file") && ok;
    ok = check(loadBytes("plain\ntext") == "plain\ntext", "ASCII file") && ok;
    ok = check(loadBytes("a \xE2\x86\x92 b")
        == wxString::FromUTF8("a \xE2\x86\x92 b"), "UTF-8 file") && ok;
    // not valid as UTF-8, the text must not get lost
    wxString latin1 = loadBytes("caf\xE9 menu");
    ok = check(latin1.StartsWith("caf") && latin1.EndsWith(" menu"),
        "file in another encoding") && ok;

    if (ok)
        std::cout << "All loadEntireFile tests PASSED.\n";
    return ok ? 0 : 1;
}
