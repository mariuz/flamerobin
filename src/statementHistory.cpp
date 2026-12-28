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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filefn.h>
#include <wx/filename.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "config/Config.h"
#include "metadata/database.h"
#include "statementHistory.h"

namespace
{

const char kStoreMagic[8] = { 'F', 'R', 'S', 'H', '0', '0', '0', '1' };
const uint32_t kStoreVersion = 1;
const uint32_t kRecordTrailerMagic = 0x46525348u; // "FRSH"
const uint32_t kMaxDbTagBytes = 4096u;
const uint32_t kMaxSqlBytes = 64u * 1024u * 1024u;

void appendU32LE(std::string& out, uint32_t v)
{
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
    out.push_back(static_cast<char>((v >> 16) & 0xFFu));
    out.push_back(static_cast<char>((v >> 24) & 0xFFu));
}

void appendI64LE(std::string& out, int64_t v)
{
    uint64_t u = static_cast<uint64_t>(v);
    for (int i = 0; i < 8; ++i)
        out.push_back(static_cast<char>((u >> (i * 8)) & 0xFFu));
}

uint32_t readU32LE(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

int64_t readI64LE(const uint8_t* p)
{
    uint64_t u = 0;
    for (int i = 0; i < 8; ++i)
        u |= (static_cast<uint64_t>(p[i]) << (i * 8));
    return static_cast<int64_t>(u);
}

void encodeHeader(std::string& out)
{
    out.append(kStoreMagic, sizeof(kStoreMagic));
    appendU32LE(out, kStoreVersion);
    appendU32LE(out, 0u);
}

void encodeRecord(std::string& out, int64_t timestamp,
    const wxString& dbTag, const wxString& sql)
{
    std::string dbUtf8 = dbTag.utf8_string();
    std::string sqlUtf8 = sql.utf8_string();

    appendI64LE(out, timestamp);
    appendU32LE(out, static_cast<uint32_t>(dbUtf8.size()));
    out.append(dbUtf8);
    appendU32LE(out, static_cast<uint32_t>(sqlUtf8.size()));
    out.append(sqlUtf8);
    appendU32LE(out, kRecordTrailerMagic);
}

wxString normalizeDirPath(const wxString& dir)
{
    if (dir.empty())
        return dir;
    wxChar last = dir.Last();
    if (last != '/' && last != '\\')
        return dir + "/";
    return dir;
}

} // namespace

static wxString getHistoryDir()
{
    return normalizeDirPath(config().getUserHomePath() + "history");
}

void StatementHistory::ensureDirExists() const
{
    if (!historyDirM.empty() && !wxDirExists(historyDirM))
        wxFileName::Mkdir(historyDirM, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
}

wxString StatementHistory::getLegacyFilename(StatementHistory::Position item) const
{
    wxString fn(filenamePrefixM);
    fn << item;
    return fn;
}

StatementHistory::StatementHistory(const wxString& storageName,
    const wxString& historyDirOverride)
    : storageNameM(storageName)
{
    historyDirM = historyDirOverride.empty()
        ? getHistoryDir() : normalizeDirPath(historyDirOverride);

    wxString hexPrefix;
    hexPrefix.Alloc(storageNameM.Length() * 4);
    for (size_t i = 0; i < storageNameM.Length(); ++i)
        hexPrefix += wxString::Format("%04x", storageNameM[i]);

    itemPrefixM = hexPrefix + "_ITEM_";
    filenamePrefixM = historyDirM + itemPrefixM;
    storePathM = historyDirM + (hexPrefix.empty() ? wxString("common") : hexPrefix)
        + "_store.frh";

    ensureDirExists();
    load();
}

StatementHistory::StatementHistory(const StatementHistory& source)
    : storageNameM(source.storageNameM),
      historyDirM(source.historyDirM),
      itemPrefixM(source.itemPrefixM),
      filenamePrefixM(source.filenamePrefixM),
      storePathM(source.storePathM),
      defaultDbTagM(source.defaultDbTagM),
      entriesM(source.entriesM)
{
}

StatementHistory StatementHistory::createForDirectory(
    const wxString& historyDir, const wxString& storageName)
{
    return StatementHistory(storageName, historyDir);
}

void StatementHistory::load()
{
    entriesM.clear();
    if (wxFileExists(storePathM))
    {
        loadStoreFile();
        return;
    }
    migrateLegacyFiles();
}

bool StatementHistory::loadStoreFile()
{
    wxFFile f(storePathM, "rb");
    if (!f.IsOpened())
        return false;

    wxFileOffset fileLen = f.Length();
    if (fileLen < 16)
        return false;

    std::string data;
    data.resize(static_cast<size_t>(fileLen));
    size_t bytesRead = f.Read(&data[0], data.size());
    f.Close();
    if (bytesRead < 16)
        return false;
    data.resize(bytesRead);

    if (std::memcmp(data.data(), kStoreMagic, sizeof(kStoreMagic)) != 0)
        return false;

    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data.data());
    uint32_t version = readU32LE(ptr + 8);
    if (version != kStoreVersion)
        return false;

    size_t pos = 16;
    const size_t total = data.size();
    while (pos + 12 <= total)
    {
        int64_t ts = readI64LE(ptr + pos);
        pos += 8;

        uint32_t dbLen = readU32LE(ptr + pos);
        pos += 4;
        if (dbLen > kMaxDbTagBytes || pos + dbLen + 4 > total)
            break;
        wxString dbTag = wxString::FromUTF8(data.data() + pos, dbLen);
        pos += dbLen;

        uint32_t sqlLen = readU32LE(ptr + pos);
        pos += 4;
        if (sqlLen > kMaxSqlBytes || pos + sqlLen + 4 > total)
            break;
        wxString sql = wxString::FromUTF8(data.data() + pos, sqlLen);
        pos += sqlLen;

        uint32_t trailer = readU32LE(ptr + pos);
        pos += 4;
        if (trailer != kRecordTrailerMagic)
            break;

        entriesM.push_back(Entry{ts, std::move(dbTag), std::move(sql)});
    }
    if (pos < total)
        rewriteStore();
    return true;
}

void StatementHistory::migrateLegacyFiles()
{
    // Legacy items are stored as <hexPrefix>_ITEM_0 .. <hexPrefix>_ITEM_{N-1}.
    // Enumerate the directory once and consolidate them into a single indexed
    // store file, removing legacy files only after the new store is persisted.
    std::set<Position> items;
    wxDir dir(historyDirM);
    if (dir.IsOpened())
    {
        wxString filename;
        bool cont = dir.GetFirst(&filename, itemPrefixM + "*", wxDIR_FILES);
        while (cont)
        {
            wxString suffix = filename.Mid(itemPrefixM.Length());
            unsigned long index = 0;
            if (!suffix.empty() && suffix.IsNumber() && suffix.ToULong(&index))
                items.insert(Position(index));
            cont = dir.GetNext(&filename);
        }
    }

    Position legacyCount = 0;
    while (items.count(legacyCount))
        ++legacyCount;

    if (legacyCount == 0)
        return;

    entriesM.reserve(legacyCount);
    for (Position i = 0; i < legacyCount; ++i)
    {
        wxString fn = getLegacyFilename(i);
        wxFFile f(fn, "rb");
        wxString sql;
        if (f.IsOpened())
        {
            f.ReadAll(&sql);
            f.Close();
        }
        time_t mtime = ::wxFileModificationTime(fn);
        int64_t ts = (mtime != static_cast<time_t>(-1))
            ? static_cast<int64_t>(mtime) : 0;
        entriesM.push_back(Entry{ts, wxEmptyString, std::move(sql)});
    }

    if (rewriteStore())
    {
        for (Position i = 0; i < legacyCount; ++i)
            wxRemoveFile(getLegacyFilename(i));
    }
}

bool StatementHistory::rewriteStore() const
{
    ensureDirExists();
    std::string buf;
    buf.reserve(16 + entriesM.size() * 128);
    encodeHeader(buf);
    for (const Entry& e : entriesM)
        encodeRecord(buf, e.timestamp, e.dbTag, e.sql);

    wxString tmpPath = storePathM + ".tmp";
    wxFFile f(tmpPath, "wb");
    if (!f.IsOpened())
        return false;
    bool wroteAll = (f.Write(buf.data(), buf.size()) == buf.size());
    bool flushed = f.Flush();
    f.Close();
    if (!wroteAll || !flushed)
    {
        wxRemoveFile(tmpPath);
        return false;
    }
    if (!wxRenameFile(tmpPath, storePathM, true))
    {
        wxRemoveFile(tmpPath);
        return false;
    }
    return true;
}

bool StatementHistory::appendRecord(const Entry& entry) const
{
    if (!wxFileExists(storePathM))
        return rewriteStore();

    std::string rec;
    encodeRecord(rec, entry.timestamp, entry.dbTag, entry.sql);

    wxFFile f(storePathM, "ab");
    if (!f.IsOpened())
        return false;
    bool ok = (f.Write(rec.data(), rec.size()) == rec.size()) && f.Flush();
    f.Close();
    return ok;
}

void StatementHistory::setDefaultDatabaseTag(const wxString& dbTag)
{
    defaultDbTagM = dbTag;
}

//! reads granularity from config() and gives pointer to appropriate history object
StatementHistory& StatementHistory::get(Database* db)
{
    enum historyGranularity { hgCommonToAll = 0, hgPerDatabaseName, hgPerDatabase };
    historyGranularity hg = (historyGranularity)(config().get("statementHistoryGranularity", (int)hgPerDatabase));
    wxString dbTag = db ? db->getName_() : wxString();

    if (hg == hgCommonToAll)
    {
        static StatementHistory st(wxEmptyString);
        st.setDefaultDatabaseTag(dbTag);
        return st;
    }
    else if (hg == hgPerDatabaseName)
    {
        static std::map<wxString, std::unique_ptr<StatementHistory>> stm;
        wxString key = db->getName_();
        auto& ptr = stm[key];
        if (!ptr)
            ptr.reset(new StatementHistory("DATABASENAME" + key));
        ptr->setDefaultDatabaseTag(dbTag);
        return *ptr;
    }
    else // (hg == hgPerDatabase)
    {
        static std::map<Database*, std::unique_ptr<StatementHistory>> stm;
        auto& ptr = stm[db];
        if (!ptr)
            ptr.reset(new StatementHistory("DATABASE" + db->getId()));
        ptr->setDefaultDatabaseTag(dbTag);
        return *ptr;
    }
}

wxDateTime StatementHistory::getDateTime(StatementHistory::Position pos) const
{
    if (pos < entriesM.size() && entriesM[pos].timestamp > 0)
        return wxDateTime(static_cast<time_t>(entriesM[pos].timestamp));
    return wxInvalidDateTime;
}

wxString StatementHistory::getDatabaseTag(StatementHistory::Position pos) const
{
    if (pos < entriesM.size())
        return entriesM[pos].dbTag;
    return wxEmptyString;
}

wxString StatementHistory::get(StatementHistory::Position pos) const
{
    if (pos < entriesM.size())
        return entriesM[pos].sql;
    return wxEmptyString;
}

void StatementHistory::add(const wxString& str)
{
    add(str, defaultDbTagM);
}

void StatementHistory::add(const wxString& str, const wxString& dbTag)
{
    if (str.Strip().IsEmpty() ||    // empty or too big string
        (config().get("limitHistoryItemSize", false) &&
        int(str.Length()) > 1024 * config().get("statementHistoryItemSize", 500)))
    {
        return;
    }

    if (entriesM.empty() || entriesM.back().sql != str)
    {
        Entry entry;
        entry.timestamp = static_cast<int64_t>(wxDateTime::Now().GetTicks());
        entry.dbTag = dbTag;
        entry.sql = str;

        entriesM.push_back(entry);
        if (!appendRecord(entry))
            entriesM.pop_back();
    }
}

StatementHistory::Position StatementHistory::size() const
{
    return entriesM.size();
}

void StatementHistory::deleteItems(
    const std::vector<StatementHistory::Position>& items)
{
    if (items.empty() || entriesM.empty())
        return;

    std::vector<bool> toDelete(entriesM.size(), false);
    bool anyDeleted = false;
    for (Position pos : items)
    {
        if (pos < entriesM.size() && !toDelete[pos])
        {
            toDelete[pos] = true;
            anyDeleted = true;
        }
    }
    if (!anyDeleted)
        return;

    std::vector<Entry> kept;
    kept.reserve(entriesM.size());
    for (Position i = 0; i < entriesM.size(); ++i)
    {
        if (!toDelete[i])
            kept.push_back(std::move(entriesM[i]));
    }
    entriesM.swap(kept);
    rewriteStore();
}

std::vector<wxString> StatementHistory::getDatabaseTags() const
{
    std::set<wxString> uniqueTags;
    for (const Entry& e : entriesM)
    {
        if (!e.dbTag.IsEmpty())
            uniqueTags.insert(e.dbTag);
    }
    return std::vector<wxString>(uniqueTags.begin(), uniqueTags.end());
}

std::vector<StatementHistory::Position> StatementHistory::search(
    const wxString& query, const wxString& dbTagFilter) const
{
    std::vector<Position> results;
    if (entriesM.empty())
        return results;

    const wxString queryUpper = query.Upper();
    const bool hasQuery = !queryUpper.IsEmpty();
    const bool hasDbFilter = !dbTagFilter.IsEmpty();

    wxString lastSql;
    bool hasLast = false;
    for (Position p = entriesM.size(); p > 0; --p)
    {
        const Position idx = p - 1;
        const Entry& e = entriesM[idx];
        if (hasDbFilter && e.dbTag != dbTagFilter)
            continue;
        if (hasLast && e.sql == lastSql)
            continue;
        lastSql = e.sql;
        hasLast = true;
        if (!hasQuery || e.sql.Upper().Contains(queryUpper))
            results.push_back(idx);
    }
    return results;
}

