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

// Regression test for PR #857: ArtProvider::CreateBitmapBundle must pass the
// resolved defaultSize (client hint on GTK3 or explicit caller size) to both
// embedded SVGs and external SVG files loaded from share/flamerobin/images/.

#include <cstdlib>
#include <iostream>

#include <wx/wx.h>
#include <wx/artprov.h>
#include <wx/filename.h>

#include "config/Config.h"
#include "core/ArtProvider.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

bool hasDisplay()
{
#ifdef __WXGTK__
    const char* x11 = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    return (x11 && *x11) || (wayland && *wayland);
#else
    return true;
#endif
}

bool testArtProviderBundleSizes()
{
    bool ok = true;

    const wxString tempBase = wxFileName::GetTempDir() +
        wxFileName::GetPathSeparator() +
        wxString::Format("fr_art_test_%lu",
            static_cast<unsigned long>(wxGetProcessId()));
    const wxString emptyHome = tempBase + wxFileName::GetPathSeparator() + "empty";
    const wxString fileHome = tempBase + wxFileName::GetPathSeparator() + "files";
    const wxString svgDir = fileHome + wxFileName::GetPathSeparator() +
        "images" + wxFileName::GetPathSeparator() + "svg";
    wxFileName::Mkdir(emptyHome, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    wxFileName::Mkdir(svgDir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);

    const wxString settingsFile = tempBase + wxFileName::GetPathSeparator() +
        "fr_settings.conf";
    config().setUserHomePath(tempBase);
    config().setConfigFileName(wxFileName(settingsFile));

    // Write a minimal external SVG file matching installed share/flamerobin/images/svg/table.svg
    const wxString tableSvgPath = svgDir + wxFileName::GetPathSeparator() + "table.svg";
    {
        wxFile f(tableSvgPath, wxFile::write);
        f.Write("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\">"
                "<rect width=\"16\" height=\"16\" fill=\"#336699\"/></svg>");
    }

    wxArtProvider::Push(new ArtProvider);

    // 1. Embedded SVG path (no images/svg on disk)
    config().setHomePath(emptyHome);
    const wxBitmapBundle embeddedExplicit =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_OTHER, wxSize(28, 28));
    ok = check(embeddedExplicit.IsOk() &&
        embeddedExplicit.GetDefaultSize() == wxSize(28, 28),
        "embedded SVG bundle honours explicit requested size") && ok;

    // Different wxArtClient bypasses wxArtProvider's internal (client, id, size)
    // cache and exercises ArtProvider's own bundle cache directly.
    const wxBitmapBundle embeddedCrossClient =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_MENU, wxSize(28, 28));
    ok = check(embeddedCrossClient.IsSameAs(embeddedExplicit),
        "ArtProvider cache reuses bundle across different wxArtClient values") && ok;

    const wxBitmapBundle embeddedToolbar =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_TOOLBAR);
    ok = check(embeddedToolbar.IsOk(),
        "embedded SVG toolbar bundle is valid") && ok;

    // 2. Installed SVG file path (share/flamerobin/images/svg/table.svg exists)
    // Use wxART_FRAME_ICON / wxART_BUTTON so wxArtProvider's internal cache
    // doesn't return the emptyHome entry cached under wxART_OTHER.
    config().setHomePath(fileHome);
    const wxBitmapBundle fileExplicit =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_FRAME_ICON, wxSize(28, 28));
    ok = check(fileExplicit.IsOk() &&
        fileExplicit.GetDefaultSize() == wxSize(28, 28),
        "installed SVG file bundle honours explicit requested size") && ok;

    ok = check(!fileExplicit.IsSameAs(embeddedExplicit),
        "changing homePath partitions ArtProvider bundle cache key") && ok;

    const wxBitmapBundle fileCrossClient =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_BUTTON, wxSize(28, 28));
    ok = check(fileCrossClient.IsSameAs(fileExplicit),
        "ArtProvider cache hits for file-backed bundle across wxArtClient values") && ok;

    const wxBitmapBundle fileDifferentSize =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_FRAME_ICON, wxSize(20, 20));
    ok = check(fileDifferentSize.IsOk() &&
        fileDifferentSize.GetDefaultSize() == wxSize(20, 20) &&
        !fileDifferentSize.IsSameAs(fileExplicit),
        "different requested size gets distinct cached bundle") && ok;

    const wxBitmapBundle pkfkBundle =
        wxArtProvider::GetBitmapBundle(ART_PrimaryAndForeignKey, wxART_OTHER, wxSize(16, 16));
    ok = check(pkfkBundle.IsOk() && pkfkBundle.GetDefaultSize() == wxSize(16, 16),
        "embedded SVG lookup map resolves ART_PrimaryAndForeignKey") && ok;

    const wxBitmapBundle fileToolbar =
        wxArtProvider::GetBitmapBundle(ART_Table, wxART_TOOLBAR);
    ok = check(fileToolbar.IsOk() &&
        fileToolbar.GetDefaultSize() == embeddedToolbar.GetDefaultSize(),
        "installed SVG file toolbar bundle matches embedded SVG toolbar default size")
        && ok;

#ifdef __WXGTK3__
    const wxSize toolbarHint = wxArtProvider::GetSizeHint(wxART_TOOLBAR);
    if (toolbarHint.x > 16 && toolbarHint.y > 16)
    {
        ok = check(fileToolbar.GetDefaultSize() == toolbarHint,
            "GTK3 toolbar SVG bundle uses wxArtProvider toolbar size hint") && ok;
    }
#endif

    wxRemoveFile(tableSvgPath);
    if (wxFileExists(settingsFile))
        wxRemoveFile(settingsFile);
    wxRmdir(svgDir);
    wxRmdir(fileHome + wxFileName::GetPathSeparator() + "images");
    wxRmdir(fileHome);
    wxRmdir(emptyHome);
    wxRmdir(tempBase);
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    if (!hasDisplay())
    {
        std::cout << "  SKIPPED: no display, GUI art provider can't be initialized\n";
        return 0;
    }
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv))
    {
        std::cerr << "Failed to initialize the GUI.\n";
        return 1;
    }
    delete wxLog::SetActiveTarget(new wxLogStderr());

    const bool ok = testArtProviderBundleSizes();

    wxEntryCleanup();
    return ok ? 0 : 1;
}
