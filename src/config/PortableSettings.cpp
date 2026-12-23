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

#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filename.h>

#include "config/PortableSettings.h"

namespace
{

const wxString settingsFiles[] = { "fr_databases.conf", "fr_settings.conf" };
const wxString settingsDirs[] = { "history", "code-templates", "sys-templates",
    "xml-styles" };

wxString joinPath(const wxString& dir, const wxString& name)
{
    if (dir.empty())
        return name;
    wxString base(dir);
    while (base.length() > 1 && wxFileName::IsPathSeparator(base.Last()))
        base.RemoveLast();
    if (wxFileName::IsPathSeparator(base.Last()))
        return base + name;
    return base + wxFileName::GetPathSeparator() + name;
}

bool hasSettings(const wxString& dir)
{
    for (const wxString& name : settingsFiles)
    {
        if (wxFileExists(joinPath(dir, name)))
            return true;
    }
    return false;
}

bool copyDirectory(const wxString& source, const wxString& target)
{
    if (!wxDirExists(target) && !wxMkdir(target))
        return false;
    wxDir dir(source);
    if (!dir.IsOpened())
        return false;

    bool ok = true;
    wxString name;
    for (bool found = dir.GetFirst(&name, wxEmptyString,
        wxDIR_FILES | wxDIR_HIDDEN); found; found = dir.GetNext(&name))
    {
        const wxString targetFile(joinPath(target, name));
        if (!wxFileExists(targetFile))
            ok = wxCopyFile(joinPath(source, name), targetFile, false) && ok;
    }
    for (bool found = dir.GetFirst(&name, wxEmptyString,
        wxDIR_DIRS | wxDIR_HIDDEN); found; found = dir.GetNext(&name))
    {
        ok = copyDirectory(joinPath(source, name), joinPath(target, name)) && ok;
    }
    return ok;
}

} // namespace

wxString PortableSettings::findDataDir(const wxString& appDir)
{
    const wxString dataDir(joinPath(appDir, "data"));
    if (wxDirExists(dataDir) && wxFileName::IsDirWritable(dataDir))
        return dataDir;
    return wxEmptyString;
}

bool PortableSettings::canCopySettings(const wxString& sourceDir,
    const wxString& targetDir)
{
    return hasSettings(sourceDir) && !hasSettings(targetDir);
}

bool PortableSettings::copySettings(const wxString& sourceDir,
    const wxString& targetDir)
{
    bool ok = true;
    for (const wxString& name : settingsDirs)
    {
        const wxString source(joinPath(sourceDir, name));
        if (wxDirExists(source))
            ok = copyDirectory(source, joinPath(targetDir, name)) && ok;
    }
    if (!ok)
        return false;

    // These come last and only together, see canCopySettings()
    for (const wxString& name : settingsFiles)
    {
        const wxString source(joinPath(sourceDir, name));
        if (wxFileExists(source)
            && !wxCopyFile(source, joinPath(targetDir, name), false))
        {
            ok = false;
        }
    }
    if (!ok)
    {
        for (const wxString& name : settingsFiles)
        {
            const wxString target(joinPath(targetDir, name));
            if (wxFileExists(target))
                wxRemoveFile(target);
        }
    }
    return ok;
}

void PortableSettings::markInitialized(const wxString& targetDir)
{
    if (hasSettings(targetDir))
        return;
    const wxString settingsPath(joinPath(targetDir, "fr_settings.conf"));
    wxFFile file(settingsPath, "a");
}
