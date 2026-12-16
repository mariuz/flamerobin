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

#ifndef FR_ENVIRONMENTMARKER_H
#define FR_ENVIRONMENTMARKER_H

#include <wx/bmpbndl.h>
#include <wx/colour.h>
#include <wx/string.h>

// How the environment of a database (Database::getEnvironmentProfile()) is
// shown in the GUI (issue #864). Only production and staging are marked:
// development is the default, also for databases without a setting.

// An invalid colour for an environment that isn't marked
wxColour getEnvironmentColour(const wxString& profile);
// The colour of text that is readable on getEnvironmentColour()
wxColour getEnvironmentTextColour(const wxString& profile);
// The translated name, empty for an environment that isn't marked
wxString getEnvironmentName(const wxString& profile);
// The icon of a tab, with a letter because colour alone is not enough for
// everybody; empty for an environment that isn't marked
wxBitmapBundle getEnvironmentTabIcon(const wxString& profile);
// The tooltip of a tab, starting with the name of a marked environment
wxString addEnvironmentToToolTip(const wxString& profile,
    const wxString& tooltip);

#endif // FR_ENVIRONMENTMARKER_H
