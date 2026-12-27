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

#include <map>
#include <vector>

#include <wx/clipbrd.h>
#include <wx/file.h>
#include <wx/filedlg.h>
#include <wx/platform.h>
#include <wx/wxhtml.h>
#include <wx/stdpaths.h>
#include <wx/filename.h>
#include <wx/settings.h>
#include <wx/regex.h>
#include <wx/base64.h>

#include "core/URIProcessor.h"
#include "core/FRError.h"
#include "config/Config.h"
#include "gui/FRStyleManager.h"
#include "gui/controls/PrintableHtmlWindow.h"

wxDEFINE_EVENT(frEVT_HTML_SWITCH_TAB, wxCommandEvent);

enum {
    CmdShowDevTools = wxID_HIGHEST + 1
};

#ifdef _DEBUG
    enum { CmdCopyAllHtml = wxID_HIGHEST + 2 };
#endif

HtmlPrinter::HtmlPrinter()
{
    prnM = new wxHtmlEasyPrinting(_("Printing"));
}

wxHtmlEasyPrinting *HtmlPrinter::getHEP()
{
    static HtmlPrinter instance;
    return instance.prnM;
}

HtmlPrinter::~HtmlPrinter()
{
    delete prnM;
    prnM = 0;
}

//! PrintableHtmlWindow class
PrintableHtmlWindow::PrintableHtmlWindow(wxWindow* parent, wxWindowID id)
    : wxPanel(parent, id)
{
#if wxUSE_WEBVIEW
#ifdef __WXMSW__
    if (wxWebView::IsBackendAvailable(wxWebViewBackendEdge))
    {
        webViewM = wxWebView::New(this, wxID_ANY, wxWebViewDefaultURLStr,
            wxDefaultPosition, wxDefaultSize, wxWebViewBackendEdge);
    }
    else if (wxWebView::IsBackendAvailable(wxWebViewBackendIE))
    {
        webViewM = wxWebView::New(this, wxID_ANY, wxWebViewDefaultURLStr,
            wxDefaultPosition, wxDefaultSize, wxWebViewBackendIE);
    }
    else
    {
        webViewM = wxWebView::New(this, wxID_ANY);
    }
#else
    webViewM = wxWebView::New(this, wxID_ANY);
#endif
#else
    webViewM = new wxHtmlWindow(this, wxID_ANY);
#endif
    wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(webViewM, 1, wxEXPAND);
    SetSizer(sizer);
    Layout();

    if (webViewM)
    {
#if wxUSE_WEBVIEW
#if wxCHECK_VERSION(3, 1, 5)
        webViewM->EnableAccessToDevTools(true);
#endif
        webViewM->Bind(wxEVT_WEBVIEW_NAVIGATING, &PrintableHtmlWindow::OnWebViewNavigating, this);
        webViewM->Bind(wxEVT_WEBVIEW_LOADED, &PrintableHtmlWindow::OnWebViewLoaded, this);
        webViewM->Bind(wxEVT_RIGHT_UP, &PrintableHtmlWindow::OnRightUp, this);
#else
        webViewM->Bind(wxEVT_HTML_LINK_CLICKED, &PrintableHtmlWindow::OnHtmlLinkClicked, this);
        webViewM->Bind(wxEVT_RIGHT_UP, &PrintableHtmlWindow::OnRightUp, this);
#endif
        webViewM->Bind(wxEVT_CHAR_HOOK, &PrintableHtmlWindow::OnCharHook, this);
        webViewM->Bind(wxEVT_KEY_DOWN, &PrintableHtmlWindow::OnKeyDown, this);
    }

    Bind(wxEVT_CHAR_HOOK, &PrintableHtmlWindow::OnCharHook, this);
    Bind(wxEVT_KEY_DOWN, &PrintableHtmlWindow::OnKeyDown, this);
}

PrintableHtmlWindow::~PrintableHtmlWindow()
{
    if (!tempFileM.IsEmpty() && wxFileExists(tempFileM))
    {
        wxRemoveFile(tempFileM);
    }
}

BEGIN_EVENT_TABLE(PrintableHtmlWindow, wxPanel)
    EVT_RIGHT_UP(PrintableHtmlWindow::OnRightUp)
    EVT_MENU(wxID_REFRESH, PrintableHtmlWindow::OnMenuRefresh)
    EVT_MENU(wxID_COPY, PrintableHtmlWindow::OnMenuCopy)
    #ifdef _DEBUG
        EVT_MENU(CmdCopyAllHtml, PrintableHtmlWindow::OnMenuCopyAllHtml)
    #endif
#if wxCHECK_VERSION(3, 3, 0) && wxUSE_WEBVIEW
    EVT_MENU(CmdShowDevTools, PrintableHtmlWindow::OnMenuShowDevTools)
#endif
    EVT_MENU(wxID_SAVE, PrintableHtmlWindow::OnMenuSave)
    EVT_MENU(wxID_PRINT, PrintableHtmlWindow::OnMenuPrint)
    EVT_MENU(wxID_PREVIEW, PrintableHtmlWindow::OnMenuPreview)
END_EVENT_TABLE()

void PrintableHtmlWindow::OnRightUp(wxMouseEvent& WXUNUSED(event))
{
    wxMenu m;
    m.Append(wxID_REFRESH, _("&Refresh\tCtrl+R"));
    m.AppendSeparator();
    m.Append(wxID_COPY, _("&Copy"));
    #ifdef _DEBUG
        m.AppendSeparator();
        m.Append(CmdCopyAllHtml, _("Copy &HTML code"));
    #endif
    m.AppendSeparator();
#if wxCHECK_VERSION(3, 3, 0) && wxUSE_WEBVIEW
    m.Append(CmdShowDevTools, _("Developer &Tools"));
    m.AppendSeparator();
#endif
    m.Append(wxID_SAVE, _("&Save as HTML file..."));
    m.Append(wxID_PREVIEW, _("Print pre&view..."));
    m.Append(wxID_PRINT, _("&Print..."));

#if wxUSE_WEBVIEW
    m.Enable(wxID_COPY, webViewM && webViewM->CanCopy());
#else
    m.Enable(wxID_COPY, webViewM != nullptr);
#endif
#if wxCHECK_VERSION(3, 3, 0) && wxUSE_WEBVIEW
    m.Enable(CmdShowDevTools, webViewM != nullptr);
#endif
    PopupMenu(&m, ScreenToClient(::wxGetMousePosition()));
}

void PrintableHtmlWindow::OnMenuRefresh(wxCommandEvent& WXUNUSED(event))
{
    wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_REFRESH);
    if (GetParent())
        GetParent()->ProcessWindowEvent(evt);
    else
        ProcessWindowEvent(evt);
}

void PrintableHtmlWindow::OnCharHook(wxKeyEvent& event)
{
    int key = event.GetKeyCode();
    int mods = event.GetModifiers();

    if ((key == WXK_F5 && (mods == wxMOD_NONE || mods == wxMOD_CONTROL || mods == wxMOD_CMD)) ||
        ((key == 'R' || key == 'r') && (mods == wxMOD_CMD || mods == wxMOD_CONTROL)))
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_REFRESH);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    else if (((key == 'W' || key == 'w') && (mods == wxMOD_CMD || mods == wxMOD_CONTROL)) ||
             (key == WXK_F4 && mods == wxMOD_CONTROL))
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_CLOSE_FRAME);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    else if ((key == WXK_TAB && (mods == wxMOD_RAW_CONTROL || mods == (wxMOD_RAW_CONTROL | wxMOD_SHIFT))) ||
             ((key == WXK_PAGEDOWN || key == WXK_PAGEUP) && mods == wxMOD_RAW_CONTROL))
    {
        bool forward = (key == WXK_TAB) ? (mods == wxMOD_RAW_CONTROL) : (key == WXK_PAGEDOWN);
        wxCommandEvent evt(frEVT_HTML_SWITCH_TAB, GetId());
        evt.SetEventObject(this);
        evt.SetInt(forward ? 1 : 0);
        if (GetParent() && GetParent()->ProcessWindowEvent(evt))
            return;
    }
    event.Skip();
}

void PrintableHtmlWindow::focusContent()
{
#if wxUSE_WEBVIEW
    pendingFocusM = true;
#endif
    if (webViewM)
        webViewM->SetFocus();
    else
        SetFocus();
}

void PrintableHtmlWindow::OnKeyDown(wxKeyEvent& event)
{
    OnCharHook(event);
}

wxString PrintableHtmlWindow::embedSvgIconsInHtml(const wxString& html)
{
    if (html.Find(".svg") == wxNOT_FOUND)
        return html;

    struct CachedSvgIcon
    {
        wxString fileName;
        wxString dataUri;
        wxString fileTripleSlash;
        wxString fileDoubleSlash;
        wxString forwardPath;
        wxString rawPathBackslash;
    };

    wxString templatesPath = config().getHtmlTemplatesPath();
    static std::map<wxString, std::vector<CachedSvgIcon>> iconCache;

    auto cacheIt = iconCache.find(templatesPath);
    if (cacheIt == iconCache.end())
    {
        wxString templatesPathForward = templatesPath;
        templatesPathForward.Replace("\\", "/");
        while (templatesPathForward.EndsWith("/"))
            templatesPathForward.RemoveLast();

        wxString rawBaseBackslash = templatesPath;
        if (!rawBaseBackslash.EndsWith("\\") && !rawBaseBackslash.EndsWith("/"))
            rawBaseBackslash += "\\";

        static const char* const svgFiles[] = {
            "ok2.svg", "ok.svg", "redx.svg", "drop.svg", "view.svg", "compute.svg"
        };

        std::vector<CachedSvgIcon> icons;
        icons.reserve(sizeof(svgFiles) / sizeof(svgFiles[0]));

        for (const char* iconName : svgFiles)
        {
            wxString iconFileName = wxString::FromUTF8(iconName);
            wxString iconPath = wxFileName(templatesPath, iconFileName).GetFullPath();

            wxFile f(iconPath, wxFile::read);
            if (!f.IsOpened())
                continue;

            wxFileOffset len = f.Length();
            if (len <= 0)
                continue;

            wxCharBuffer buf(len);
            if (f.Read(buf.data(), len) != len)
                continue;

            CachedSvgIcon entry;
            entry.fileName = iconFileName;
            entry.dataUri = "data:image/svg+xml;base64," + wxBase64Encode(buf.data(), len);
            entry.forwardPath = templatesPathForward + "/" + iconFileName;
            entry.fileTripleSlash = "file:///" + entry.forwardPath;
            entry.fileDoubleSlash = "file://" + entry.forwardPath;
            entry.rawPathBackslash = rawBaseBackslash + iconFileName;
            icons.push_back(std::move(entry));
        }

        cacheIt = iconCache.emplace(templatesPath, std::move(icons)).first;
    }

    wxString result = html;
    for (const CachedSvgIcon& icon : cacheIt->second)
    {
        if (result.Find(icon.fileName) == wxNOT_FOUND)
            continue;

        // Replace all variants of the icon URL pointing to this SVG:
        // 1. file:///path/to/templates/icon.svg
        // 2. file://path/to/templates/icon.svg
        // 3. /path/to/templates/icon.svg or C:/path/to/templates/icon.svg
        // 4. Raw template path with backslashes
        result.Replace(icon.fileTripleSlash, icon.dataUri);
        result.Replace(icon.fileDoubleSlash, icon.dataUri);
        result.Replace(icon.forwardPath, icon.dataUri);
        result.Replace(icon.rawPathBackslash, icon.dataUri);
    }

    return result;
}

wxString PrintableHtmlWindow::prepareHtmlForDisplay(const wxString& html)
{
    wxString processedHtml = html;

    // Convert templates path to a file:// URL format
    wxString templatesPath = config().getHtmlTemplatesPath();
    wxString templatesPathForward = templatesPath;
    templatesPathForward.Replace("\\", "/");

    if (!templatesPathForward.empty()
        && (processedHtml.Find(templatesPathForward) != wxNOT_FOUND
            || (templatesPath != templatesPathForward
                && processedHtml.Find(templatesPath) != wxNOT_FOUND)))
    {
        wxString fileUrl = templatesPathForward;
        if (!fileUrl.StartsWith("/"))
            fileUrl = "file:///" + fileUrl;
        else
            fileUrl = "file://" + fileUrl;

        // Standardize all template path separators in the HTML to forward slashes
        if (templatesPath != templatesPathForward)
            processedHtml.Replace(templatesPath, templatesPathForward);

        // Strip any existing file:// or file:/// prefixes to prevent double prefixing
        processedHtml.Replace("file:///" + templatesPathForward, templatesPathForward);
        processedHtml.Replace("file://" + templatesPathForward, templatesPathForward);

        // Convert all raw template paths to file:// URLs
        processedHtml.Replace(templatesPathForward, fileUrl);
    }

    // Embed SVG icons as data:image/svg+xml;base64 URIs so that Internet Explorer /
    // MSHTML webviews and systems without Edge WebView2 can reliably render SVG icons
    // without security zone blocks on local file:// SVG references in <img> tags.
    processedHtml = embedSvgIconsInHtml(processedHtml);

    // Search only a bounded prefix for <head> and </head> instead of calling
    // Lower() across the entire HTML document multiple times.
    constexpr wxString::size_type kHeadSearchLimit = 8192;
    wxString headPrefixLower = processedHtml.Left(kHeadSearchLimit).Lower();

    // Ensure X-UA-Compatible IE=edge is present in <head> for MSHTML/IE compatibility
    const wxString xUaCompatible = "\n<meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\">\n";
    wxString::size_type headTagPos = headPrefixLower.find("<head>");
    wxString::size_type headEndPos = headPrefixLower.find("</head>");
    if (headEndPos == wxString::npos && processedHtml.length() > kHeadSearchLimit)
    {
        wxString fullLower = processedHtml.Lower();
        if (headTagPos == wxString::npos)
            headTagPos = fullLower.find("<head>");
        headEndPos = fullLower.find("</head>");
        if (headTagPos != wxString::npos && !fullLower.Contains("x-ua-compatible"))
        {
            processedHtml.insert(headTagPos + 6, xUaCompatible);
            if (headEndPos != wxString::npos && headEndPos >= headTagPos + 6)
                headEndPos += xUaCompatible.length();
        }
    }
    else if (headTagPos != wxString::npos
        && !headPrefixLower.Contains("x-ua-compatible"))
    {
        processedHtml.insert(headTagPos + 6, xUaCompatible);
        if (headEndPos != wxString::npos && headEndPos >= headTagPos + 6)
            headEndPos += xUaCompatible.length();
    }

    // Construct and inject a modern, responsive CSS stylesheet
    bool isDark = FRStyleManager::isEffectivelyDark();
    wxString bgColor = isDark ? "#1e1e1e" : "#ffffff";
    wxString textColor = isDark ? "#e0e0e0" : "#2d3748";
    wxString borderColor = isDark ? "#3d3d3d" : "#e2e8f0";
    wxString headerBgColor = isDark ? "#2c2c3e" : "#edf2f7";
    wxString headerTextColor = isDark ? "#ffffff" : "#1a202c";
    wxString altRowBgColor = isDark ? "#252535" : "#f7fafc";
    wxString linkColor = isDark ? "#4a90e2" : "#3182ce";
    wxString linkHoverColor = isDark ? "#6ba4e8" : "#2b6cb0";

    wxString css = wxString::Format(
        "<style>\n"
        "html, body {\n"
        "    margin: 0 !important;\n"
        "    padding: 12px !important;\n"
        "    font-family: -apple-system, BlinkMacSystemFont, \"Segoe UI\", Roboto, Helvetica, Arial, sans-serif !important;\n"
        "    font-size: 13px !important;\n"
        "    line-height: 1.5 !important;\n"
        "    background-color: %s !important;\n"
        "    color: %s !important;\n"
        "}\n"
        "/* Data tables */\n"
        "table[bgcolor=\"black\"], table[bgcolor=\"#3a3a3a\"], table[bgcolor=\"silver\"], table[bgcolor=\"#999999\"] {\n"
        "    border-collapse: separate !important;\n"
        "    border-spacing: 0 !important;\n"
        "    border: 1px solid %s !important;\n"
        "    border-radius: 6px !important;\n"
        "    margin: 8px 0 !important;\n"
        "    overflow: hidden !important;\n"
        "    background-color: transparent !important;\n"
        "}\n"
        "/* Layout tables containing sub-tables */\n"
        "table[bgcolor=\"white\"], table[bgcolor=\"#1e1e1e\"] {\n"
        "    border: none !important;\n"
        "    margin: 0 !important;\n"
        "    background-color: transparent !important;\n"
        "}\n"
        "tr[bgcolor=\"navy\"], td[bgcolor=\"navy\"] {\n"
        "    background-color: %s !important;\n"
        "    color: %s !important;\n"
        "}\n"
        "tr[bgcolor=\"navy\"] td, tr[bgcolor=\"navy\"] th, td[bgcolor=\"navy\"] {\n"
        "    color: %s !important;\n"
        "    font-weight: 600 !important;\n"
        "}\n"
        "tr[bgcolor=\"navy\"] font, td[bgcolor=\"navy\"] font,\n"
        "tr[bgcolor=\"navy\"] b, td[bgcolor=\"navy\"] b,\n"
        "tr[bgcolor=\"navy\"] strong, td[bgcolor=\"navy\"] strong,\n"
        "font[color=\"white\"], font[color=white] {\n"
        "    color: %s !important;\n"
        "}\n"
        "tr[bgcolor=\"navy\"] a, td[bgcolor=\"navy\"] a,\n"
        "tr[bgcolor=\"navy\"] a font, td[bgcolor=\"navy\"] a font {\n"
        "    color: %s !important;\n"
        "}\n"
        "tr[bgcolor=\"navy\"] a:hover, td[bgcolor=\"navy\"] a:hover,\n"
        "tr[bgcolor=\"navy\"] a:hover font, td[bgcolor=\"navy\"] a:hover font {\n"
        "    text-decoration: underline !important;\n"
        "    color: %s !important;\n"
        "}\n"
        "font[color=\"yellow\"], font[color=yellow] {\n"
        "    color: inherit !important;\n"
        "}\n"
        "font[color=\"black\"], font[color=black] {\n"
        "    color: %s !important;\n"
        "}\n"
        "tr[bgcolor=\"#DDDDFF\"], tr[bgcolor=\"#2c2c40\"], tr[bgcolor=\"#DDDDDD\"], tr[bgcolor=\"#34343c\"],\n"
        "td[bgcolor=\"#DDDDFF\"], td[bgcolor=\"#2c2c40\"], td[bgcolor=\"#DDDDDD\"], td[bgcolor=\"#34343c\"] {\n"
        "    background-color: %s !important;\n"
        "}\n"
        "tr[bgcolor=\"#CCCCFF\"], tr[bgcolor=\"#23233a\"], tr[bgcolor=\"#CCCCCC\"], tr[bgcolor=\"#2c2c2c\"],\n"
        "td[bgcolor=\"#CCCCFF\"], td[bgcolor=\"#23233a\"], td[bgcolor=\"#CCCCCC\"], td[bgcolor=\"#2c2c2c\"] {\n"
        "    background-color: %s !important;\n"
        "}\n"
        "td, th {\n"
        "    padding: 6px 10px !important;\n"
        "    border-bottom: 1px solid %s !important;\n"
        "}\n"
        "tr:last-child td, tr:last-child th {\n"
        "    border-bottom: none !important;\n"
        "}\n"
        "pre {\n"
        "    font-family: SFMono-Regular, Consolas, \"Liberation Mono\", Menlo, Courier, monospace !important;\n"
        "    font-size: 1em !important;\n"
        "    margin: 0 !important;\n"
        "    white-space: pre-wrap !important;\n"
        "    word-wrap: break-word !important;\n"
        "}\n"
        "a {\n"
        "    color: %s !important;\n"
        "    text-decoration: none !important;\n"
        "}\n"
        "a:hover {\n"
        "    text-decoration: underline !important;\n"
        "    color: %s !important;\n"
        "}\n"
        "img {\n"
        "    vertical-align: middle !important;\n"
        "}\n"
        "</style>\n",
        bgColor, textColor, borderColor,
        headerBgColor, headerTextColor, headerTextColor, headerTextColor,
        linkColor, linkHoverColor, textColor,
        altRowBgColor, bgColor, borderColor, linkColor, linkHoverColor
    );

    wxString jsScript =
        "<script>\n"
        "document.addEventListener('keydown', function(e) {\n"
        "    var key = e.key || '';\n"
        "    var code = e.keyCode || 0;\n"
        "    var isR = (key === 'r' || key === 'R' || code === 82);\n"
        "    var isW = (key === 'w' || key === 'W' || code === 87);\n"
        "    var isF5 = (key === 'F5' || code === 116);\n"
        "    var isF4 = (key === 'F4' || code === 115);\n"
        "    var isTab = (key === 'Tab' || code === 9);\n"
        "    var isPageUp = (key === 'PageUp' || code === 33);\n"
        "    var isPageDown = (key === 'PageDown' || code === 34);\n"
        "    var ctrlOrCmd = e.ctrlKey || e.metaKey;\n"
        "\n"
        "    if (isF5 || (ctrlOrCmd && isR)) {\n"
        "        e.preventDefault();\n"
        "        e.stopPropagation();\n"
        "        window.location.href = 'fr://refresh';\n"
        "    } else if ((ctrlOrCmd && isW) || (e.ctrlKey && isF4)) {\n"
        "        e.preventDefault();\n"
        "        e.stopPropagation();\n"
        "        window.location.href = 'fr://close_frame';\n"
        "    } else if (e.ctrlKey && !e.altKey && !e.metaKey && isTab) {\n"
        "        e.preventDefault();\n"
        "        e.stopPropagation();\n"
        "        window.location.href = e.shiftKey ? 'fr://prev_tab' : 'fr://next_tab';\n"
        "    } else if (e.ctrlKey && !e.shiftKey && !e.altKey && !e.metaKey && isPageDown) {\n"
        "        e.preventDefault();\n"
        "        e.stopPropagation();\n"
        "        window.location.href = 'fr://next_tab';\n"
        "    } else if (e.ctrlKey && !e.shiftKey && !e.altKey && !e.metaKey && isPageUp) {\n"
        "        e.preventDefault();\n"
        "        e.stopPropagation();\n"
        "        window.location.href = 'fr://prev_tab';\n"
        "    }\n"
        "}, true);\n"
        "</script>\n";

    wxString headInject = css + jsScript;
    if (headEndPos != wxString::npos)
        processedHtml.insert(headEndPos, headInject);
    else
        processedHtml.insert(0, headInject);

    return processedHtml;
}

void PrintableHtmlWindow::setPageSource(const wxString& html)
{
    pageSourceM = html;
    if (webViewM)
    {
        wxString processedHtml = prepareHtmlForDisplay(html);
        wxString templatesPath = config().getHtmlTemplatesPath();
        wxString fileUrl = templatesPath;
        fileUrl.Replace("\\", "/");
        if (!fileUrl.StartsWith("/"))
            fileUrl = "file:///" + fileUrl;
        else
            fileUrl = "file://" + fileUrl;
        // Remove old temp file if it exists
        if (!tempFileM.IsEmpty() && wxFileExists(tempFileM))
        {
            wxRemoveFile(tempFileM);
            tempFileM.Clear();
        }

        // Generate a unique temp file with timestamp and counter in the user-writable temp directory
        // so that reloads always have a distinct file:// URL and are never served stale from browser caches.
        static unsigned long long s_pageCounter = 0;
        tempFileM = wxFileName(wxFileName::GetTempDir(),
            wxString::Format("fr_temp_%p_%llu_%lld.html",
                this,
                (unsigned long long)(++s_pageCounter),
                (long long)::wxGetLocalTimeMillis().GetValue())
        ).GetFullPath();

        wxFile file(tempFileM, wxFile::write);
        if (file.IsOpened())
        {
            file.Write(processedHtml);
            file.Close();
            LoadFile(tempFileM);
        }
        else
        {
            // Fallback to SetPage if file cannot be created
#if wxUSE_WEBVIEW
            webViewM->SetPage(processedHtml, fileUrl);
#else
            webViewM->SetPage(processedHtml);
#endif
        }
    }
}

bool PrintableHtmlWindow::LoadFile(const wxString& filepath)
{
    if (webViewM)
    {
        wxString url = filepath;
        url.Replace("\\", "/");
        if (!url.StartsWith("file://"))
        {
            if (url.StartsWith("/"))
                url = "file://" + url;
            else
                url = "file:///" + url;
        }
#if wxUSE_WEBVIEW
        webViewM->LoadURL(url);
#else
        webViewM->LoadPage(url);
#endif
        return true;
    }
    return false;
}

void PrintableHtmlWindow::GetViewStart(int* x, int* y)
{
    if (x) *x = 0;
    if (y) *y = 0;
}

void PrintableHtmlWindow::Scroll(int /*x*/, int /*y*/)
{
}

wxString PrintableHtmlWindow::GetOpenedPageTitle()
{
    if (webViewM)
    {
#if wxUSE_WEBVIEW
        return webViewM->GetCurrentTitle();
#else
        return webViewM->GetOpenedPageTitle();
#endif
    }
    return wxEmptyString;
}

void PrintableHtmlWindow::SetRelatedFrame(wxFrame* /*frame*/, const wxString& /*format*/)
{
}

void PrintableHtmlWindow::SetRelatedStatusBar(int /*bar*/)
{
}

void PrintableHtmlWindow::OnMenuCopy(wxCommandEvent& WXUNUSED(event))
{
    if (webViewM)
    {
#if wxUSE_WEBVIEW
        webViewM->Copy();
#endif
    }
}

void PrintableHtmlWindow::OnMenuCopyAllHtml(wxCommandEvent& WXUNUSED(event))
{
    if (wxTheClipboard->Open())
    {
        wxTheClipboard->SetData(new wxTextDataObject(pageSourceM));
        wxTheClipboard->Close();
    }
}

#if wxCHECK_VERSION(3, 3, 0) && wxUSE_WEBVIEW
void PrintableHtmlWindow::OnMenuShowDevTools(wxCommandEvent& WXUNUSED(event))
{
    if (webViewM)
        webViewM->ShowDevTools();
}
#endif

void notImplementedMessage(wxWindow* parent)
{
    ::wxMessageBox(_("Feature not yet implemented."), _("Information"),
        wxICON_INFORMATION | wxOK, parent);
}

void PrintableHtmlWindow::OnMenuSave(wxCommandEvent& WXUNUSED(event))
{
    wxString filename = wxFileSelector(_("Save as HTML..."), wxEmptyString,
        GetOpenedPageTitle(), "*.html",
        _("HTML files (*.html)|*.html|All files (*.*)|*.*"),
        wxFD_SAVE | wxFD_OVERWRITE_PROMPT, this);
    if (filename.IsEmpty())
        return;

    wxFile f;
    if (f.Open(filename, wxFile::write))
    {
        wxString ns(pageSourceM.Upper());
        while (true)    // remove links, but leave text
        {
            size_t p1 = ns.find("<A");
            if (p1 == wxNOT_FOUND)
                break;
            size_t pb = ns.find(">", p1);
            if (pb == wxNOT_FOUND)
                break;
            size_t p2 = ns.find("</A>", pb);
            if (p2 == wxNOT_FOUND)
                break;
            ns.Remove(p2, 4);
            ns.Remove(p1, pb - p1 + 1);
        }
        f.Write(ns);
        f.Close();
    }
}

void PrintableHtmlWindow::OnMenuPreview(wxCommandEvent& WXUNUSED(event))
{
    HtmlPrinter::getHEP()->SetHeader(GetOpenedPageTitle());
    HtmlPrinter::getHEP()->SetFooter(
        _("Printed from FlameRobin - www.flamerobin.org"));
    HtmlPrinter::getHEP()->PreviewText(pageSourceM);
}

void PrintableHtmlWindow::OnMenuPrint(wxCommandEvent& WXUNUSED(event))
{
    HtmlPrinter::getHEP()->SetHeader(GetOpenedPageTitle());
    HtmlPrinter::getHEP()->SetFooter(
        _("Printed from FlameRobin - www.flamerobin.org"));
    HtmlPrinter::getHEP()->PrintText(pageSourceM);
}

#if wxUSE_WEBVIEW
//! Link is in format: "protocol://action?name=value&amp;name=value...etc.
void PrintableHtmlWindow::OnWebViewNavigating(wxWebViewEvent& event)
{
    wxString addr = event.GetURL();
    URI uri(addr);
    if (uri.protocol == "info")    // not really a link
    {
        event.Veto();
        return;
    }
    if (uri.protocol != "fr") // let default handler handle other protocols
        return;

    event.Veto();

    if (uri.action == "refresh")
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_REFRESH);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    if (uri.action == "close_frame" || uri.action == "close_page")
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_CLOSE_FRAME);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    if (uri.action == "next_tab" || uri.action == "prev_tab")
    {
        wxCommandEvent evt(frEVT_HTML_SWITCH_TAB, GetId());
        evt.SetEventObject(this);
        evt.SetInt(uri.action == "next_tab" ? 1 : 0);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }

    // open in new tab if control/command key is down
    // open in new window if shift key is down
    bool openInTab;
    if (wxPlatformInfo::Get().GetOperatingSystemId() & wxOS_MAC)
        openInTab = ::wxGetKeyState(WXK_COMMAND);
    else
        openInTab = ::wxGetKeyState(WXK_CONTROL);
    if (openInTab)
        uri.addParam("target=new_tab");
    else if (::wxGetKeyState(WXK_SHIFT))
        uri.addParam("target=new");

    if (!getURIProcessor().handleURI(uri))
        notImplementedMessage(this);
}

void PrintableHtmlWindow::OnWebViewLoaded(wxWebViewEvent& event)
{
    if (pendingFocusM)
    {
        pendingFocusM = false;
        wxTopLevelWindow* top = dynamic_cast<wxTopLevelWindow*>(
            wxGetTopLevelParent(this));
        if (top && top->IsShown() && top->IsActive() && webViewM)
        {
            wxWindow* focus = wxWindow::FindFocus();
            if (!focus || focus == webViewM || focus == this
                || focus == GetParent() || focus == top)
            {
                webViewM->SetFocus();
            }
        }
    }
    event.Skip();
}
#else
void PrintableHtmlWindow::OnHtmlLinkClicked(wxHtmlLinkEvent& event)
{
    wxString addr = event.GetLinkInfo().GetHref();
    URI uri(addr);
    if (uri.protocol == "info")    // not really a link
    {
        return;
    }
    if (uri.protocol != "fr") // let default handler handle other protocols
    {
        event.Skip();
        return;
    }

    if (uri.action == "refresh")
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_REFRESH);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    if (uri.action == "close_frame" || uri.action == "close_page")
    {
        wxCommandEvent evt(wxEVT_COMMAND_MENU_SELECTED, wxID_CLOSE_FRAME);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }
    if (uri.action == "next_tab" || uri.action == "prev_tab")
    {
        wxCommandEvent evt(frEVT_HTML_SWITCH_TAB, GetId());
        evt.SetEventObject(this);
        evt.SetInt(uri.action == "next_tab" ? 1 : 0);
        if (GetParent())
            GetParent()->ProcessWindowEvent(evt);
        else
            ProcessWindowEvent(evt);
        return;
    }

    // open in new tab if control/command key is down
    // open in new window if shift key is down
    bool openInTab;
    if (wxPlatformInfo::Get().GetOperatingSystemId() & wxOS_MAC)
        openInTab = ::wxGetKeyState(WXK_COMMAND);
    else
        openInTab = ::wxGetKeyState(WXK_CONTROL);
    if (openInTab)
        uri.addParam("target=new_tab");
    else if (::wxGetKeyState(WXK_SHIFT))
        uri.addParam("target=new");

    if (!getURIProcessor().handleURI(uri))
        notImplementedMessage(this);
}
#endif
