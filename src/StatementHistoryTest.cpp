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

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

#include <chrono>
#include <iostream>
#include <vector>

#include "statementHistory.h"

namespace
{

bool check(bool cond, const char* msg)
{
    if (cond)
    {
        std::cout << "[PASS] " << msg << "\n";
        return true;
    }
    std::cerr << "[FAIL] " << msg << "\n";
    return false;
}

wxString makeTempHistoryDir()
{
    auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    wxString dir = wxFileName::GetTempDir() + wxString::Format("/fr_hist_test_%lld", (long long)ticks);
    wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
    return dir;
}

} // namespace

int main()
{
    wxInitializer initializer;
    if (!initializer.IsOk())
    {
        std::cerr << "Failed to initialize wxWidgets\n";
        return 1;
    }

    bool ok = true;
    wxString dir = makeTempHistoryDir();

    // Test 1: Append-only indexed store, deduplication, UTF-8, per-DB tags, reload persistence
    {
        StatementHistory sh = StatementHistory::createForDirectory(dir, "COMMON");
        ok = check(sh.size() == 0, "Empty history starts with size 0") && ok;

        sh.add("SELECT 1 FROM RDB$DATABASE", "EMP_DB");
        sh.add("SELECT 1 FROM RDB$DATABASE", "EMP_DB"); // consecutive duplicate ignored
        sh.add(wxString::FromUTF8("SELECT 'caf\xC3\xA9' FROM T"), "SALES_DB");
        sh.add("UPDATE T SET X = 2", "EMP_DB");

        ok = check(sh.size() == 3, "Consecutive duplicate ignored; 3 entries stored") && ok;
        ok = check(sh.get(StatementHistory::Position(0)) == "SELECT 1 FROM RDB$DATABASE", "Entry 0 SQL matches") && ok;
        ok = check(sh.getDatabaseTag(0) == "EMP_DB", "Entry 0 DB tag matches") && ok;
        ok = check(sh.get(1) == wxString::FromUTF8("SELECT 'caf\xC3\xA9' FROM T"),
            "Entry 1 UTF-8 SQL round-trips") && ok;
        ok = check(sh.getDateTime(0).IsValid(), "Entry 0 timestamp is valid") && ok;

        // Reload from disk into a fresh instance
        StatementHistory reloaded = StatementHistory::createForDirectory(dir, "COMMON");
        ok = check(reloaded.size() == 3, "Reloaded indexed store preserves 3 entries") && ok;
        ok = check(reloaded.get(1) == wxString::FromUTF8("SELECT 'caf\xC3\xA9' FROM T")
            && reloaded.getDatabaseTag(1) == "SALES_DB",
            "Reloaded store preserves UTF-8 SQL and DB tag") && ok;

        // Search and per-DB filtering (#776)
        auto tags = reloaded.getDatabaseTags();
        ok = check(tags.size() == 2 && tags[0] == "EMP_DB" && tags[1] == "SALES_DB",
            "getDatabaseTags returns sorted unique DB tags") && ok;

        auto allSelect = reloaded.search("select");
        ok = check(allSelect.size() == 2 && allSelect[0] == 1 && allSelect[1] == 0,
            "Case-insensitive search returns newest-first matches") && ok;

        auto empOnly = reloaded.search("", "EMP_DB");
        ok = check(empOnly.size() == 2 && empOnly[0] == 2 && empOnly[1] == 0,
            "Per-database filter returns only EMP_DB entries newest-first") && ok;

        auto salesSelect = reloaded.search("caf", "SALES_DB");
        ok = check(salesSelect.size() == 1 && salesSelect[0] == 1,
            "Combined query + DB filter matches expected entry") && ok;

        // Batch delete without rename cascade
        reloaded.deleteItems({0, 2});
        ok = check(reloaded.size() == 1 && reloaded.getDatabaseTag(0) == "SALES_DB",
            "deleteItems removes selected entries in-place") && ok;

        StatementHistory afterDelete = StatementHistory::createForDirectory(dir, "COMMON");
        ok = check(afterDelete.size() == 1 && afterDelete.getDatabaseTag(0) == "SALES_DB",
            "Deleted items persist after atomic rewrite") && ok;
    }

    // Test 2: Automatic lossless migration of legacy <hex>_ITEM_* files
    {
        wxString legacyName = "LEGACY_DB";
        wxString hexPrefix;
        for (size_t i = 0; i < legacyName.Length(); ++i)
            hexPrefix += wxString::Format("%04x", legacyName[i]);
        wxString legacyBase = dir + "/" + hexPrefix + "_ITEM_";

        const char* legacySqls[3] = {
            "SELECT * FROM A",
            "SELECT * FROM B",
            "SELECT * FROM C"
        };
        for (int i = 0; i < 3; ++i)
        {
            wxFFile f(legacyBase + wxString::Format("%d", i), "wb");
            f.Write(wxString::FromAscii(legacySqls[i]));
            f.Close();
        }

        StatementHistory migrated = StatementHistory::createForDirectory(dir, legacyName);
        ok = check(migrated.size() == 3
            && migrated.get(StatementHistory::Position(0)) == "SELECT * FROM A"
            && migrated.get(1) == "SELECT * FROM B"
            && migrated.get(2) == "SELECT * FROM C",
            "Legacy _ITEM_* files migrated losslessly in exact order") && ok;
        ok = check(!wxFileExists(legacyBase + "0")
            && !wxFileExists(legacyBase + "1")
            && !wxFileExists(legacyBase + "2"),
            "Migrated legacy _ITEM_* files cleaned up after store rewrite") && ok;
    }

    // Test 3: Truncated tail recovery + 2,000-entry scaling
    {
        StatementHistory big = StatementHistory::createForDirectory(dir, "SCALE");
        for (int i = 0; i < 2000; ++i)
        {
            big.add(wxString::Format("SELECT %d FROM BIG_TABLE", i),
                (i % 2 == 0) ? "DB_A" : "DB_B");
        }
        ok = check(big.size() == 2000, "2,000 history entries appended cleanly") && ok;

        // Append garbage partial bytes to simulate a crash mid-write
        wxString hexPrefix;
        wxString sName = "SCALE";
        for (size_t i = 0; i < sName.Length(); ++i)
            hexPrefix += wxString::Format("%04x", sName[i]);
        wxString storePath = dir + "/" + hexPrefix + "_store.frh";
        {
            wxFFile f(storePath, "ab");
            const char junk[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
            f.Write(junk, sizeof(junk));
            f.Close();
        }

        StatementHistory recovered = StatementHistory::createForDirectory(dir, "SCALE");
        ok = check(recovered.size() == 2000
            && recovered.get(1999) == "SELECT 1999 FROM BIG_TABLE",
            "Truncated tail record ignored cleanly without losing valid entries") && ok;

        recovered.add("SELECT 2000 FROM BIG_TABLE", "DB_A");
        StatementHistory afterRepair = StatementHistory::createForDirectory(dir, "SCALE");
        ok = check(afterRepair.size() == 2001
            && afterRepair.get(2000) == "SELECT 2000 FROM BIG_TABLE",
            "Truncated tail repaired on load so subsequent appends persist") && ok;

        auto filtered = afterRepair.search("199", "DB_B");
        ok = check(!filtered.empty() && filtered[0] == 1999,
            "In-memory search + DB filter over 2,000 entries succeeds") && ok;
    }

    wxFileName::Rmdir(dir, wxPATH_RMDIR_RECURSIVE);
    return ok ? 0 : 1;
}
