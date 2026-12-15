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

// Tests for portable settings (issue #833)

#include <iostream>

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/init.h>
#include <wx/utils.h>

#include "config/Config.h"
#include "config/PortableSettings.h"

static bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName << "\n";
    return condition;
}

static wxString sep()
{
    return wxFileName::GetPathSeparator();
}

static void writeFile(const wxString& path, const wxString& content)
{
    wxFileName::Mkdir(wxFileName(path).GetPath(), wxS_DIR_DEFAULT,
        wxPATH_MKDIR_FULL);
    wxFFile file(path, "w");
    file.Write(content);
}

static wxString readFile(const wxString& path)
{
    wxString content;
    if (wxFileExists(path))
    {
        wxFFile file(path, "r");
        file.ReadAll(&content);
    }
    return content;
}

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
        return 1;

    const wxString root(wxFileName::GetTempDir() + sep()
        + wxString::Format("fr_portable_test_%lu", wxGetProcessId()));
    const wxString app(root + sep() + "app");
    const wxString source(root + sep() + "source");
    wxFileName::Mkdir(app, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxFileName::Mkdir(source, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    bool ok = true;

    using namespace PortableSettings;
    ok = check(findDataDir(app).empty(), "no data folder: not portable") && ok;
    const wxString data(app + sep() + "data");
    writeFile(data + sep() + "readme.txt", "readme");
    ok = check(findDataDir(app) == data, "data folder is found") && ok;
    ok = check(findDataDir(app + sep()) == data,
        "trailing separator on appDir does not double path separators") && ok;

    ok = check(!canCopySettings(source, data), "nothing to copy") && ok;
    writeFile(source + sep() + "fr_settings.conf", "settings");
    writeFile(source + sep() + "fr_databases.conf", "databases");
    writeFile(source + sep() + "history" + sep() + "db1", "history");
    writeFile(source + sep() + "xml-styles" + sep() + "stylers.xml", "style");
    writeFile(source + sep() + "crashes" + sep() + "dump", "dump");
    ok = check(canCopySettings(source, data), "settings can be copied") && ok;

    // Declining to copy initializes data/ so it won't prompt again even before
    // settings are saved.
    const wxString declinedData(root + sep() + "declined_data");
    wxFileName::Mkdir(declinedData, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    ok = check(canCopySettings(source, declinedData),
        "fresh portable dir can copy before declining") && ok;
    markInitialized(declinedData);
    ok = check(!canCopySettings(source, declinedData),
        "declining copy marks portable dir initialized") && ok;

    ok = check(copySettings(source, data), "settings are copied") && ok;
    ok = check(readFile(data + sep() + "fr_settings.conf") == "settings"
        && readFile(data + sep() + "fr_databases.conf") == "databases"
        && readFile(data + sep() + "history" + sep() + "db1") == "history"
        && readFile(data + sep() + "xml-styles" + sep() + "stylers.xml") == "style",
        "all copied files have the right content") && ok;
    ok = check(!wxDirExists(data + sep() + "crashes"),
        "other files are not copied") && ok;
    ok = check(readFile(source + sep() + "fr_settings.conf") == "settings",
        "the original settings are kept") && ok;
    ok = check(!canCopySettings(source, data),
        "existing settings are not replaced") && ok;

    FRConfig cfg;
    cfg.setHomePath(app);
    cfg.setUserHomePath(data);
    ok = check(cfg.getXmlStylesPath() == data + sep() + "xml-styles" + sep(),
        "custom styles are read from the user home path") && ok;
    cfg.setUserHomePath(data + sep());
    ok = check(cfg.getUserHomePath() == data + sep(),
        "setUserHomePath with trailing separator does not double it") && ok;
    wxFileName::Rmdir(data + sep() + "xml-styles", wxPATH_RMDIR_RECURSIVE);
    ok = check(cfg.getXmlStylesPath() == app + sep() + "xml-styles" + sep(),
        "default styles are read from the home path") && ok;

    wxFileName::Rmdir(root, wxPATH_RMDIR_RECURSIVE);
    return ok ? 0 : 1;
}
