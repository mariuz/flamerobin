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

#include <wx/dir.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/image.h>
#include <wx/mstream.h>
#include <wx/settings.h>

#include "config/Config.h"
#include "core/ArtProvider.h"
#include "gui/FRStyleManager.h"

#include "core/EmbeddedSVGs.h"

wxBitmap ArtProvider::CreateBitmap(const wxArtID& id,
    const wxArtClient& client, const wxSize& size)
{
    // Implementation is in CreateBitmapBundle
    return CreateBitmapBundle(id, client, size).GetBitmap(size);
}

namespace {
wxString getSVGFileName(const wxArtID& id)
{
    static const std::map<wxString, wxString> svgNameMap = {
        { ART_ExecuteSqlFrame, "sqlicon" },
        { ART_DatabaseServer, "server" },
        { ART_Server, "server" },
        { ART_DBTrigger, "trigger" },
        { ART_DBTriggers, "trigger" },
        { ART_DMLTrigger, "trigger" },
        { ART_DMLTriggers, "trigger" },
        { ART_DDLTrigger, "trigger" },
        { ART_DDLTriggers, "trigger" },
        { ART_CharacterSets, "characterset" },
        { ART_Collations, "collation" },
        { ART_Computed, "function" },
        { ART_ForeignKey, "fk" },
        { ART_PrimaryKey, "pk" },
        { ART_PrimaryAndForeignKey, "pkfk" },
        { ART_GlobalTemporary, "table" },
        { ART_GlobalTemporaries, "table" },
        { ART_History, "history" },
        { ART_ShowProfiler, "history" },
        { ART_Object, "package" },
        { ART_Output, "go_back" },
        { ART_ParameterOutput, "go_back" },
        { ART_ParameterInput, "go_forward" },
        { ART_Input, "go_forward" },
        { ART_Packages, "package" },
        { ART_Publication, "table" },
        { ART_Publications, "tables" },
        { ART_Replication, "database" },
        { ART_Role, "role" },
        { ART_Roles, "role" },
        { ART_SystemRole, "role" },
        { ART_SystemRoles, "role" },
        { ART_Root, "home" },
        { ART_ShowExecutionPlan, "plan" },
        { ART_Explain, "plan" },
        { ART_SystemIndex, "index" },
        { ART_SystemIndices, "indices" },
        { ART_SystemDomain, "domain" },
        { ART_SystemDomains, "domains" },
        { ART_SystemPackage, "package" },
        { ART_SystemPackages, "package" },
        { ART_SystemTable, "table" },
        { ART_SystemTables, "tables" },
        { ART_UDF, "function" },
        { ART_UDFs, "functions" },
        { ART_User, "user" },
        { ART_Users, "user" },
        { ART_DeleteRow, "redx" },
        { ART_InsertRow, "new" },
        { ART_ToggleView, "toggleview" },
    };

    auto it = svgNameMap.find(id);
    if (it != svgNameMap.end())
        return it->second;

    wxString name = id.Lower();
    if (name.Left(4) == "art_")
        name = name.Mid(4);
    else if (name.Left(6) == "wxart_")
        name = name.Mid(6);
    return name;
}

const char* findEmbeddedSvg(const wxArtID& id, bool isDarkMode)
{
    // Special case for FlameRobin icon: pick light vs dark SVG variant.
    if (id == ART_FlameRobin)
        return isDarkMode ? svg_flamerobin_dark : svg_flamerobin;

    static const std::map<wxString, const char*> embeddedSvgMap = {
        { ART_ExecuteSqlFrame, svg_sqlicon },
        { wxART_NEW, svg_new },
        { wxART_FILE_OPEN, svg_file_open },
        { wxART_FILE_SAVE, svg_file_save },
        { wxART_FILE_SAVE_AS, svg_file_save_as },
        { wxART_GO_BACK, svg_go_back },
        { wxART_GO_FORWARD, svg_go_forward },
        { ART_Backup, svg_backup },
        { ART_CharacterSet, svg_characterset },
        { ART_CharacterSets, svg_characterset },
        { ART_Column, svg_column },
        { ART_Collation, svg_collation },
        { ART_Collations, svg_collation },
        { ART_CommitTransaction, svg_committransaction },
        { ART_Computed, svg_function },
        { ART_DatabaseConnected, svg_database_connected },
        { ART_DatabaseDisconnected, svg_database_disconnected },
        { ART_DatabaseServer, svg_server },
        { ART_Server, svg_server },
        { ART_DBTrigger, svg_trigger },
        { ART_DBTriggers, svg_trigger },
        { ART_DMLTrigger, svg_trigger },
        { ART_DMLTriggers, svg_trigger },
        { ART_DDLTrigger, svg_trigger },
        { ART_DDLTriggers, svg_trigger },
        { ART_Domain, svg_domain },
        { ART_Domains, svg_domain },
        { ART_Exception, svg_exception },
        { ART_Exceptions, svg_exception },
        { ART_ExecuteStatement, svg_executestatement },
        { ART_CancelExecution, svg_cancelexecution },
        { ART_ForeignKey, svg_fk },
        { ART_Function, svg_function },
        { ART_Functions, svg_functions },
        { ART_Generator, svg_generator },
        { ART_Generators, svg_generators },
        { ART_GlobalTemporary, svg_table },
        { ART_GlobalTemporaries, svg_table },
        { ART_History, svg_history },
        { ART_ShowProfiler, svg_history },
        { ART_Object, svg_package },
        { ART_Output, svg_go_back },
        { ART_ParameterOutput, svg_go_back },
        { ART_ParameterInput, svg_go_forward },
        { ART_Input, svg_go_forward },
        { ART_PrimaryAndForeignKey, svg_pkfk },
        { ART_PrimaryKey, svg_pk },
        { ART_Package, svg_package },
        { ART_Packages, svg_package },
        { ART_Procedure, svg_procedure },
        { ART_Procedures, svg_procedures },
        { ART_Publication, svg_table },
        { ART_Publications, svg_tables },
        { ART_Replication, svg_database },
        { ART_Role, svg_role },
        { ART_Roles, svg_role },
        { ART_SystemRole, svg_role },
        { ART_SystemRoles, svg_role },
        { ART_RollbackTransaction, svg_rollbacktransaction },
        { ART_Root, svg_home },
        { ART_ShowExecutionPlan, svg_plan },
        { ART_Explain, svg_plan },
        { ART_SystemIndex, svg_index },
        { ART_SystemIndices, svg_indices },
        { ART_SystemDomain, svg_domain },
        { ART_SystemDomains, svg_domains },
        { ART_SystemPackage, svg_package },
        { ART_SystemPackages, svg_package },
        { ART_SystemTable, svg_table },
        { ART_SystemTables, svg_tables },
        { ART_Table, svg_table },
        { ART_Tables, svg_tables },
        { ART_Trigger, svg_trigger },
        { ART_Triggers, svg_triggers },
        { ART_UDF, svg_function },
        { ART_UDFs, svg_functions },
        { ART_User, svg_user },
        { ART_Users, svg_user },
        { ART_View, svg_view },
        { ART_Views, svg_views },
        { ART_Index, svg_index },
        { ART_Indices, svg_indices },
        { ART_DeleteRow, svg_redx },
        { ART_InsertRow, svg_new },
        { ART_ToggleView, svg_toggleview },
    };

    auto it = embeddedSvgMap.find(id);
    return (it != embeddedSvgMap.end()) ? it->second : nullptr;
}
} // namespace

wxBitmapBundle ArtProvider::loadBitmapBundleFromFile(const wxArtID& id,
    const wxSize& defaultSize, const wxString& imagesPath,
    bool useClassic, bool isDarkMode)
{
    if (!wxDirExists(imagesPath))
        return wxBitmapBundle();

    wxString name = getSVGFileName(id);
    wxString folder = useClassic ? "svg_classic/" : "svg/";
    wxString folderPath = imagesPath + folder;

    if (wxDirExists(folderPath))
    {
        if (isDarkMode)
        {
            wxFileName svgDark(folderPath + name + "_dark.svg");
            if (svgDark.FileExists())
                return wxBitmapBundle::FromSVGFile(svgDark.GetFullPath(), defaultSize);
        }
        wxFileName svgName(folderPath + name + ".svg");
        if (svgName.FileExists())
            return wxBitmapBundle::FromSVGFile(svgName.GetFullPath(), defaultSize);
    }

    if (useClassic)
    {
        wxString svgFallbackPath = imagesPath + "svg/";
        if (wxDirExists(svgFallbackPath))
        {
            if (isDarkMode)
            {
                wxFileName svgDark(svgFallbackPath + name + "_dark.svg");
                if (svgDark.FileExists())
                    return wxBitmapBundle::FromSVGFile(svgDark.GetFullPath(), defaultSize);
            }
            wxFileName svgName(svgFallbackPath + name + ".svg");
            if (svgName.FileExists())
                return wxBitmapBundle::FromSVGFile(svgName.GetFullPath(), defaultSize);
        }
    }

    // Fallback to existing loadBitmapFromFile for individual raster files
    // only when the images directory actually contains raster image files.
    if (!directoryHasRasterFiles(imagesPath))
        return wxBitmapBundle();

    wxBitmap bmp16 = loadBitmapFromFile(id, wxSize(16, 16), imagesPath);
    wxBitmap bmp24 = loadBitmapFromFile(id, wxSize(24, 24), imagesPath);
    wxBitmap bmp32 = loadBitmapFromFile(id, wxSize(32, 32), imagesPath);

    wxVector<wxBitmap> bitmaps;
    if (bmp16.IsOk()) bitmaps.push_back(bmp16);
    if (bmp24.IsOk()) bitmaps.push_back(bmp24);
    if (bmp32.IsOk()) bitmaps.push_back(bmp32);

    if (!bitmaps.empty())
        return wxBitmapBundle::FromBitmaps(bitmaps);

    return wxBitmapBundle();
}

wxBitmapBundle ArtProvider::CreateBitmapBundle(const wxArtID& id,
    const wxArtClient& client, const wxSize& size)
{
    wxSize defaultSize(16, 16);
    if (size.x > 0 && size.y > 0)
    {
        defaultSize = size;
    }
    else
    {
#ifdef __WXGTK3__
        // a toolbar takes its size from the default size of the bundles, so this
        // has to follow the hint of the client (24 for a GTK3 toolbar)
        const wxSize hint = wxArtProvider::GetSizeHint(client);
        if (hint.x > defaultSize.x && hint.y > defaultSize.y)
            defaultSize = hint;
#endif
    }

    const bool useClassic = config().getClassicIcons();
    const bool isDarkMode = FRStyleManager::isEffectivelyDark();
    const wxString imagesPath = config().getImagesPath();

    const BundleCacheKey key{
        id, defaultSize.x, defaultSize.y, isDarkMode, useClassic, imagesPath
    };
    auto cacheIt = bundleCacheM.find(key);
    if (cacheIt != bundleCacheM.end())
        return cacheIt->second;

    wxBitmapBundle bundle = loadBitmapBundleFromFile(
        id, defaultSize, imagesPath, useClassic, isDarkMode);
    if (!bundle.IsOk())
    {
        if (const char* svgData = findEmbeddedSvg(id, isDarkMode))
            bundle = wxBitmapBundle::FromSVG(svgData, defaultSize);
    }

    bundleCacheM.emplace(key, bundle);
    return bundle;
}

bool ArtProvider::directoryHasRasterFiles(const wxString& imagesPath)
{
    auto it = hasRasterFilesCacheM.find(imagesPath);
    if (it != hasRasterFilesCacheM.end())
        return it->second;

    bool found = false;
    wxDir dir(imagesPath);
    if (dir.IsOpened())
    {
        wxString fname;
        for (bool cont = dir.GetFirst(&fname, wxEmptyString, wxDIR_FILES);
            cont; cont = dir.GetNext(&fname))
        {
            wxString lower = fname.Lower();
            if (lower.EndsWith(".png") || lower.EndsWith(".xpm")
                || lower.EndsWith(".bmp"))
            {
                found = true;
                break;
            }
        }
    }

    hasRasterFilesCacheM.emplace(imagesPath, found);
    return found;
}

wxBitmap ArtProvider::loadBitmapFromFile(const wxArtID& id, wxSize size,
    const wxString& imagesPath)
{
    wxString name(id.Lower());
    if (name.substr(0, 4) == "art_")
        name.erase(0, 4);
    if (size == wxDefaultSize)
        size = wxSize(32, 32);
    wxFileName fname(imagesPath + name
        + wxString::Format("_%dx%d", size.GetWidth(), size.GetHeight()));

    static const char* const imgExts[] = { "png", "xpm", "bmp" };

    for (const char* ext : imgExts)
    {
        fname.SetExt(ext);
        wxLogDebug("Trying to load image file \"%s\"",
            fname.GetFullPath().c_str());
        if (fname.FileExists())
        {
            wxImage img(fname.GetFullPath());
            if (img.IsOk() && wxSize(img.GetWidth(), img.GetHeight()) == size)
                return wxBitmap(img);
        }
    }

    return wxNullBitmap;
}

