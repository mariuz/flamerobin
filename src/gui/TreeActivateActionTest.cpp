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

// Tests the "OnTreeActivate" preference definition and double-click outcome
// resolution for tables, views, GTTs, system tables, procedures, and functions
// (issue #836, PR #839).

#include <iostream>
#include <vector>

#include <wx/init.h>
#include <wx/string.h>
#include <wx/xml/xml.h>

#include "gui/TreeActivateAction.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

wxString getChildText(const wxXmlNode* parent, const wxString& name)
{
    for (const wxXmlNode* n = parent->GetChildren(); n; n = n->GetNext())
    {
        if (n->GetName() == name)
            return n->GetNodeContent();
    }
    return wxEmptyString;
}

const wxXmlNode* findSetting(const wxXmlNode* parent, const wxString& key)
{
    for (const wxXmlNode* n = parent->GetChildren(); n; n = n->GetNext())
    {
        if (n->GetName() == "setting" && getChildText(n, "key") == key)
            return n;
        if (const wxXmlNode* found = findSetting(n, key))
            return found;
    }
    return nullptr;
}

bool testConfdef()
{
    wxXmlDocument doc;
    if (!check(doc.Load(FR_SOURCE_DIR "/conf-defs/fr_settings.confdef"),
        "fr_settings.confdef loads cleanly"))
    {
        return false;
    }
    const wxXmlNode* setting = findSetting(doc.GetRoot(), "OnTreeActivate");
    if (!check(setting != nullptr, "OnTreeActivate setting exists"))
        return false;

    bool ok = check(setting->GetAttribute("type") == "radiobox",
        "OnTreeActivate is a radiobox");
    ok = check(getChildText(setting, "default")
        == wxString::Format("%d", defaultTreeActivateSetting),
        "default value in confdef matches defaultTreeActivateSetting (0)") && ok;

    std::vector<wxString> options;
    for (const wxXmlNode* n = setting->GetChildren(); n; n = n->GetNext())
    {
        if (n->GetName() == "option")
            options.push_back(getChildText(n, "caption"));
    }
    ok = check(options.size() == 4, "OnTreeActivate defines 4 options") && ok;
    if (options.size() == 4)
    {
        ok = check(options[taShowProperties] == "Open Properties page",
            "option 0 preserves saved 'Open Properties page' meaning") && ok;
        ok = check(options[taShowColumnInfo].StartsWith("Load relation columns"),
            "option 1 preserves saved 'Load relation columns...' meaning") && ok;
        ok = check(options[taSelectFromOrExecute]
            == "Select from relation or execute procedure",
            "option 2 preserves saved 'Select from relation or execute procedure' meaning") && ok;
        ok = check(options[taSelectFromOrShowProperties]
            == "Select from relation or open procedure Properties page",
            "option 3 is 'Select from relation or open procedure Properties page'") && ok;
    }
    return ok;
}

bool testOutcomes()
{
    bool ok = true;
    const NodeType relations[] = { ntTable, ntSysTable, ntGTT, ntView };

    // Default (0: taShowProperties): the Properties page, as before #836
    ok = check(defaultTreeActivateSetting == taShowProperties,
        "default is to open the Properties page") && ok;

    // Option 3 (taSelectFromOrShowProperties): relations browse data,
    // procedures & SQL functions fall back to Properties.
    for (NodeType rel : relations)
    {
        ok = check(resolveTreeActivateOutcome(rel, taSelectFromOrShowProperties)
            == TreeActivateOutcome::BrowseData,
            "option 3 browses data for relation node") && ok;
    }
    ok = check(resolveTreeActivateOutcome(ntProcedure, taSelectFromOrShowProperties)
        == TreeActivateOutcome::FallbackToNodeType,
        "option 3 falls back to Properties for procedure") && ok;
    ok = check(resolveTreeActivateOutcome(ntFunctionSQL, taSelectFromOrShowProperties)
        == TreeActivateOutcome::FallbackToNodeType,
        "option 3 falls back to Properties for SQL function") && ok;

    // Option 0 (taShowProperties): everything falls back to Properties.
    for (NodeType rel : relations)
    {
        ok = check(resolveTreeActivateOutcome(rel, taShowProperties)
            == TreeActivateOutcome::FallbackToNodeType,
            "option 0 falls back to Properties for relation") && ok;
    }
    ok = check(resolveTreeActivateOutcome(ntProcedure, taShowProperties)
        == TreeActivateOutcome::FallbackToNodeType,
        "option 0 falls back to Properties for procedure") && ok;

    // Option 1 (taShowColumnInfo): relations, procedures, and SQL functions
    // load children and toggle tree node; unrelated nodes fall back.
    for (NodeType rel : relations)
    {
        ok = check(resolveTreeActivateOutcome(rel, taShowColumnInfo)
            == TreeActivateOutcome::LoadChildrenAndToggle,
            "option 1 loads children for relation (including GTT)") && ok;
    }
    ok = check(resolveTreeActivateOutcome(ntProcedure, taShowColumnInfo)
        == TreeActivateOutcome::LoadChildrenAndToggle,
        "option 1 loads children for procedure") && ok;
    ok = check(resolveTreeActivateOutcome(ntFunctionSQL, taShowColumnInfo)
        == TreeActivateOutcome::LoadChildrenAndToggle,
        "option 1 loads children for SQL function") && ok;
    ok = check(resolveTreeActivateOutcome(ntDomain, taShowColumnInfo)
        == TreeActivateOutcome::FallbackToNodeType,
        "option 1 falls back for non-relation/routine node") && ok;

    // Option 2 (taSelectFromOrExecute): relations browse data, procedures and
    // SQL functions execute.
    for (NodeType rel : relations)
    {
        ok = check(resolveTreeActivateOutcome(rel, taSelectFromOrExecute)
            == TreeActivateOutcome::BrowseData,
            "option 2 browses data for relation (including GTT)") && ok;
    }
    ok = check(resolveTreeActivateOutcome(ntProcedure, taSelectFromOrExecute)
        == TreeActivateOutcome::ExecuteProcedure,
        "option 2 executes procedure") && ok;
    ok = check(resolveTreeActivateOutcome(ntFunctionSQL, taSelectFromOrExecute)
        == TreeActivateOutcome::ExecuteFunction,
        "option 2 executes SQL function") && ok;

    // Out-of-range config value safely falls back.
    ok = check(resolveTreeActivateOutcome(ntTable, 99)
        == TreeActivateOutcome::FallbackToNodeType,
        "out-of-range setting safely falls back to node type handling") && ok;

    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    wxInitializer initializer(argc, argv);
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets.\n";
        return 1;
    }
    bool ok = testConfdef();
    ok = testOutcomes() && ok;
    return ok ? 0 : 1;
}
