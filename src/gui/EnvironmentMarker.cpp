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

#include "gui/EnvironmentMarker.h"

namespace
{
enum class Marker { none, development, staging, production };

Marker getMarker(const wxString& profile)
{
    if (profile == "production")
        return Marker::production;
    if (profile == "staging")
        return Marker::staging;
    if (profile == "development")
        return Marker::development;
    return Marker::none;
}

// The letters are paths, as the SVG renderer of wxWidgets draws no text
const char* const productionPath =
    "M6 12.4V4h2.7a2.6 2.6 0 0 1 0 5.2H6";
const char* const developmentPath =
    "M5.5 4H7.3a4 4 0 0 1 0 8H5.5z";
const char* const stagingPath =
    "M10.7 5.5C10.2 4.4 9.2 3.9 8 3.9c-1.5 0-2.6.8-2.6 2 "
    "0 2.9 5.3 1.4 5.3 4.2 0 1.2-1.1 2-2.7 2-1.3 0-2.3-.5-2.8-1.6";

wxBitmapBundle createIcon(const wxColour& fill, const wxColour& outline,
    const wxColour& letter, const char* path)
{
    const wxString svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" "
        "width=\"16\" height=\"16\" viewBox=\"0 0 16 16\">"
        "<rect x=\"1\" y=\"1\" width=\"14\" height=\"14\" rx=\"3\" fill=\""
        + fill.GetAsString(wxC2S_HTML_SYNTAX) + "\" stroke=\""
        + outline.GetAsString(wxC2S_HTML_SYNTAX) + "\"/>"
        "<path d=\"" + path + "\" fill=\"none\" stroke=\""
        + letter.GetAsString(wxC2S_HTML_SYNTAX)
        + "\" stroke-width=\"1.8\"/></svg>";
    return wxBitmapBundle::FromSVG(svg.utf8_str().data(), wxSize(16, 16));
}
} // namespace

wxColour getEnvironmentColour(const wxString& profile)
{
    switch (getMarker(profile))
    {
        case Marker::production:
            return wxColour(215, 45, 45);
        case Marker::staging:
            return wxColour(230, 140, 0);
        case Marker::development:
            return wxColour(46, 125, 50);
        case Marker::none:
            break;
    }
    return wxColour();
}

wxColour getEnvironmentTextColour(const wxString& profile)
{
    switch (getMarker(profile))
    {
        case Marker::production:
        case Marker::development:
            return wxColour(255, 255, 255);
        case Marker::staging:
            // white has a contrast of only 2.6:1 on the orange
            return wxColour(0, 0, 0);
        case Marker::none:
            break;
    }
    return wxColour();
}

wxString getEnvironmentName(const wxString& profile)
{
    switch (getMarker(profile))
    {
        case Marker::production:
            return _("Production");
        case Marker::staging:
            return _("Staging");
        case Marker::development:
            return _("Development");
        case Marker::none:
            break;
    }
    return wxString();
}

wxBitmapBundle getEnvironmentTabIcon(const wxString& profile)
{
    const wxColour fill = getEnvironmentColour(profile);
    const wxColour letter = getEnvironmentTextColour(profile);
    switch (getMarker(profile))
    {
        case Marker::production:
            return createIcon(fill, fill, letter, productionPath);
        case Marker::staging:
            // the darker outline separates the orange from a light tab
            return createIcon(fill, wxColour(138, 80, 0), letter, stagingPath);
        case Marker::development:
            return createIcon(fill, fill, letter, developmentPath);
        case Marker::none:
            break;
    }
    return wxBitmapBundle();
}

wxString addEnvironmentToToolTip(const wxString& profile,
    const wxString& tooltip)
{
    const wxString name = getEnvironmentName(profile);
    if (name.empty())
        return tooltip;
    return tooltip.empty() ? name : name + " - " + tooltip;
}
