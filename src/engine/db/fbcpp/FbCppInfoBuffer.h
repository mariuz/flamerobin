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

#ifndef FR_FBCPP_INFO_BUFFER_H
#define FR_FBCPP_INFO_BUFFER_H

#include "engine/db/IDatabase.h"
#include <firebird/Interface.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <vector>

namespace fr::fbcpp_info
{

inline uint32_t readUInt16LE(const unsigned char* p) noexcept
{
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8);
}

inline int32_t readInt32LE(const unsigned char* p) noexcept
{
    const uint32_t u = static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
    return static_cast<int32_t>(u);
}

inline int64_t readVarIntLE(const unsigned char* p, size_t len) noexcept
{
    uint64_t u = 0;
    const size_t n = std::min<size_t>(len, sizeof(uint64_t));
    for (size_t i = 0; i < n; ++i)
        u |= (static_cast<uint64_t>(p[i]) << (i * 8));
    return static_cast<int64_t>(u);
}

inline int clampToInt(int64_t v) noexcept
{
    if (v > static_cast<int64_t>(std::numeric_limits<int>::max()))
        return std::numeric_limits<int>::max();
    if (v < static_cast<int64_t>(std::numeric_limits<int>::min()))
        return std::numeric_limits<int>::min();
    return static_cast<int>(v);
}

// Safely checks whether a Firebird getInfo() response buffer was truncated
// (isc_info_truncated) without ever reading past the end of `buf`.
inline bool isInfoBufferTruncated(std::span<const unsigned char> buf) noexcept
{
    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();
    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0 || item == isc_info_error)
            return false;
        if (item == isc_info_truncated)
            return true;
        if (end - p < 2)
            return true;
        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            return true;
        p += len;
    }
    return false;
}

// Invokes `fetchFn(bufferPtr, bufferSize)` with a pre-initialized buffer and
// doubles the buffer size whenever `isc_info_truncated` is returned (up to `maxSize`).
// `fetchFn` must return `true` when getInfo() succeeded without IStatus errors.
template <typename FetchFn>
std::vector<unsigned char> queryInfoBuffer(
    FetchFn&& fetchFn,
    size_t initialSize = 8192,
    size_t maxSize = 1024 * 1024)
{
    size_t cap = std::max<size_t>(64, initialSize);
    maxSize = std::max(cap, maxSize);

    while (true)
    {
        std::vector<unsigned char> buf(cap, static_cast<unsigned char>(isc_info_end));
        if (!fetchFn(buf.data(), static_cast<unsigned>(buf.size())))
            return {};

        if (!isInfoBufferTruncated(buf) || cap >= maxSize)
            return buf;

        cap = (cap <= maxSize / 2) ? (cap * 2) : maxSize;
    }
}

// Parses a Firebird IAttachment::getInfo() response containing any subset of
// isc_info_db_sql_dialect, isc_info_ods_version, and isc_info_version in a
// single pass without reading past `buf`.
inline bool parseAttachmentInfoBuffer(
    std::span<const unsigned char> buf,
    int& outDialect,
    int& outOdsVersion,
    std::string& outEngineVersion)
{
    bool parsedAny = false;
    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();

    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0)
            break;
        if (item == isc_info_truncated || item == isc_info_error)
            break;
        if (end - p < 2)
            break;

        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            break;

        switch (item)
        {
            case isc_info_db_sql_dialect:
                if (len == 1 || len == 2 || len == 4)
                {
                    outDialect = clampToInt(readVarIntLE(p, len));
                    parsedAny = true;
                }
                break;
            case isc_info_ods_version:
                if (len == 1 || len == 2 || len == 4)
                {
                    outOdsVersion = clampToInt(readVarIntLE(p, len));
                    parsedAny = true;
                }
                break;
            case isc_info_version:
                outEngineVersion.assign(reinterpret_cast<const char*>(p), len);
                parsedAny = true;
                break;
            default:
                break;
        }
        p += len;
    }
    return parsedAny;
}

template <typename ItemCallback>
void parseScalarItems(std::span<const unsigned char> buf, ItemCallback&& onItem)
{
    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();
    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0
            || item == isc_info_truncated || item == isc_info_error)
        {
            break;
        }
        if (end - p < 2)
            break;
        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            break;

        const int64_t value = readVarIntLE(p, len);
        onItem(item, len, p, value);
        p += len;
    }
}

inline void parseRelationCounts(
    std::span<const unsigned char> buf,
    int* ins, int* upd, int* del, int* ridx, int* rseq) noexcept
{
    if (ins) *ins = 0;
    if (upd) *upd = 0;
    if (del) *del = 0;
    if (ridx) *ridx = 0;
    if (rseq) *rseq = 0;

    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();
    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0
            || item == isc_info_truncated || item == isc_info_error)
        {
            break;
        }
        if (end - p < 2)
            break;
        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            break;

        const unsigned char* const itemEnd = p + len;
        int64_t total = 0;
        while (itemEnd - p >= 6)
        {
            total += readInt32LE(p + 2);
            p += 6;
        }

        const int clamped = clampToInt(total);
        if (item == isc_info_insert_count && ins) *ins = clamped;
        else if (item == isc_info_update_count && upd) *upd = clamped;
        else if (item == isc_info_delete_count && del) *del = clamped;
        else if (item == isc_info_read_idx_count && ridx) *ridx = clamped;
        else if (item == isc_info_read_seq_count && rseq) *rseq = clamped;

        p = itemEnd;
    }
}

inline void parseDetailedRelationCounts(
    std::span<const unsigned char> buf,
    std::map<int, CountInfo>& counts)
{
    counts.clear();

    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();
    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0
            || item == isc_info_truncated || item == isc_info_error)
        {
            break;
        }
        if (end - p < 2)
            break;
        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            break;

        const unsigned char* const itemEnd = p + len;
        while (itemEnd - p >= 6)
        {
            const int relId = static_cast<int>(readUInt16LE(p));
            const int val = static_cast<int>(readInt32LE(p + 2));

            CountInfo& info = counts[relId];
            if (item == isc_info_insert_count) info.inserts = val;
            else if (item == isc_info_update_count) info.updates = val;
            else if (item == isc_info_delete_count) info.deletes = val;
            else if (item == isc_info_read_idx_count) info.readIndex = val;
            else if (item == isc_info_read_seq_count) info.readSequence = val;

            p += 6;
        }

        p = itemEnd;
    }
}

inline int parseSqlRecordsAffected(std::span<const unsigned char> buf) noexcept
{
    int64_t total = 0;
    const unsigned char* p = buf.data();
    const unsigned char* const end = p + buf.size();
    while (p < end)
    {
        const unsigned char item = *p++;
        if (item == isc_info_end || item == 0
            || item == isc_info_truncated || item == isc_info_error)
        {
            break;
        }
        if (end - p < 2)
            break;
        const uint32_t len = readUInt16LE(p);
        p += 2;
        if (static_cast<size_t>(end - p) < len)
            break;

        const unsigned char* const itemEnd = p + len;
        if (item == isc_info_sql_records)
        {
            const unsigned char* sp = p;
            while (sp < itemEnd)
            {
                const unsigned char subitem = *sp++;
                if (subitem == isc_info_end || subitem == 0
                    || subitem == isc_info_truncated || subitem == isc_info_error)
                {
                    break;
                }
                if (itemEnd - sp < 2)
                    break;
                const uint32_t sublen = readUInt16LE(sp);
                sp += 2;
                if (static_cast<size_t>(itemEnd - sp) < sublen)
                    break;
                const int64_t count = readVarIntLE(sp, sublen);
                sp += sublen;

                if (subitem == isc_info_req_insert_count
                    || subitem == isc_info_req_update_count
                    || subitem == isc_info_req_delete_count)
                {
                    total += count;
                }
            }
        }
        p = itemEnd;
    }
    return clampToInt(total);
}

} // namespace fr::fbcpp_info

#endif // FR_FBCPP_INFO_BUFFER_H
