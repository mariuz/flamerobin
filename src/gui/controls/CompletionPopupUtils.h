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

#ifndef FR_COMPLETIONPOPUPUTILS_H
#define FR_COMPLETIONPOPUPUTILS_H

#include <algorithm>

#include <wx/arrstr.h>
#include <wx/gdicmn.h>
#include <wx/string.h>

// Window independent parts of CompletionPopup

const int completionPopupMinRows = 5;
const int completionPopupMaxRows = 50;

// Returns the index of the first word that starts with prefix, or wxNOT_FOUND.
// The case is ignored, but a match with the same case is preferred.
inline int findCompletion(const wxArrayString& words, const wxString& prefix)
{
    int found = wxNOT_FOUND;
    const wxString prefixUpper(prefix.Upper());
    for (size_t i = 0; i < words.GetCount(); ++i)
    {
        const wxString start(words[i].Left(prefix.length()));
        if (start == prefix)
            return int(i);
        if (found == wxNOT_FOUND && start.Upper() == prefixUpper)
            found = int(i);
    }
    return found;
}

// Returns the number of rows to show if the user wants to see wantedRows, but
// the list has only itemCount items and there is only room for availableRows.
inline int limitCompletionRows(int wantedRows, int itemCount, int availableRows)
{
    const int wanted = std::min(std::max(wantedRows, completionPopupMinRows),
        completionPopupMaxRows);
    return std::max(1, std::min(std::min(wanted, itemCount), availableRows));
}

struct CompletionPopupPlacement
{
    wxRect rect;
    int rows;
    bool above;
};

// Places the popup below the line of the caret, or above it if there is not
// enough room below and more room above. All coordinates are screen pixels.
// anchor is the rectangle of the text that is completed, frameHeight the
// height of everything in the popup except for the rows.
inline CompletionPopupPlacement placeCompletionPopup(const wxRect& anchor,
    const wxRect& display, int width, int wantedRows, int itemCount,
    int rowHeight, int frameHeight)
{
    const int below = display.y + display.height - (anchor.y + anchor.height);
    const int above = anchor.y - display.y;
    const int needed = frameHeight + rowHeight
        * limitCompletionRows(wantedRows, itemCount, completionPopupMaxRows);

    CompletionPopupPlacement result;
    result.above = needed > below && above > below;
    result.rows = limitCompletionRows(wantedRows, itemCount,
        ((result.above ? above : below) - frameHeight) / rowHeight);

    const int height = frameHeight + rowHeight * result.rows;
    width = std::min(width, display.width);
    const int x = std::max(display.x,
        std::min(anchor.x, display.x + display.width - width));
    const int y = result.above ? anchor.y - height : anchor.y + anchor.height;
    result.rect = wxRect(x, y, width, height);
    return result;
}

#endif // FR_COMPLETIONPOPUPUTILS_H
