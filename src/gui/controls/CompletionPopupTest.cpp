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

// Tests for the completion list of the SQL editor (issue #835)

#include <iostream>

#include "gui/controls/CompletionPopupUtils.h"

static bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName << "\n";
    return condition;
}

int main()
{
    bool ok = true;

    wxArrayString words;
    words.Add("ALPHA");
    words.Add("SELECT");
    words.Add("set_id");
    words.Add("SET");
    ok = check(findCompletion(words, "") == 0, "empty prefix: first word") && ok;
    ok = check(findCompletion(words, "sel") == 1, "case is ignored") && ok;
    ok = check(findCompletion(words, "se") == 2, "same case is preferred") && ok;
    ok = check(findCompletion(words, "SET") == 3, "same case, exact word") && ok;
    ok = check(findCompletion(words, "x") == wxNOT_FOUND, "no match") && ok;
    ok = check(findCompletion(words, "SETS") == wxNOT_FOUND, "prefix is too long") && ok;

    ok = check(limitCompletionRows(2, 100, 100) == 5, "minimum number of rows") && ok;
    ok = check(limitCompletionRows(500, 100, 100) == 50, "maximum number of rows") && ok;
    ok = check(limitCompletionRows(10, 3, 100) == 3, "not more rows than words") && ok;
    ok = check(limitCompletionRows(10, 100, 7) == 7, "limited by the room on the screen") && ok;
    ok = check(limitCompletionRows(10, 100, -1) == 1, "always at least one row") && ok;

    const wxRect display(0, 0, 1000, 800);
    CompletionPopupPlacement p = placeCompletionPopup(wxRect(100, 100, 1, 20),
        display, 300, 10, 100, 20, 10);
    ok = check(!p.above && p.rows == 10 && p.rect == wxRect(100, 120, 300, 210),
        "placed below the text") && ok;
    p = placeCompletionPopup(wxRect(100, 700, 1, 20), display, 300, 10, 100, 20, 10);
    ok = check(p.above && p.rows == 10 && p.rect == wxRect(100, 490, 300, 210),
        "placed above the text if there is no room below") && ok;
    p = placeCompletionPopup(wxRect(100, 300, 1, 20), display, 300, 50, 100, 20, 10);
    ok = check(!p.above && p.rows == 23 && p.rect.GetBottom() < 800,
        "rows are reduced to fit on the screen") && ok;
    p = placeCompletionPopup(wxRect(900, 100, 1, 20), display, 300, 5, 100, 20, 10);
    ok = check(p.rect.x == 700, "moved to the left at the edge of the screen") && ok;
    p = placeCompletionPopup(wxRect(-900, 100, 1, 20), wxRect(-1000, 0, 1000, 800),
        300, 5, 100, 20, 10);
    ok = check(p.rect.x == -900, "display with negative coordinates") && ok;

    return ok ? 0 : 1;
}
