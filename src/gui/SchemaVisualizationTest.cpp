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

#include <iostream>
#include <wx/wx.h>
#include "gui/SchemaHtmlGenerator.h"

namespace
{
static bool check(bool condition, const char* testName)
{
    if (condition)
        return true;
    std::cerr << testName << " failed.\n";
    return false;
}
}

int main(int argc, char** argv)
{
    wxInitializer initializer(argc, argv);
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }

    bool ok = true;
    std::cout << "Starting SchemaVisualization tests..." << std::endl;

    wxString dummyJson = "{\"databaseName\": \"test_db\", \"isDark\": true, \"tables\": []}";
    wxString html = fr::getSchemaHtmlTemplate(dummyJson);

    // Test 1: HTML template is not empty
    std::cout << "Test 1: HTML template is not empty..." << std::endl;
    ok = check(!html.IsEmpty(), "HTML template is not empty") && ok;

    // Test 2: the page holds the schema, so it must load nothing from outside
    std::cout << "Test 2: No external resources and strict CSP..." << std::endl;
    ok = check(!html.Contains("https://"), "HTML has no https:// reference") && ok;
    ok = check(!html.Contains("<script src"), "HTML loads no script file") && ok;
    ok = check(!html.Contains("<link"), "HTML loads no linked resource") && ok;
    ok = check(html.Contains("Content-Security-Policy") &&
        html.Contains("default-src 'none'"),
        "HTML enforces offline Content-Security-Policy") && ok;

    // Test 3: a name cannot end the script element or break JS literals
    std::cout << "Test 3: Markup and line separators in names are escaped..." << std::endl;
    const wxString dangerous = wxString::FromUTF8("\"</script><!--\xE2\x80\xA8\xE2\x80\xA9\"");
    const wxString escapedHtml = fr::getSchemaHtmlTemplate(dangerous);
    ok = check(!escapedHtml.Contains("\"</script>") && !escapedHtml.Contains("<!--"),
        "HTML escapes </script> and <!-- in the JSON") && ok;
    ok = check(escapedHtml.Contains("\\u2028") && escapedHtml.Contains("\\u2029"),
        "HTML escapes U+2028 and U+2029 in the JSON") && ok;

    // Test 4: Specificity beats PrintableHtmlWindow's injected html, body !important rules
    std::cout << "Test 4: Canvas CSS overrides PrintableHtmlWindow padding..." << std::endl;
    ok = check(html.Contains("html#viz-html, body#viz-body") &&
        html.Contains("padding:0 !important"),
        "HTML scopes full-bleed canvas styles with ID specificity + !important") && ok;

    // Test 5: Search filter hides SVG connector paths for hidden tables
    std::cout << "Test 5: Search filter updates SVG connections..." << std::endl;
    ok = check(html.Contains("c.path.style.display = (visible.has(c.src) && visible.has(c.ref))"),
        "HTML hides relationship lines when an endpoint table is filtered out") && ok;

    // Test 6: Contains the embedded dummy JSON
    std::cout << "Test 6: Contains embedded JSON schema..." << std::endl;
    ok = check(html.Contains(dummyJson), "HTML contains embedded JSON schema") && ok;

    if (ok)
    {
        std::cout << "All SchemaVisualization tests PASSED." << std::endl;
        return 0;
    }
    else
    {
        std::cerr << "Some SchemaVisualization tests FAILED." << std::endl;
        return 1;
    }
}
