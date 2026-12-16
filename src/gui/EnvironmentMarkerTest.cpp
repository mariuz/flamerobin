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

// Tests the marker of the environment in tabs (issue #864).

#include <algorithm>
#include <cmath>
#include <iostream>

#include <wx/wx.h>

#include "gui/EnvironmentMarker.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

double luminance(const wxColour& colour)
{
    auto channel = [](unsigned char value)
    {
        const double c = value / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(colour.Red()) + 0.7152 * channel(colour.Green())
        + 0.0722 * channel(colour.Blue());
}

// the contrast ratio of WCAG 2
double contrast(const wxColour& a, const wxColour& b)
{
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

bool testMarked(const wxString& profile)
{
    std::cout << profile << std::endl;
    bool ok = check(contrast(getEnvironmentColour(profile),
        getEnvironmentTextColour(profile)) >= 4.5, "text is readable");
    ok = check(!getEnvironmentName(profile).empty(), "has a name") && ok;
    ok = check(addEnvironmentToToolTip(profile, "tip")
        == getEnvironmentName(profile) + " - tip", "name is in the tooltip") && ok;

    const wxBitmapBundle icon = getEnvironmentTabIcon(profile);
    ok = check(icon.IsOk(), "has an icon") && ok;
    if (!icon.IsOk())
        return false;
    ok = check(icon.GetDefaultSize() == wxSize(16, 16), "icon size") && ok;

    const wxImage image = icon.GetBitmap(wxSize(64, 64)).ConvertToImage();
    bool fill = false, letter = false;
    for (int y = 0; y < image.GetHeight(); ++y)
    {
        for (int x = 0; x < image.GetWidth(); ++x)
        {
            const wxColour c(image.GetRed(x, y), image.GetGreen(x, y),
                image.GetBlue(x, y));
            // transparent pixels are black too
            if (image.HasAlpha() && image.GetAlpha(x, y) < 255)
                continue;
            fill = fill || c == getEnvironmentColour(profile);
            letter = letter || c == getEnvironmentTextColour(profile);
        }
    }
    return check(fill && letter, "icon shows the colour and the letter") && ok;
}

bool testUnmarked(const wxString& profile)
{
    std::cout << "'" << profile << "'" << std::endl;
    return check(!getEnvironmentColour(profile).IsOk()
        && getEnvironmentName(profile).empty()
        && !getEnvironmentTabIcon(profile).IsOk()
        && addEnvironmentToToolTip(profile, "tip") == "tip", "is not marked");
}
} // namespace

int main(int argc, char** argv)
{
#ifdef __WXGTK__
    if (!wxGetEnv("DISPLAY", nullptr) && !wxGetEnv("WAYLAND_DISPLAY", nullptr))
    {
        std::cout << "  SKIPPED: no display, bitmaps can't be created\n";
        return 0;
    }
#endif
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv))
    {
        std::cerr << "Failed to initialize the GUI.\n";
        return 1;
    }

    bool ok = testMarked("production");
    ok = testMarked("staging") && ok;
    ok = testUnmarked("development") && ok;
    ok = testUnmarked("") && ok;

    wxEntryCleanup();
    return ok ? 0 : 1;
}
