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

#ifndef FR_PORTABLESETTINGS_H
#define FR_PORTABLESETTINGS_H

#include <wx/string.h>

// Support for portable installations, which keep the settings in the folder
// "data" next to the executable. All paths are without trailing separator.
namespace PortableSettings
{
    // returns the data folder inside of appDir, or an empty string if there
    // is none or if it can't be used because it is read-only
    wxString findDataDir(const wxString& appDir);

    // true if sourceDir has settings and targetDir doesn't
    bool canCopySettings(const wxString& sourceDir, const wxString& targetDir);

    // Copies settings, registered databases, statement history, and custom
    // templates and styles. Existing files are not overwritten. Returns false
    // if something couldn't be copied; in that case the settings files are
    // missing in targetDir, so that copying can be tried again.
    bool copySettings(const wxString& sourceDir, const wxString& targetDir);

    // Records that targetDir has been initialized (e.g. when the user declines
    // copying existing settings) so canCopySettings() will not prompt again.
    void markInitialized(const wxString& targetDir);
}

#endif // FR_PORTABLESETTINGS_H
