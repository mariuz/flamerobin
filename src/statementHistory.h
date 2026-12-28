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

#ifndef FR_HISTORY_H
#define FR_HISTORY_H

#include <wx/wx.h>
#include <cstdint>
#include <vector>

class Database;

class StatementHistory
{
public:
    typedef size_t Position;

private:
    struct Entry
    {
        int64_t timestamp = 0;
        wxString dbTag;
        wxString sql;
    };

    StatementHistory(const wxString& storageName,
        const wxString& historyDirOverride = wxEmptyString);

    wxString getLegacyFilename(Position item) const;
    void ensureDirExists() const;
    void load();
    bool loadStoreFile();
    void migrateLegacyFiles();
    bool rewriteStore() const;
    bool appendRecord(const Entry& entry) const;

    wxString storageNameM;
    wxString historyDirM;
    wxString itemPrefixM;
    wxString filenamePrefixM;
    wxString storePathM;
    wxString defaultDbTagM;
    std::vector<Entry> entriesM;

public:
    // copy ctor needed for std:: containers
    StatementHistory(const StatementHistory& source);

    //! reads granularity from config() and gives pointer to appropriate history object
    static StatementHistory& get(Database *db);

    //! creates an isolated StatementHistory backed by an explicit directory (for tests)
    static StatementHistory createForDirectory(const wxString& historyDir,
        const wxString& storageName);

    void setDefaultDatabaseTag(const wxString& dbTag);

    wxString get(Position position) const;
    wxDateTime getDateTime(Position position) const;
    wxString getDatabaseTag(Position position) const;
    void add(const wxString& str);
    void add(const wxString& str, const wxString& dbTag);
    void deleteItems(const std::vector<Position>& items);
    Position size() const;

    std::vector<wxString> getDatabaseTags() const;
    std::vector<Position> search(const wxString& query,
        const wxString& dbTagFilter = wxEmptyString) const;
};

#endif
