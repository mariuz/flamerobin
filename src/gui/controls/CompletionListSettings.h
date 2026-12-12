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

#ifndef FR_COMPLETIONLISTSETTINGS_H
#define FR_COMPLETIONLISTSETTINGS_H

#include <algorithm>

#include "config/Config.h"
#include "gui/controls/CompletionPopupUtils.h"

// Returns the value of the preference "Show up to [VALUE] rows in completion
// list". The value is limited, as the configuration file can be edited by hand.
// The limits and the default have to match conf-defs/fr_settings.confdef.
inline int getCompletionListRows(Config& cfg)
{
    const int rows = cfg.get("AutoCompleteVisibleRows", completionPopupMinRows);
    return std::min(std::max(rows, completionPopupMinRows),
        completionPopupMaxRows);
}

#endif // FR_COMPLETIONLISTSETTINGS_H
