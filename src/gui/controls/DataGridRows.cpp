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

#include <wx/datetime.h>
#include <wx/ffile.h>
#include <wx/numformatter.h>
#include <wx/textbuf.h>

#include <algorithm>
#include <bitset>
#include <cmath>
#include <string>

#include "core/FRError.h"
#include "core/FRInt128.h"
#include "core/FRDecimal.h"
#include "core/Observer.h"
#include "core/ProgressIndicator.h"
#include "core/StringUtils.h"
#include "gui/controls/DataGridFilterUtils.h"
#include "gui/controls/DataGridRowBuffer.h"
#include "gui/controls/DataGridRows.h"
#include "engine/db/IDatabase.h"
#include "engine/db/ITransaction.h"
#include "engine/db/IStatement.h"
#include "engine/db/IBlob.h"
#include "metadata/CharacterSet.h"
#include "metadata/column.h"
#include "metadata/database.h"
#include "metadata/table.h"

using namespace fr;

namespace
{

const char kHexUpper[16] = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
};

const char kHexLower[16] = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
};

wxString formatOctetsHexUpper(const std::string& value)
{
    const size_t len = value.length();
    if (len == 16)
    {
        char out[36];
        const uint8_t* b = reinterpret_cast<const uint8_t*>(value.data());
        size_t pos = 0;
        for (size_t i = 0; i < 16; ++i)
        {
            if (i == 4 || i == 6 || i == 8 || i == 10)
                out[pos++] = '-';
            out[pos++] = kHexUpper[b[i] >> 4];
            out[pos++] = kHexUpper[b[i] & 0x0F];
        }
        return wxString::FromAscii(out, 36);
    }

    std::string out;
    out.resize(len * 2);
    const uint8_t* b = reinterpret_cast<const uint8_t*>(value.data());
    for (size_t i = 0; i < len; ++i)
    {
        out[i * 2] = kHexUpper[b[i] >> 4];
        out[i * 2 + 1] = kHexUpper[b[i] & 0x0F];
    }
    return wxString::FromAscii(out.data(), out.size());
}

void appendBinaryBlobHex(std::string& out, const uint8_t* data, int size)
{
    for (int i = 0; i < size; i += 8)
    {
        int last = std::min(8, size - i);
        for (int j = 0; j < last; ++j)
        {
            const uint8_t byte = data[i + j];
            out.push_back(kHexUpper[byte >> 4]);
            out.push_back(kHexUpper[byte & 0x0F]);
        }
        out.push_back(' ');
        if (((i + 8) % 32) == 0)
            out.push_back('\n');
    }
}

void appendHexU32Lower(std::string& out, uint32_t v)
{
    for (int shift = 28; shift >= 0; shift -= 4)
        out.push_back(kHexLower[(v >> shift) & 0x0F]);
}

} // namespace


GridCellFormats::GridCellFormats()
    : ConfigCache(config())
{
}

GridCellFormats& GridCellFormats::get()
{
    static GridCellFormats gcf;
    return gcf;
}

void GridCellFormats::loadFromConfig()
{
    floatingPointPrecisionM = config().get("NumberPrecision", 2);
    if (!config().get("ReformatNumbers", false))
        floatingPointPrecisionM = -1;

    dateFormatM = config().get("DateFormat", wxString("D.M.Y"));
    timeFormatM = config().get("TimeFormat", wxString("H:M:S.T"));
    timestampFormatM = config().get("TimestampFormat",
        wxString("D.N.Y H:M:S.T"));
    if (timestampFormatM == "D.N.Y, H:M:S.T")
    {
        timestampFormatM = "D.N.Y H:M:S.T";
        config().setValue("TimestampFormat", timestampFormatM);
    }
    showTimezoneInfoM = (ShowTimezoneInfoType)config().get("ShowTimezoneInfo", int(tzName));

    maxBlobKBytesM = config().get("DataGridFetchBlobAmount", 1);
    showBinaryBlobContentM = config().get("GridShowBinaryBlobs", false);
    showBlobContentM = config().get("DataGridFetchBlobs", true);
    showMultilineTextM = config().get("gridShowMultilineText", false);
}

template<typename T>
wxString GridCellFormats::format(T value)
{
    ensureCacheValid();

    if (floatingPointPrecisionM >= 0 && floatingPointPrecisionM <= 18)
        return wxString::Format("%.*f", floatingPointPrecisionM, value);
    return wxString::Format("%f", value);
}

wxString GridCellFormats::formatDate(int year, int month, int day)
{
    ensureCacheValid();

    wxString result;
    for (wxString::const_iterator c = dateFormatM.begin();
        c != dateFormatM.end(); c++)
    {
        switch (wxChar(*c))
        {
            case 'd':
                result += wxString::Format("%d", day);
                break;
            case 'D':
                result += wxString::Format("%02d", day);
                break;
            case 'm':
                result += wxString::Format("%d", month);
                break;
            case 'M':
                result += wxString::Format("%02d", month);
                break;
            case 'y':
                result += wxString::Format("%02d", year % 100);
                break;
            case 'Y':
                result += wxString::Format("%04d", year);
                break;
            default:
                result += *c;
                break;
        }
    }
    return result;
}

bool getNumber(wxString::iterator& ci, wxString::iterator& end, int& toSet)
{
    wxString num;
    while (ci != end)
    {
        wxChar c = (wxChar)*ci;
        if (c < wxChar('0') || c > wxChar('9'))
            break;
        num += c;
        ++ci;
    }
    long l;
    if (num.IsEmpty() || !num.ToLong(&l))
        return false;
    toSet = l;
    return true;
}

bool GridCellFormats::parseDate(wxString::iterator& start,
    wxString::iterator end, bool consumeAll, int& year, int& month, int& day)
{
    ensureCacheValid();

    for (wxString::iterator c = dateFormatM.begin();
        c != dateFormatM.end() && start != end; ++c)
    {
        switch ((wxChar)*c)
        {
            case 'd':
            case 'D':
                if (!consumeAll && (*start < wxChar('0') || *start > wxChar('9')))
                    return true;
                if (!(getNumber(start, end, day) && day >= 1 && day <= 31))
                    return false;
                break;
            case 'm':
            case 'M':
                if (!consumeAll && (*start < wxChar('0') || *start > wxChar('9')))
                    return true;
                if (!(getNumber(start, end, month) && month >= 1 && month <= 12))
                    return false;
                break;
            case 'y':
                if (!consumeAll && (*start < wxChar('0') || *start > wxChar('9')))
                    return true;
                if (!getNumber(start, end, year))
                    return false;
                // see http://www.firebirdsql.org/doc/contrib/FirebirdDateLiterals.html
                if (year < 100)
                {
                    int thisYear = wxDateTime::Now().GetYear();
                    int cy = thisYear / 100;
                    int yearBefore = 100 * cy + year;
                    int yearAfter = yearBefore;
                    if (yearBefore > thisYear)
                        yearBefore -= 100;
                    else
                        yearAfter += 100;
                    if (thisYear - yearBefore <= yearAfter - thisYear)
                        year = yearBefore;
                    else
                        year = yearAfter;
                }
                break;
            case 'Y':
                if (!consumeAll && (*start < wxChar('0') || *start > wxChar('9')))
                    return true;
                if (!getNumber(start, end, year))
                    return false;
                break;
            default:        // other characters must match
                if (*c != *start)
                    return !consumeAll;
                ++start;
                break;
        }
    }
    return true;
}

wxString GridCellFormats::formatTime(IBPP::Time &t, bool hasTz, Database* db)
{
    ensureCacheValid();

    int hour, minute, second, tenththousands;
    t.GetTime(hour, minute, second, tenththousands);

    wxString result;
    for (wxString::iterator c = timeFormatM.begin(); c != timeFormatM.end();
        c++)
    {
        switch ((wxChar)*c)
        {
            case 'h':
                result += wxString::Format("%d", hour);
                break;
            case 'H':
                result += wxString::Format("%02d", hour);
                break;
            case 'm':
                result += wxString::Format("%d", minute);
                break;
            case 'M':
                result += wxString::Format("%02d", minute);
                break;
            case 's':
                result += wxString::Format("%d", second);
                break;
            case 'S':
                result += wxString::Format("%02d", second);
                break;
            case 'T':
                result += wxString::Format("%03d", tenththousands / 10);
                break;
            default:
                result += *c;
                break;
        }
    }
    formatAppendTz(result, t, hasTz, db);
    return result;
}

int GridCellFormats::maxBlobBytesToFetch()
{
    ensureCacheValid();
    return (maxBlobKBytesM > 0) ? 1024 * maxBlobKBytesM : INT_MAX;
}

bool GridCellFormats::parseTime(wxString::iterator& start,
    wxString::iterator end, int& hr, int& mn, int& sc, int& ml)
{
    ensureCacheValid();

    for (wxString::iterator c = timeFormatM.begin();
        c != timeFormatM.end() && start != end; c++)
    {
        switch ((wxChar)*c)
        {
            case 'h':
            case 'H':
                if (!(getNumber(start, end, hr) && hr >= 0 && hr <= 23))
                    return false;
                break;
            case 'm':
            case 'M':
                if (!(getNumber(start, end, mn) && mn >= 0 && mn <= 59))
                    return false;
                break;
            case 's':
            case 'S':
                if (!(getNumber(start, end, sc) && sc >= 0 && sc <= 59))
                    return false;
                break;
            case 'T':
                if (!(getNumber(start, end, ml) && ml >= 0 && ml <= 999))
                    return false;
                break;
            default:        // other characters must match
                if (*c != *start)
                    return false;
                start++;
                break;
        }
    }
    return true;
}

wxString GridCellFormats::formatTimestamp(IBPP::Timestamp &ts, bool hasTz,
    Database* db)
{
    ensureCacheValid();

    int year, month, day, hour, minute, second, tenththousands;
    ts.GetDate(year, month, day);
    ts.GetTime(hour, minute, second, tenththousands);

    wxString result;
    for (wxString::iterator c = timestampFormatM.begin();
        c != timestampFormatM.end(); c++)
    {
        switch ((wxChar)*c)
        {
            case 'd':
                result += wxString::Format("%d", day);
                break;
            case 'D':
                result += wxString::Format("%02d", day);
                break;
            case 'n':
                result += wxString::Format("%d", month);
                break;
            case 'N':
                result += wxString::Format("%02d", month);
                break;
            case 'y':
                result += wxString::Format("%02d", year % 100);
                break;
            case 'Y':
                result += wxString::Format("%04d", year);
                break;
            case 'h':
                result += wxString::Format("%d", hour);
                break;
            case 'H':
                result += wxString::Format("%02d", hour);
                break;
            case 'm':
                result += wxString::Format("%d", minute);
                break;
            case 'M':
                result += wxString::Format("%02d", minute);
                break;
            case 's':
                result += wxString::Format("%d", second);
                break;
            case 'S':
                result += wxString::Format("%02d", second);
                break;
            case 'T':
                result += wxString::Format("%03d", tenththousands / 10);
                break;
            default:
                result += *c;
                break;
        }
    }
    formatAppendTz(result, ts, hasTz, db);

    return result;
}

void GridCellFormats::formatAppendTz(wxString &s, IBPP::Time &t, bool hasTz,
    Database* db)
{
    if ((!hasTz) ||
        (showTimezoneInfoM == tzNone))
        return;

    int timezone = t.GetTimezone();
    if (!t.IsTimeZoneGmtFallback() && timezone == IBPP::Time::TZ_NONE)
    {
        if (db)
        {
            TimezoneInfo defTz = db->getDefaultTimezone();
            if (defTz.id != 0)
                timezone = defTz.id;
            else
                return;
        }
        else
            return;
    }

    if (showTimezoneInfoM == tzRawId)
    {
        if (t.IsTimeZoneGmtFallback())
            timezone = 0;
        s += wxString::Format(" (%05d)", timezone);
    }
    else
    {
        wxString tzName;
        if (t.IsTimeZoneGmtFallback())
            tzName = "GMT*";
        else if (db)
            tzName = db->getTimezoneName(timezone);
        else
            tzName = wxString::Format("TZ %d", timezone);
        s += wxString::Format(" (%s)", tzName);
    }
}

bool GridCellFormats::parseTimestamp(wxString::iterator& start,
    wxString::iterator end, int& year, int& month, int& day,
    int& hr, int& mn, int& sc, int& ml)
{
    ensureCacheValid();

    for (wxString::iterator c = timestampFormatM.begin();
        c != timestampFormatM.end() && start != end; ++c)
    {
        switch ((wxChar)*c)
        {
            case 'd':
            case 'D':
                if (*start < wxChar('0') || *start > wxChar('9'))
                    return true;
                if (!(getNumber(start, end, day) && day >= 1 && day <= 31))
                    return false;
                break;
            case 'n':
            case 'N':
                if (*start < wxChar('0') || *start > wxChar('9'))
                    return true;
                if (!(getNumber(start, end, month) && month >= 1 && month <= 12))
                    return false;
                break;
            case 'y':
                if (*start < wxChar('0') || *start > wxChar('9'))
                    return true;
                if (!getNumber(start, end, year))
                    return false;
                // see http://www.firebirdsql.org/doc/contrib/FirebirdDateLiterals.html
                if (year < 100)
                {
                    int thisYear = wxDateTime::Now().GetYear();
                    int cy = thisYear / 100;
                    int yearBefore = 100 * cy + year;
                    int yearAfter = yearBefore;
                    if (yearBefore > thisYear)
                        yearBefore -= 100;
                    else
                        yearAfter += 100;
                    if (thisYear - yearBefore <= yearAfter - thisYear)
                        year = yearBefore;
                    else
                        year = yearAfter;
                }
                break;
            case 'Y':
                if (*start < wxChar('0') || *start > wxChar('9'))
                    return true;
                if (!getNumber(start, end, year))
                    return false;
                break;
            case 'h':
            case 'H':
                if (!(getNumber(start, end, hr) && hr >= 0 && hr <= 23))
                    return false;
                break;
            case 'm':
            case 'M':
                if (!(getNumber(start, end, mn) && mn >= 0 && mn <= 59))
                    return false;
                break;
            case 's':
            case 'S':
                if (!(getNumber(start, end, sc) && sc >= 0 && sc <= 59))
                    return false;
                break;
            case 'T':
                if (!(getNumber(start, end, ml) && ml >= 0 && ml <= 999))
                    return false;
                break;
            default:        // other characters must match
                if (*c != *start)
                {
                    if ((*c == ' ' || *c == ',') && (*start == ' ' || *start == ','))
                    {
                        while (start != end && (*start == ' ' || *start == ','))
                            ++start;
                        while ((c + 1) != timestampFormatM.end() && (*(c + 1) == ' ' || *(c + 1) == ','))
                            ++c;
                        break;
                    }
                    return false;
                }
                ++start;
                break;
        }
    }
    return true;
}

bool GridCellFormats::showBinaryBlobContent()
{
    ensureCacheValid();
    return showBinaryBlobContentM;
}

bool GridCellFormats::showBlobContent()
{
    ensureCacheValid();
    return showBlobContentM;
}

bool GridCellFormats::showMultilineText()
{
    ensureCacheValid();
    return showMultilineTextM;
}

void GridCellFormats::warmCache()
{
    ensureCacheValid();
}

// ResultsetColumnDef class
ResultsetColumnDef::ResultsetColumnDef(const wxString& name, bool readonly,
    bool nullable)
    : nameM(name), readOnlyM(readonly), nullableM(nullable)
{
}

ResultsetColumnDef::~ResultsetColumnDef()
{
}

const wxString* ResultsetColumnDef::getDirectCachedString(
    const DataGridRowBuffer*) const
{
    return nullptr;
}

wxString ResultsetColumnDef::getAsCachedString(
    const DataGridRowBuffer* buffer, Database* db) const
{
    return const_cast<ResultsetColumnDef*>(this)->getAsString(
        const_cast<DataGridRowBuffer*>(buffer), db);
}

int ResultsetColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database* db) const
{
    wxString valA = getAsCachedString(a, db);
    wxString valB = getAsCachedString(b, db);

    double numA = 0, numB = 0;
    if (valA.ToDouble(&numA) && valB.ToDouble(&numB))
    {
        if (numA < numB)
            return -1;
        if (numA > numB)
            return 1;
        return 0;
    }
    return valA.CmpNoCase(valB);
}

// needed to avoid strange date&time formatting if such column is PK/UNQ
wxString ResultsetColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    return getAsString(buffer, nullptr);
}

wxString ResultsetColumnDef::getName()
{
    return nameM;
}

unsigned ResultsetColumnDef::getIndex()
{
    return 0;
}

bool ResultsetColumnDef::isNumeric()
{
    return false;
}

bool ResultsetColumnDef::isReadOnly()
{
    return readOnlyM;
}

bool ResultsetColumnDef::isNullable()
{
    return nullableM;
}

// DummyColumnDef class
class DummyColumnDef : public ResultsetColumnDef
{
public:
    DummyColumnDef(const wxString& name);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv*, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv*, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

DummyColumnDef::DummyColumnDef(const wxString& name)
    : ResultsetColumnDef(name)
{
}

wxString DummyColumnDef::getAsString(DataGridRowBuffer*, Database*)
{
    return "[...]";
}

unsigned DummyColumnDef::getBufferSize()
{
    return 0;
}

void DummyColumnDef::setValue(DataGridRowBuffer* /*buffer*/, unsigned /*col*/,
    const IBPP::Statement& /*statement*/, wxMBConv* /*converter*/, Database* /*db*/)
{
}

void DummyColumnDef::setValue(DataGridRowBuffer* /*buffer*/, unsigned /*col*/,
    fr::IStatementPtr /*statement*/, wxMBConv* /*converter*/, Database* /*db*/)
{
}

void DummyColumnDef::setFromString(DataGridRowBuffer* /* buffer */,
         const wxString& /* source */)
{
}

// IntegerColumnDef class
class IntegerColumnDef : public ResultsetColumnDef
{
private:
    short scaleM;
    unsigned offsetM;
public:
    IntegerColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, short scale);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int IntegerColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int va = 0, vb = 0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

IntegerColumnDef::IntegerColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable, short scale)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        scaleM(scale)
{
}

wxString IntegerColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    int value;
    wxString result;
    int numStart;

    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;
    result = wxString::Format("%d", value);
    if (scaleM > 0)
    {
        numStart = (result.GetChar(0) == '-') ? 1 : 0;

        while (result.length() < scaleM + numStart + 1)
            result.insert(numStart, "0");

        result.insert(result.length() - scaleM,
                      wxNumberFormatter::GetDecimalSeparator());
    }
    return result;
}

void IntegerColumnDef::setFromString(DataGridRowBuffer* buffer,
        const wxString& source)
{
    wxASSERT(buffer);
    wxString localSource = normalizeNumericInput(source, scaleM == 0);

    if (scaleM > 0)
    {
        int decimalSeparatorIdx = localSource.rfind('.');
        int localSourceScale;

        if (decimalSeparatorIdx != wxString::npos)
        {
            localSource.erase(decimalSeparatorIdx, 1);
            localSourceScale = localSource.Length() - decimalSeparatorIdx;
        }
        else
            localSourceScale = 0;

        // remove numbers if we are too big
        if (localSourceScale > scaleM)
            localSource.erase(localSource.Length() - localSourceScale + scaleM);
        // add 0 if we are too small
        while (localSourceScale < scaleM)
        {
            localSource = localSource + _("0");
            localSourceScale++;
        }
    }

    long value;
    if (!localSource.ToLong(&value))
        throw FRError(_("Invalid integer numeric value"));
    buffer->setValue(offsetM, (int)value);
}

unsigned IntegerColumnDef::getBufferSize()
{
    return sizeof(int);
}

bool IntegerColumnDef::isNumeric()
{
    return true;
}

void IntegerColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    int value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void IntegerColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, statement->getInt32(col - 1));
}

// Int64ColumnDef class
class Int64ColumnDef : public ResultsetColumnDef
{
private:
    short scaleM;
    unsigned offsetM;
public:
    Int64ColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, short scale);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int Int64ColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int64_t va = 0, vb = 0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

Int64ColumnDef::Int64ColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable, short scale)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        scaleM(scale)
{
}

wxString Int64ColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    int64_t value;
    wxString result;
    int numStart;

    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;
    result = wxLongLong(value).ToString();
    if (scaleM > 0)
    {
        numStart = (result.GetChar(0) == '-') ? 1 : 0;

        while (result.length() < scaleM + numStart + 1)
            result.insert(numStart, "0");

        result.insert(result.length() - scaleM,
                      wxNumberFormatter::GetDecimalSeparator());
    }
    return result;
}

void Int64ColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    wxString localSource = normalizeNumericInput(source, scaleM == 0);

    if (scaleM > 0)
    {
        int decimalSeparatorIdx = localSource.rfind('.');
        int localSourceScale;

        if (decimalSeparatorIdx != wxString::npos)
        {
            localSource.erase(decimalSeparatorIdx, 1);
            localSourceScale = localSource.Length() - decimalSeparatorIdx;
        }
        else
            localSourceScale = 0;

        // remove numbers if we are too big
        if (localSourceScale > scaleM)
            localSource.erase(localSource.Length() - localSourceScale + scaleM);
        // add 0 if we are too small
        while (localSourceScale < scaleM)
        {
            localSource = localSource + _("0");
            localSourceScale++;
        }
    }

    wxLongLong_t ll;
    if (localSource.ToLongLong(&ll))
    {
        buffer->setValue(offsetM, (int64_t)ll);
        return;
    }

    // perhaps underlying library doesn't support 64bit, we try 32:
    long l;
    if (!localSource.ToLong(&l)) // nope, that fails as well
        throw FRError(_("Invalid 64bit numeric value"));
    buffer->setValue(offsetM, (int64_t)l);
}

unsigned Int64ColumnDef::getBufferSize()
{
    return sizeof(int64_t);
}

bool Int64ColumnDef::isNumeric()
{
    return true;
}

void Int64ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    int64_t value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void Int64ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, statement->getInt64(col - 1));
}

// Int128ColumnDef class
class Int128ColumnDef : public ResultsetColumnDef
{
private:
    short scaleM;
    unsigned offsetM;
public:
    Int128ColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, short scale);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int Int128ColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int128_t va = 0, vb = 0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

Int128ColumnDef::Int128ColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable, short scale)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        scaleM(scale)
{
}

wxString Int128ColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    int128_t value;
    wxString result;
    int numStart;

    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;
    result = Int128ToString(value);
    if (scaleM > 0)
    {
        numStart = (result.GetChar(0) == '-') ? 1 : 0;

        while (result.length() < scaleM + numStart + 1)
            result.insert(numStart, "0");

        result.insert(result.length() - scaleM,
                      wxNumberFormatter::GetDecimalSeparator());
    }
    return result;
}

void Int128ColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    int128_t v128 = 0;
    int decimalSeparatorIdx, localSourceScale;
    wxString errMsg;
    wxString localSource = normalizeNumericInput(source, scaleM == 0);

    if (scaleM > 0)
    {
        decimalSeparatorIdx = localSource.rfind('.');

        if (decimalSeparatorIdx != wxString::npos)
        {
            localSource.erase(decimalSeparatorIdx, 1);
            localSourceScale = localSource.Length() - decimalSeparatorIdx;
        }
        else
            localSourceScale = 0;

        // remove numbers if we are to big
        if (localSourceScale > scaleM)
            localSource.erase(localSource.Length() - localSourceScale + scaleM);
        // add 0 if we are to small
        while (localSourceScale < scaleM)
        {
            localSource = localSource + _("0");
            localSourceScale++;
        }
    }

    if (!StringToInt128(localSource, &v128, errMsg))
        throw FRError(errMsg);
    buffer->setValue(offsetM, v128);
}

unsigned Int128ColumnDef::getBufferSize()
{
    return sizeof(int128_t);
}

bool Int128ColumnDef::isNumeric()
{
    return true;
}

void Int128ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    IBPP::ibpp_int128_t value;
    statement->Get(col, value);
    buffer->setValue(offsetM, *reinterpret_cast<int128_t*>(&value));
}

void Int128ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    int128_t value;
    wxString errMsg;
    StringToInt128(wxString::FromUTF8(statement->getString(col - 1)), &value, errMsg);
    buffer->setValue(offsetM, value);
}

// DBKeyColumnDef class
class DBKeyColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
    unsigned sizeM;
public:
    DBKeyColumnDef(const wxString& name, unsigned offset, unsigned size);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
    void getDBKey(IBPP::DBKey& dbkey, DataGridRowBuffer* buffer);
    void getDBKey(fr::DBKey& dbkey, DataGridRowBuffer* buffer);
};

DBKeyColumnDef::DBKeyColumnDef(const wxString& name, unsigned offset,
    unsigned size)
    : ResultsetColumnDef(name, true, false), offsetM(offset), sizeM(size)
{
}

wxString DBKeyColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    const int chunks = static_cast<int>(sizeM / 8);
    std::string out;
    out.reserve(static_cast<size_t>(chunks) * 18);
    for (int i = 0; i < chunks; i++)
    {
        if (i > 0)
            out.push_back('-');
        int v1 = 0, v2 = 0;
        buffer->getValue(offsetM + i * 8, v1);
        buffer->getValue(offsetM + i * 8 + 4, v2);
        appendHexU32Lower(out, static_cast<uint32_t>(v1));
        out.push_back(':');
        appendHexU32Lower(out, static_cast<uint32_t>(v2));
    }
    return wxString::FromAscii(out.data(), out.size());
}

void DBKeyColumnDef::setFromString(DataGridRowBuffer* /*buffer*/,
    const wxString& /*source*/)
{
    // should never be editable
}

unsigned DBKeyColumnDef::getBufferSize()
{
    return sizeM;
}

bool DBKeyColumnDef::isNumeric()
{
    return false;
}

void DBKeyColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    IBPP::DBKey ibppValue;
    statement->Get(col, ibppValue);
    fr::DBKey value{};
    ibppValue.GetKey(value.data(), 8);
    buffer->setValue(offsetM, value);
}

void DBKeyColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    if (sizeM == 0)
        return;
    std::vector<uint8_t> raw(sizeM, 0);
    statement->getBytes(col - 1, raw.data(), (int)sizeM);
    for (unsigned pos = 0; pos < sizeM; pos += 8)
    {
        fr::DBKey chunk{};
        unsigned toCopy = std::min(8u, sizeM - pos);
        std::memcpy(chunk.data(), raw.data() + pos, toCopy);
        buffer->setValue(offsetM + pos, chunk);
    }
}

void DBKeyColumnDef::getDBKey(IBPP::DBKey& dbkey, DataGridRowBuffer* buffer)
{
    wxASSERT(buffer);
    fr::DBKey value{};
    buffer->getValue(offsetM, value, 8);
    dbkey.SetKey(value.data(), (int)sizeM);
}

void DBKeyColumnDef::getDBKey(fr::DBKey& dbkey, DataGridRowBuffer* buffer)
{
    wxASSERT(buffer);
    dbkey.fill(0);
    buffer->getValue(offsetM, dbkey, 8);
}

// DateColumnDef class
class DateColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
public:
    DateColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable);
    virtual wxString getAsFirebirdString(DataGridRowBuffer* buffer);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int DateColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int va = 0, vb = 0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

DateColumnDef::DateColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset)
{
}

wxString DateColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    int value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;

    IBPP::Date date(value);
    int year, month, day;
    date.GetDate(year, month, day);
    return GridCellFormats::get().formatDate(year, month, day);
}

wxString DateColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    wxASSERT(buffer);
    int value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;

    IBPP::Date date(value);
    int year, month, day;
    date.GetDate(year, month, day);
    return wxString::Format("%d-%d-%d", year, month, day);
}

void DateColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    IBPP::Date idt;
    idt.Today();
    int y = idt.Year();  // defaults
    int m = idt.Month();
    int d = idt.Day();

    wxString temp(source);
    temp.Trim(true).Trim(false);

    if (temp.CmpNoCase("TOMORROW") == 0)
        idt.Add(1);
    else if (temp.CmpNoCase("YESTERDAY") == 0)
        idt.Add(-1);
    else if (temp.CmpNoCase("DATE") != 0
        && temp.CmpNoCase("NOW") != 0
        && temp.CmpNoCase("TODAY") != 0
        && temp.CmpNoCase("CURRENT_DATE") != 0
        && temp.CmpNoCase("CURRENT_TIMESTAMP") != 0)
    {
        wxString::iterator it = temp.begin();
        if (!GridCellFormats::get().parseDate(it, temp.end(), true, y, m, d))
            throw FRError(_("Cannot parse date"));
        idt.SetDate(y, m, d);
    }
    buffer->setValue(offsetM, idt.GetDate());
}

unsigned DateColumnDef::getBufferSize()
{
    return sizeof(int);
}

void DateColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    IBPP::Date value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value.GetDate());
}

void DateColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    int y = 0, m = 0, d = 0;
    statement->getDate(col - 1, y, m, d);
    IBPP::Date value(y, m, d);
    buffer->setValue(offsetM, value.GetDate());
}

// TimeColumnDef class
class TimeColumnDef : public ResultsetColumnDef
{
private:
    bool withTimezoneM;
    unsigned offsetM;
    bool readFromBuffer(DataGridRowBuffer* buffer, IBPP::Time &t);
    void writeToBuffer(DataGridRowBuffer* buffer, IBPP::Time &t);
public:
    TimeColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, bool withTimezone);
    virtual wxString getAsFirebirdString(DataGridRowBuffer* buffer);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int TimeColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int va = 0, vb = 0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    return (va < vb) ? -1 : ((va > vb) ? 1 : 0);
}

TimeColumnDef::TimeColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable, bool withTimezone)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        withTimezoneM(withTimezone)
{
}

bool TimeColumnDef::readFromBuffer(DataGridRowBuffer* buffer, IBPP::Time &t)
{
    wxASSERT(buffer);
    int vTime;
    IBPP::Time::TimezoneMode tzMode;
    int vTimezone = 0;

    if (!buffer->getValue(offsetM, vTime))
        return false;

    if (withTimezoneM)
    {
        bool vIsGmtFallback;
        if (!buffer->getValue32(offsetM + sizeof(int),
                                vTimezone, vIsGmtFallback))
            return false;

        tzMode = IBPP::Time::tmTimezone;
        if (vIsGmtFallback)
            tzMode = IBPP::Time::tmTimezoneGmtFallback;
    }
    else
    {
        tzMode = IBPP::Time::tmNone;
        vTimezone = IBPP::Time::TZ_NONE;
    }
    t.SetTime(tzMode, vTime, vTimezone);
    return true;
}

void TimeColumnDef::writeToBuffer(DataGridRowBuffer* buffer, IBPP::Time &t)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, t.GetTime());
    if (withTimezoneM)
        buffer->setValue32(offsetM + sizeof(int),
            t.GetTimezone(), t.IsTimeZoneGmtFallback());
}

wxString TimeColumnDef::getAsString(DataGridRowBuffer* buffer, Database* db)
{
    IBPP::Time time;

    if (!readFromBuffer(buffer, time))
        return wxEmptyString;

    return GridCellFormats::get().formatTime(time, withTimezoneM, db);
}

wxString TimeColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    IBPP::Time time;

    if (!readFromBuffer(buffer, time))
        return wxEmptyString;

    int hour, minute, second, tenththousands;
    time.GetTime(hour, minute, second, tenththousands);
    return wxString::Format("%d:%d:%d.%d", hour, minute, second,
        tenththousands / 10);
}

void TimeColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    IBPP::Time itm;
    itm.Now();

    wxString temp(source);
    temp.Trim(true).Trim(false);

    if (temp.CmpNoCase("TIME") != 0 && temp.CmpNoCase("NOW") != 0)
    {
        wxString::iterator it = temp.begin();
        int hr = 0, mn = 0, sc = 0, ms = 0;
        if (!GridCellFormats::get().parseTime(it, temp.end(), hr, mn, sc, ms))
            throw FRError(_("Cannot parse time"));
        itm.SetTime(IBPP::Time::tmNone, hr, mn, sc, 10 * ms, IBPP::Time::TZ_NONE, nullptr);
    }
    writeToBuffer(buffer, itm);
}

unsigned TimeColumnDef::getBufferSize()
{
    int result = sizeof(int);
    if (withTimezoneM)
        result += sizeof(int);
    return result;
}

void TimeColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    IBPP::Time value;
    statement->Get(col, value);
    writeToBuffer(buffer, value);
}

void TimeColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    if (withTimezoneM)
    {
        int h = 0, m = 0, s = 0, t = 0, tzId = 0;
        std::string tzName;
        statement->getTimeTz(col - 1, h, m, s, t, tzId, tzName);
        IBPP::Time value;
        value.SetTime(IBPP::Time::tmTimezone, h, m, s, t, tzId,
            tzName.empty() ? nullptr : tzName.c_str());
        writeToBuffer(buffer, value);
    }
    else
    {
        int h = 0, m = 0, s = 0, t = 0;
        statement->getTime(col - 1, h, m, s, t);
        IBPP::Time value;
        value.SetTime(IBPP::Time::tmNone, h, m, s, t, 0, nullptr);
        writeToBuffer(buffer, value);
    }
}

// TimestampColumnDef class
class TimestampColumnDef : public ResultsetColumnDef
{
private:
    bool withTimezoneM;
    unsigned offsetM;
    bool readFromBuffer(DataGridRowBuffer* buffer, IBPP::Timestamp &ts);
    void writeToBuffer(DataGridRowBuffer* buffer, IBPP::Timestamp &ts);
public:
    TimestampColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, bool withTimezone);
    virtual wxString getAsFirebirdString(DataGridRowBuffer* buffer);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int TimestampColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    int da = 0, dbVal = 0;
    a->getValue(offsetM, da);
    b->getValue(offsetM, dbVal);
    if (da != dbVal)
        return (da < dbVal) ? -1 : 1;
    int ta = 0, tb = 0;
    a->getValue(offsetM + sizeof(int), ta);
    b->getValue(offsetM + sizeof(int), tb);
    return (ta < tb) ? -1 : ((ta > tb) ? 1 : 0);
}

TimestampColumnDef::TimestampColumnDef(const wxString& name, unsigned offset,
    bool readOnly, bool nullable, bool withTimezone)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        withTimezoneM(withTimezone)
{
}

void TimestampColumnDef::writeToBuffer(DataGridRowBuffer* buffer, IBPP::Timestamp &ts)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, ts.GetDate());
    buffer->setValue(offsetM + sizeof(int), ts.GetTime());
    if (withTimezoneM)
        buffer->setValue32(offsetM + sizeof(int) * 2,
            ts.GetTimezone(), ts.IsTimeZoneGmtFallback());
}

bool TimestampColumnDef::readFromBuffer(DataGridRowBuffer* buffer, IBPP::Timestamp &ts)
{
    wxASSERT(buffer);
    int vDate, vTime;
    IBPP::Time::TimezoneMode tzMode;

    if (!buffer->getValue(offsetM, vDate))
        return false;

    if (!buffer->getValue(offsetM + sizeof(int), vTime))
        return false;

    int vTimezone = 0;
    if (withTimezoneM)
    {
        bool vIsGmtFallback;
        if (!buffer->getValue32(offsetM + sizeof(int) * 2,
                                vTimezone, vIsGmtFallback))
            return false;

        tzMode = IBPP::Time::tmTimezone;
        if (vIsGmtFallback)
            tzMode = IBPP::Time::tmTimezoneGmtFallback;
    }
    else
    {
        tzMode = IBPP::Time::tmNone;
        vTimezone = IBPP::Time::TZ_NONE;
    }

    ts.SetDate(vDate);
    ts.SetTime(tzMode, vTime, vTimezone);

    return true;
}

wxString TimestampColumnDef::getAsString(DataGridRowBuffer* buffer, Database* db)
{
    IBPP::Timestamp ts;

    if (!readFromBuffer(buffer, ts))
        return wxEmptyString;

    return GridCellFormats::get().formatTimestamp(ts, withTimezoneM, db);
}

wxString TimestampColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    IBPP::Timestamp ts;

    if (!readFromBuffer(buffer, ts))
        return wxEmptyString;

    int year, month, day, hour, minute, second, tenththousands;
    ts.GetDate(year, month, day);
    ts.GetTime(hour, minute, second, tenththousands);

    return wxString::Format("%d-%d-%d %d:%d:%d.%d", year, month, day,
        hour, minute, second, tenththousands / 10);
}

void TimestampColumnDef::setFromString(DataGridRowBuffer* buffer,
        const wxString& source)
{
    wxASSERT(buffer);
    IBPP::Timestamp its;
    its.Today(); // defaults to no time

    wxString temp(source);
    temp.Trim(true).Trim(false);

    if (temp.CmpNoCase("TOMORROW") == 0)
        its.Add(1);
    else if (temp.CmpNoCase("YESTERDAY") == 0)
        its.Add(-1);
    else if ((temp.CmpNoCase("NOW") == 0) || 
             (temp.CmpNoCase("CURRENT_TIMESTAMP") == 0))
        its.Now(); // with time
    else if (temp.CmpNoCase("DATE") != 0
        && temp.CmpNoCase("TODAY") != 0)
    {
        // get date
        int y = its.Year();  // defaults
        int m = its.Month();
        int d = its.Day();
        int hr = 0, mn = 0, sc = 0, ms = 0;
        wxString::iterator it = temp.begin();
        if (!GridCellFormats::get().parseTimestamp(it, temp.end(),
            y, m, d, hr, mn, sc, ms))
        {
            throw FRError(_("Cannot parse timestamp"));
        }
        its.SetDate(y, m, d);
        its.SetTime(IBPP::Time::tmNone, hr, mn, sc, 10 * ms, IBPP::Time::TZ_NONE, nullptr);
    }

    writeToBuffer(buffer, its);
}

unsigned TimestampColumnDef::getBufferSize()
{
    int result = 2 * sizeof(int);
    if (withTimezoneM)
        result += sizeof(int);
    return result;
}

void TimestampColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    IBPP::Timestamp value;
    statement->Get(col, value);
    writeToBuffer(buffer, value);
}

void TimestampColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    if (withTimezoneM)
    {
        int ye = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, t = 0, tzId = 0;
        std::string tzName;
        statement->getTimestampTz(col - 1, ye, mo, d, h, mi, s, t, tzId, tzName);
        IBPP::Timestamp value;
        value.SetDate(ye, mo, d);
        value.SetTime(IBPP::Time::tmTimezone, h, mi, s, t, tzId,
            tzName.empty() ? nullptr : tzName.c_str());
        writeToBuffer(buffer, value);
    }
    else
    {
        int ye = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0, t = 0;
        statement->getTimestamp(col - 1, ye, mo, d, h, mi, s, t);
        IBPP::Timestamp value;
        value.SetDate(ye, mo, d);
        value.SetTime(IBPP::Time::tmNone, h, mi, s, t, 0, nullptr);
        writeToBuffer(buffer, value);
    }
}

// FloatColumnDef class
class FloatColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
public:
    FloatColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int FloatColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    float va = 0.0f, vb = 0.0f;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    const bool nanA = std::isnan(va);
    const bool nanB = std::isnan(vb);
    if (nanA || nanB)
        return (nanA == nanB) ? 0 : (nanA ? 1 : -1);
    if (va < vb) return -1;
    if (va > vb) return 1;
    return 0;
}

FloatColumnDef::FloatColumnDef(const wxString& name, unsigned offset,
        bool readOnly, bool nullable)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset)
{
}

wxString FloatColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    float value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;

    return GridCellFormats::get().format<float>(value);
}

void FloatColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    wxString norm = normalizeNumericInput(source, false);
    double d;
    if (!norm.ToDouble(&d))
        throw FRError(_("Invalid float numeric value"));
    buffer->setValue(offsetM, (float)d);
}

unsigned FloatColumnDef::getBufferSize()
{
    return sizeof(float);
}

bool FloatColumnDef::isNumeric()
{
    return true;
}

void FloatColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    float value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void FloatColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, (float)statement->getDouble(col - 1));
}

// DoubleColumnDef class
class DoubleColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
    short scaleM;
public:
    DoubleColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable, short scale);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

int DoubleColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    double va = 0.0, vb = 0.0;
    a->getValue(offsetM, va);
    b->getValue(offsetM, vb);
    const bool nanA = std::isnan(va);
    const bool nanB = std::isnan(vb);
    if (nanA || nanB)
        return (nanA == nanB) ? 0 : (nanA ? 1 : -1);
    if (va < vb) return -1;
    if (va > vb) return 1;
    return 0;
}

DoubleColumnDef::DoubleColumnDef(const wxString& name, unsigned offset,
        bool readOnly, bool nullable, short scale)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset),
        scaleM(scale)
{
}

wxString DoubleColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    double value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;

    if (scaleM)
        return wxString::Format("%.*f", scaleM, value);
    return GridCellFormats::get().format<double>(value);
}

void DoubleColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    wxString norm = normalizeNumericInput(source, false);
    double d;
    if (!norm.ToDouble(&d))
        throw FRError(_("Invalid double numeric value"));
    buffer->setValue(offsetM, d);
}

unsigned DoubleColumnDef::getBufferSize()
{
    return sizeof(double);
}

bool DoubleColumnDef::isNumeric()
{
    return true;
}

void DoubleColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    double value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void DoubleColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    buffer->setValue(offsetM, statement->getDouble(col - 1));
}

// Dec16ColumnDef class
class Dec16ColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
public:
    Dec16ColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

Dec16ColumnDef::Dec16ColumnDef(const wxString& name, unsigned offset,
        bool readOnly, bool nullable)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset)
{
}

wxString Dec16ColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    dec16_t value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;
    return Dec16DPDToString(value);
}

void Dec16ColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    dec16_t value;
    wxString errMsg;
    if (!StringToDec16DPD(normalizeNumericInput(source, false), &value, errMsg))
        throw FRError(errMsg);
    buffer->setValue(offsetM, value);
}

unsigned Dec16ColumnDef::getBufferSize()
{
    return sizeof(dec16_t);
}

bool Dec16ColumnDef::isNumeric()
{
    return true;
}

void Dec16ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    dec16_t value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void Dec16ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    dec16_t value;
    wxString errMsg;
    StringToDec16DPD(wxString::FromUTF8(statement->getString(col - 1)), &value, errMsg);
    buffer->setValue(offsetM, value);
}

// Dec34ColumnDef class
class Dec34ColumnDef : public ResultsetColumnDef
{
private:
    unsigned offsetM;
public:
    Dec34ColumnDef(const wxString& name, unsigned offset, bool readOnly,
        bool nullable);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual unsigned getBufferSize();
    virtual bool isNumeric();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

Dec34ColumnDef::Dec34ColumnDef(const wxString& name, unsigned offset,
        bool readOnly, bool nullable)
    : ResultsetColumnDef(name, readOnly, nullable), offsetM(offset)
{
}

wxString Dec34ColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    dec34_t value;
    if (!buffer->getValue(offsetM, value))
        return wxEmptyString;
    return Dec34DPDToString(value);
}

void Dec34ColumnDef::setFromString(DataGridRowBuffer* buffer,
    const wxString& source)
{
    wxASSERT(buffer);
    dec34_t value;
    wxString errMsg;
    if (!StringToDec34DPD(normalizeNumericInput(source, false), &value, errMsg))
        throw FRError(errMsg);
    buffer->setValue(offsetM, value);
}

unsigned Dec34ColumnDef::getBufferSize()
{
    return sizeof(dec34_t);
}

bool Dec34ColumnDef::isNumeric()
{
    return true;
}

void Dec34ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    dec34_t value;
    statement->Get(col, value);
    buffer->setValue(offsetM, value);
}

void Dec34ColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    dec34_t value;
    wxString errMsg;
    StringToDec34DPD(wxString::FromUTF8(statement->getString(col - 1)), &value, errMsg);
    buffer->setValue(offsetM, value);
}

// BlobColumnDef class
class BlobColumnDef : public ResultsetColumnDef
{
private:
    unsigned indexM, stringIndexM;
    bool textualM;
    wxMBConv* converterM;
    wxString readBlobPreview(fr::IBlobPtr b) const;
public:
    BlobColumnDef(const wxString& name, bool readOnly, bool nullable,
        unsigned stringIndex, unsigned blobIndex, bool textual, wxMBConv* converterM = 0);
    void reset(DataGridRowBuffer* buffer);
    virtual unsigned getIndex();
    virtual wxString getAsFirebirdString(DataGridRowBuffer* buffer);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual const wxString* getDirectCachedString(
        const DataGridRowBuffer* buffer) const override;
    virtual wxString getAsCachedString(
        const DataGridRowBuffer* buffer, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
    void setValueDeferred(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement);
    virtual bool isBlob() const override { return true; }
    virtual bool isTextualBlob() const override { return textualM; }
    bool isTextual() { return textualM; };
};

BlobColumnDef::BlobColumnDef(const wxString& name, bool readOnly,
        bool nullable, unsigned stringIndex, unsigned blobIndex, bool textual, wxMBConv* converterM)
    : ResultsetColumnDef(name, readOnly, nullable), indexM(blobIndex),
        textualM(textual), stringIndexM(stringIndex), converterM(converterM)
{
    //readOnlyM = true;   // TODO: uncomment this when we make BlobDialog
}

void BlobColumnDef::reset(DataGridRowBuffer* buffer)
{
    buffer->setStringLoaded(stringIndexM, false);
}

unsigned BlobColumnDef::getIndex()
{
    return indexM;
}

wxString BlobColumnDef::readBlobPreview(fr::IBlobPtr b) const
{
    if (!b)
        return wxEmptyString;

    int bytesToFetch = GridCellFormats::get().maxBlobBytesToFetch();
    std::string result;
    if (bytesToFetch > 0)
        result.reserve(static_cast<size_t>(textualM ? bytesToFetch : (bytesToFetch * 2 + bytesToFetch / 4 + 16)));
    try
    {
        b->open();
        while (bytesToFetch > 0)
        {
            char buffer[1024];
            int chunk = std::min(bytesToFetch, 1024);
            int size = b->read((void*)buffer, chunk);
            if (size < 1)
                break;
            bytesToFetch -= size;
            if (textualM)
            {
                result.append(buffer, static_cast<size_t>(size));
            }
            else    // binary (show as hexadecimal via lookup table)
            {
                appendBinaryBlobHex(result,
                    reinterpret_cast<const uint8_t*>(buffer), size);
            }
        }
        b->close();
    }
    catch (...)
    {
        try { b->close(); } catch (...) {}
        return _("[ERROR]");
    }

    if (!textualM)
        return wxString::FromAscii(result.data(), result.size());

    wxMBConv& conv = converterM ? *converterM : wxConvUTF8;
    wxString wxs(result.c_str(), conv);
    if (bytesToFetch <= 0)    // there was more data to fetch
    {               // incomplete strings might not get translated properly
        while (wxs.IsEmpty() && !result.empty())
        {
            result.pop_back(); // remove last byte
            wxs = wxString(result.c_str(), conv);   // try converting again
        }
    }
    return wxs;
}

wxString BlobColumnDef::getAsString(DataGridRowBuffer* grid_buffer, Database*)
{
    wxASSERT(grid_buffer);
    if (grid_buffer->isStringLoaded(stringIndexM))
        return grid_buffer->getString(stringIndexM);
    if (!GridCellFormats::get().showBlobContent())
        return _("[BLOB]");
    if (!textualM && !GridCellFormats::get().showBinaryBlobContent())
        return _("[BINARY]");

    fr::IBlobPtr b = grid_buffer->getBlob(indexM);
    if (!b)
        return wxEmptyString;

    wxString wxs = readBlobPreview(b);
    grid_buffer->setString(stringIndexM, wxs);
    return wxs;
}

wxString BlobColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    wxASSERT(buffer);
    wxString s(getAsString(buffer, nullptr));
    s.Replace("'", "''");
    return s;
}

const wxString* BlobColumnDef::getDirectCachedString(
    const DataGridRowBuffer* buffer) const
{
    wxASSERT(buffer);
    if (buffer->isStringLoaded(stringIndexM))
        return &buffer->getStringRef(stringIndexM);
    return nullptr;
}

wxString BlobColumnDef::getAsCachedString(
    const DataGridRowBuffer* buffer, Database*) const
{
    wxASSERT(buffer);
    if (buffer->isStringLoaded(stringIndexM))
        return buffer->getStringRef(stringIndexM);
    if (!textualM && !GridCellFormats::get().showBinaryBlobContent())
        return _("[BINARY]");
    return textualM ? _("[BLOB]") : _("[BINARY]");
}

void BlobColumnDef::setFromString(DataGridRowBuffer* /*buffer*/,
    const wxString& /*source*/)
{
    // wxASSERT(buffer);
    // TODO: is this called from anywhere? - blobs will have a custom editor
    // buffer->setString(indexM, source);
}

unsigned BlobColumnDef::getBufferSize()
{
    return 0;
}
void BlobColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv*, Database* /*db*/)
{
}

void BlobColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv*, Database*)
{
    wxASSERT(buffer);
    fr::IBlobPtr b = statement->getBlob(col - 1);
    buffer->setBlob(indexM, b);
    // Pre-load grid preview on the fetch thread while the transaction and
    // temporary PSQL BLOBs are active and serialized with fetchNext(), so UI
    // paint events never race background fetching or fail after commit (#779).
    if (b && GridCellFormats::get().showBlobContent()
        && (textualM || GridCellFormats::get().showBinaryBlobContent()))
    {
        buffer->setString(stringIndexM, readBlobPreview(b));
    }
}

void BlobColumnDef::setValueDeferred(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement)
{
    wxASSERT(buffer);
    fr::IBlobPtr b = statement->getBlob(col - 1);
    buffer->setBlob(indexM, b);
}

// StringColumnDef class
class StringColumnDef : public ResultsetColumnDef
{
protected:
    unsigned indexM;
    int charSizeM;
public:
    StringColumnDef(const wxString& name, unsigned stringIndex, bool readOnly,
        bool nullable, int charSize);
    virtual unsigned getIndex();
    virtual wxString getAsFirebirdString(DataGridRowBuffer* buffer);
    virtual wxString getAsString(DataGridRowBuffer* buffer, Database* db);
    virtual const wxString* getDirectCachedString(
        const DataGridRowBuffer* buffer) const override;
    virtual wxString getAsCachedString(
        const DataGridRowBuffer* buffer, Database* db) const override;
    virtual int compareValues(const DataGridRowBuffer* a,
        const DataGridRowBuffer* b, Database* db) const override;
    virtual unsigned getBufferSize();
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
    virtual void setFromString(DataGridRowBuffer* buffer,
        const wxString& source);
};

StringColumnDef::StringColumnDef(const wxString& name, unsigned stringIndex,
    bool readOnly, bool nullable, int charSize)
    : ResultsetColumnDef(name, readOnly, nullable), indexM(stringIndex),
      charSizeM(charSize)
{
}

unsigned StringColumnDef::getIndex()
{
    return indexM;
}

wxString StringColumnDef::getAsFirebirdString(DataGridRowBuffer* buffer)
{
    wxASSERT(buffer);
    wxString s(buffer->getString(indexM));
    // SF bug #1889800: quote chars have to be escaped
    s.Replace("'", "''");
    return s;
}

wxString StringColumnDef::getAsString(DataGridRowBuffer* buffer, Database*)
{
    wxASSERT(buffer);
    return buffer->getString(indexM);
}

const wxString* StringColumnDef::getDirectCachedString(
    const DataGridRowBuffer* buffer) const
{
    wxASSERT(buffer);
    return &buffer->getStringRef(indexM);
}

wxString StringColumnDef::getAsCachedString(
    const DataGridRowBuffer* buffer, Database*) const
{
    wxASSERT(buffer);
    return buffer->getStringRef(indexM);
}

int StringColumnDef::compareValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, Database*) const
{
    return a->getStringRef(indexM).CmpNoCase(b->getStringRef(indexM));
}

void StringColumnDef::setFromString(DataGridRowBuffer* buffer,
        const wxString& source)
{
    wxASSERT(buffer);
    // TODO: if CHARACTER SET OCTETS - check if it is a valid hexdec string
    buffer->setString(indexM, source);
}

unsigned StringColumnDef::getBufferSize()
{
    return 0;
}

void StringColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv* converter, Database* /*db*/)
{
    wxASSERT(buffer);
    if (statement->ColumnType(col) == IBPP::sdBoolean) // Firebird v3
    {
        bool value; // UGLY, must create a specific Columm (child one ?)
        statement->Get(col, value);
        wxString val = value ? "true" : "false";
        buffer->setString(indexM, val);
    }
    else if (statement->ColumnSubtype(col) == 1)   // charset OCTETS
    {
        std::string value;
        statement->Get(col, value);
        buffer->setString(indexM, formatOctetsHexUpper(value));
    }
    else
    {
        std::string value;
        //wxMBConv* converter = db->getCharsetConverter();
        statement->Get(col, value);
        wxString val = wxString(value.c_str(), *converter);
        size_t trimLen = val.Strip().Length();
        if (val.Length() > size_t(charSizeM))
            val.Truncate(trimLen > size_t(charSizeM) ? trimLen : charSizeM);
        buffer->setString(indexM, val);
    }
}

void StringColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv* converter, Database* /*db*/)
{
    wxASSERT(buffer);
    if (statement->getColumnSubtype(col - 1) == 1) // charset OCTETS
    {
        std::string value = statement->getString(col - 1);
        buffer->setString(indexM, formatOctetsHexUpper(value));
    }
    else
    {
        wxString val = wxString(statement->getString(col - 1).c_str(), *converter);
        if (val.Length() > size_t(charSizeM))
        {
            size_t trimLen = val.Strip().Length();
            val.Truncate(trimLen > size_t(charSizeM) ? trimLen : charSizeM);
        }
        buffer->setString(indexM, val);
    }
}

class BooleanColumnDef : public StringColumnDef // Firebird v3
{
public:
    BooleanColumnDef(const wxString& name, unsigned stringIndex, bool readOnly, bool nullable);
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        const IBPP::Statement& statement, wxMBConv* converter, Database* db) override;
    virtual void setValue(DataGridRowBuffer* buffer, unsigned col,
        fr::IStatementPtr statement, wxMBConv* converter, Database* db) override;
};

BooleanColumnDef::BooleanColumnDef(const wxString& name, unsigned stringIndex,
    bool readOnly, bool nullable) : StringColumnDef(name, stringIndex, readOnly, nullable, 5)
{
}

void BooleanColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    const IBPP::Statement& statement, wxMBConv* /*converter*/, Database* /*db*/)
{
    wxASSERT(buffer);
    bool value;
    statement->Get(col, value);
    wxString val = value ? "true" : "false";
    buffer->setString(StringColumnDef::indexM, val);
}

void BooleanColumnDef::setValue(DataGridRowBuffer* buffer, unsigned col,
    fr::IStatementPtr statement, wxMBConv* /*converter*/, Database* /*db*/)
{
    wxASSERT(buffer);
    wxString val = statement->getBool(col - 1) ? "true" : "false";
    buffer->setString(StringColumnDef::indexM, val);
}

// DataGridRows class
DataGridRows::DataGridRows(Database* db)
    : databaseM(db), readOnlyM(false), bufferSizeM(0),
      stringCountM(0), blobCountM(0)
{
}

DataGridRows::~DataGridRows()
{
    clear();
}

ResultsetColumnDef* DataGridRows::getColumnDef(unsigned col)
{
    return columnDefsM[col];
}

void DataGridRows::addRow(DataGridRowBuffer* buffer)
{
    if (buffersM.size() == buffersM.capacity())
    {
        size_t newCap = buffersM.capacity() < 1024 ? 1024 : buffersM.capacity() * 2;
        buffersM.reserve(newCap);
    }
    buffersM.push_back(buffer);
}

void DataGridRows::addRows(const std::vector<DataGridRowBuffer*>& rowBuffers)
{
    if (rowBuffers.empty())
        return;
    if (buffersM.size() + rowBuffers.size() > buffersM.capacity())
    {
        size_t newCap = std::max(buffersM.capacity() * 2, buffersM.size() + rowBuffers.size());
        if (newCap < 1024)
            newCap = 1024;
        buffersM.reserve(newCap);
    }
    buffersM.insert(buffersM.end(), rowBuffers.begin(), rowBuffers.end());
}

DataGridRowBuffer* DataGridRows::fetchRowBuffer(fr::IStatementPtr statement,
    bool preloadBlobs)
{
    DataGridRowBuffer* buffer = rowPoolM.allocate(
        static_cast<unsigned>(columnDefsM.size()),
        bufferSizeM, stringCountM, blobCountM);
    // if anything fails, make sure we release the memory
    try
    {
        // starts with last column -> with highest buffer offset and
        // string array index to allocate all needed memory at once
        unsigned col = columnDefsM.size();
        while (col > 0)
        {
            unsigned idx = --col;
            bool isNull = statement->isNull(idx);
            buffer->setFieldNull(idx, isNull);
            if (!isNull)
            {
                if (!preloadBlobs && columnDefsM[idx]->isBlob())
                {
                    static_cast<BlobColumnDef*>(columnDefsM[idx])
                        ->setValueDeferred(buffer, idx + 1, statement);
                }
                else
                {
                    columnDefsM[idx]->setValue(buffer, idx + 1, statement,
                        databaseM->getCharsetConverter(), databaseM);
                }
            }
        }
    }
    catch (const std::exception& e)
    {
        wxLogDebug("DataGridRows::fetchRowBuffer() error: %s", e.what());
        DataGridRowBufferPool::destroy(buffer);
        throw;
    }
    catch (...)
    {
        wxLogDebug("DataGridRows::fetchRowBuffer() unknown error.");
        DataGridRowBufferPool::destroy(buffer);
        throw;
    }
    return buffer;
}

void DataGridRows::addRow(fr::IStatementPtr statement)
{
    addRow(fetchRowBuffer(statement));
}

    void freeBuffer(DataGridRowBuffer* buffer)
    {
        DataGridRowBufferPool::destroy(buffer);
    }

    void freeColumnDef(ResultsetColumnDef* columnDef) { delete columnDef; }

void DataGridRows::clear()
{
    if (buffersM.size())
    {
        for_each(buffersM.begin(), buffersM.end(), freeBuffer);
        buffersM.clear();
    }
    rowPoolM.releaseChunks();
    if (columnDefsM.size())
    {
        for_each(columnDefsM.begin(), columnDefsM.end(), freeColumnDef);
        columnDefsM.clear();
    }
    statementTablesM.clear();
    deleteFromM = statementTablesM.end();
    dbKeysM.clear();
    statementDALM = nullptr;
    bufferSizeM = 0;
    stringCountM = 0;
    blobCountM = 0;
}

bool DataGridRows::canRemoveRow(size_t row)
{
    if (row >= buffersM.size())
        return false;
    
    if (!statementDALM || statementDALM->getType() == fr::StatementType::Unknown)
        return false;

    if (!buffersM[row]->isDeletableIsSet())
    {
        // find table with valid constraint
        bool tableok = false;
        for (std::map<wxString, UniqueConstraint *>::iterator it =
            statementTablesM.begin(); !tableok && it != statementTablesM.end();
            ++it)
        {
            if ((*it).second == 0)
                continue;
            // check if some of PK/UNQ columns contains N/A for that row
            tableok = true;
            for (ColumnConstraint::const_iterator ci = (*it).second->begin();
                ci != (*it).second->end(); ++ci)
            {
                int colCount = statementDALM->getColumnCount();

                for (int c2 = 0; c2 < colCount; ++c2)
                {
                    wxString cn = std2wxIdentifier(statementDALM->getColumnName(c2),
                        databaseM->getCharsetConverter());
                    wxString tn = std2wxIdentifier(statementDALM->getColumnTable(c2),
                        databaseM->getCharsetConverter());

                    if ((*ci) != cn)
                        continue;
                    if (tn == (*it).first && buffersM[row]->isFieldNA(c2))
                    {
                        tableok = false;
                        break;
                    }
                }
            }
        }
        buffersM[row]->setIsDeletable(tableok);
    }
    return buffersM[row]->isDeletable();
}

bool DataGridRows::removeRows(size_t from, size_t count, wxString& stm)
{
    if (statementTablesM.begin() == statementTablesM.end())
        return false;
    if (from + count > buffersM.size())     // should never happen
        return false;

    if (deleteFromM == statementTablesM.end())  // only ask for the first time
    {
        wxArrayString tables;
        for (std::map<wxString, UniqueConstraint *>::iterator it =
            statementTablesM.begin(); it != statementTablesM.end(); ++it)
        {
            if ((*it).second != 0)
                tables.Add((*it).first);
        }
        if (tables.GetCount() == 0) // no tables found
            return false;
        wxString tab;
        if (tables.GetCount() == 1) // exactly one table
            tab = tables[0];
        else
        {
            tab = wxGetSingleChoice(_("Select a table"),
                _("Multiple tables found"), tables, 0);
            if (tab.IsEmpty())
                return false;
        }
        deleteFromM = statementTablesM.find(tab);
    }

    for (size_t pos = 0; pos < count; ++pos)
    {
        if (pos > 0)
            stm += wxTextBuffer::GetEOL();
        wxString s = "DELETE FROM "
            + Identifier((*deleteFromM).first).getQuoted() + " WHERE ";
        
        fr::IStatementPtr st = addWhereDAL((*deleteFromM).second, s,
            (*deleteFromM).first, buffersM[from+pos]);
        st->execute();
        stm += s + ";";
    }

    for (size_t pos = 0; pos < count; ++pos)
        buffersM[from + pos]->setIsDeleted(true);
    return true;
}

unsigned DataGridRows::getRowCount()
{
    return buffersM.size();
}

unsigned DataGridRows::getRowFieldCount()
{
    return columnDefsM.size();
}

wxString DataGridRows::getRowFieldName(unsigned col)
{
    if (col < columnDefsM.size())
        return columnDefsM[col]->getName();
    return wxEmptyString;
}



void checkColumnsPresent(const Database* database,
    fr::IStatementPtr statement, UniqueConstraint** locator)
{
    wxString tableName = (*locator)->getTable()->getName_();
    for (ColumnConstraint::const_iterator ci = (*locator)->begin(); ci !=
        (*locator)->end(); ++ci)
    {
        bool found = false;
        int colCount = statement->getColumnCount();
        for (int c2 = 0; c2 < colCount; ++c2)
        {
            wxString cn(wxString(statement->getColumnName(c2).c_str(),
                *database->getCharsetConverter()));
            wxString tn(wxString(statement->getColumnTable(c2).c_str(),
                *database->getCharsetConverter()));
            if (cn == (*ci) && tn == tableName)
            {
                found = true;
                break;
            }
        }
        if (!found)     // some columns missing
        {
            *locator = 0;
            break;
        }
    }
}
// We need collect all the table names and find their primary/unique keys.
// If all PK/UNQ columns are available in the list, that table's fields are
// editable (unless they are computed fields). We also read NULL info here.
// We also use RDB$DB_KEY column if present
void DataGridRows::getColumnInfo(Database *db, unsigned col, bool& readOnly,
    bool& nullable)
{
    nullable = true;
    if (readOnlyM || !statementDALM || !db || !databaseM) // read-only transaction
    {
        readOnly = true;
        return;
    }

    wxString tabName;
    wxString colName;
    bool isOctets = false;

    isOctets = ((statementDALM->getColumnType(col - 1) == fr::ColumnType::Varchar
        || statementDALM->getColumnType(col - 1) == fr::ColumnType::Char)
        && statementDALM->getColumnSubtype(col - 1) == 1);
    tabName = wxString(statementDALM->getColumnTable(col - 1).c_str(),
        *databaseM->getCharsetConverter());
    colName = wxString(statementDALM->getColumnName(col - 1).c_str(),
        *databaseM->getCharsetConverter());

    if (isOctets)
    {                       // TODO: to make those editable, we need to
        //readOnly = true;    // enter values as parameters. This should
        //return;             // probably be done together with BLOB support
    }

    Table *t = dynamic_cast<Table *>(db->findRelation(Identifier(tabName)));
    if (!t || t->isSystem() || !t->getExternalPath().empty())
    {
        readOnly = true;
        return;
    }

    UniqueConstraint *locator = 0;  // used to build WHERE clause
    std::map<wxString, UniqueConstraint *>::iterator tabIt =
        statementTablesM.find(tabName);
    if (tabIt != statementTablesM.end())    // table checked before
        locator = (*tabIt).second;
    else
    {
        locator = t->getPrimaryKey();
        if (locator)    // check if this PK is usable (all fields present)
        {
            checkColumnsPresent(databaseM, statementDALM, &locator);
        }
        if (!locator)   // PK not present or not usable, try UNQ
        {
            std::vector<UniqueConstraint> *uq = t->getUniqueConstraints();
            if (uq)
            {
                for (std::vector<UniqueConstraint>::iterator ui = uq->begin();
                    ui != uq->end(); ++ui)
                {
                    locator = &(*ui);
                    if (statementDALM)
                        checkColumnsPresent(databaseM, statementDALM, &locator);
                    if (locator)
                        break;
                }
            }
        }
        if (!locator)   // neither PK nor UNQ found, look for RDB$DB_KEY
        {
            UniqueConstraint uc;
            uc.getColumns().push_back("DB_KEY");
            uc.setParent(t);
            locator = &uc;
            checkColumnsPresent(databaseM, statementDALM, &locator);
            if (locator)    // DB_KEY present
            {
                dbKeysM.push_back(uc);
                locator = &dbKeysM.back();
            }
        }
        statementTablesM.insert(
            std::pair<wxString, UniqueConstraint*>(tabName, locator));
    }

    readOnly = (locator == 0);
    nullable = false;
    if (!readOnly)  // table is not RO, but column might be, so we search
    {
        t->ensureChildrenLoaded();
        Column* c = t->findColumn(colName).get();
        readOnly = (c == 0 || !c->getComputedSource().empty());
        if (!readOnly)  // it is editable, so check if nullable
            nullable = c->isNullable(CheckDomainNullability);
    }
}



bool DataGridRows::initialize(fr::IStatementPtr statement)
{
    clear();
    statementDALM = statement;

    // column definitions may have an index into the string array,
    // an offset into the buffer, or use no data at all
    unsigned colCount = statement->getColumnCount();
    columnDefsM.reserve(colCount);
    bufferSizeM = 0;
    unsigned stringIndex = 0;
    unsigned blobIndex = 0;

    // Create column definitions and compute the necessary buffer size
    // and string array length when all fields contain data
    for (unsigned col = 1; col <= colCount; ++col)
    {
        bool readOnly = true;
        bool nullable = true;
        getColumnInfo(databaseM, col, readOnly, nullable);

        wxString colName(wxString(statement->getColumnAlias(col - 1).c_str(),
            *databaseM->getCharsetConverter()));
        if (colName.empty())
        {
            colName = wxString(statement->getColumnName(col - 1).c_str(),
                *databaseM->getCharsetConverter());
        }

        fr::ColumnType type = statement->getColumnType(col - 1);
        short scale = (short)statement->getColumnScale(col - 1);

        ResultsetColumnDef* columnDef = 0;
        if (statement->getColumnName(col - 1) == "DB_KEY")
            columnDef = new DBKeyColumnDef(colName, bufferSizeM, statement->getColumnSize(col - 1));
        else
        {
            switch (type)
            {
                case fr::ColumnType::Boolean:
                    columnDef = new BooleanColumnDef(colName, stringIndex, readOnly, nullable);
                    ++stringIndex;
                    break;
                case fr::ColumnType::Date:
                    columnDef = new DateColumnDef(colName, bufferSizeM, readOnly, nullable);
                    break;
                case fr::ColumnType::Time:
                    columnDef = new TimeColumnDef(colName, bufferSizeM, readOnly, nullable, false);
                    break;
                case fr::ColumnType::TimeTz:
                    columnDef = new TimeColumnDef(colName, bufferSizeM, readOnly, nullable, true);
                    break;
                case fr::ColumnType::Timestamp:
                    columnDef = new TimestampColumnDef(colName, bufferSizeM, readOnly, nullable, false);
                    break;
                case fr::ColumnType::TimestampTz:
                    columnDef = new TimestampColumnDef(colName, bufferSizeM, readOnly, nullable, true);
                    break;

                case fr::ColumnType::Integer:
                    columnDef = new IntegerColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    break;
                case fr::ColumnType::BigInt:
                    columnDef = new Int64ColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    break;
                case fr::ColumnType::Numeric:
                case fr::ColumnType::Decimal:
                {
                    int size = statement->getColumnSize(col - 1);
                    if (size > 4)
                        columnDef = new Int64ColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    else
                        columnDef = new IntegerColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    break;
                }
                case fr::ColumnType::Int128:
                    columnDef = new Int128ColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    break;

                case fr::ColumnType::Float:
                    columnDef = new FloatColumnDef(colName, bufferSizeM, readOnly, nullable);
                    break;
                case fr::ColumnType::Double:
                    columnDef = new DoubleColumnDef(colName, bufferSizeM, readOnly, nullable, scale);
                    break;
                case fr::ColumnType::Decfloat16:
                    columnDef = new Dec16ColumnDef(colName, bufferSizeM, readOnly, nullable);
                    break;
                case fr::ColumnType::Decfloat34:
                    columnDef = new Dec34ColumnDef(colName, bufferSizeM, readOnly, nullable);
                    break;

                case fr::ColumnType::Char:
                case fr::ColumnType::Varchar:
                {
                    int bpc = 1;
                    int subtype = statement->getColumnSubtype(col - 1);
                    CharacterSetPtr cs = databaseM->getCharsetById(subtype);
                    if (cs)
                        bpc = cs->getBytesPerChar();
                    int size = statement->getColumnSize(col - 1);
                    if (bpc)
                        size /= bpc;
                    if (subtype == 1) // OCTETS
                    {
                        size = (size == 16) ? 36 : (size * 2);
                    }
                    columnDef = new StringColumnDef(colName, stringIndex, readOnly, nullable, size);
                    ++stringIndex;
                    break;
                }
                case fr::ColumnType::Blob:
                    columnDef = new BlobColumnDef(colName, readOnly, nullable, stringIndex, blobIndex, statement->getColumnSubtype(col - 1) == 1, this->databaseM->getCharsetConverter());
                    ++blobIndex;
                    ++stringIndex;
                    break;
                default:
                    columnDef = new DummyColumnDef(colName);
                    break;
            }
        }
        wxASSERT(columnDef);
        bufferSizeM += columnDef->getBufferSize();
        columnDefsM.push_back(columnDef);
    }
    stringCountM = stringIndex;
    blobCountM = blobIndex;
    return true;
}

bool DataGridRows::isColumnNullable(unsigned col)
{
    if (col >= columnDefsM.size())
        return false;
    return columnDefsM[col]->isNullable();
}

bool DataGridRows::isColumnNumeric(unsigned col)
{
    if (col >= columnDefsM.size())
        return false;
    return columnDefsM[col]->isNumeric();
}

bool DataGridRows::isColumnReadonly(unsigned col)
{
    if (col >= columnDefsM.size())
        return false;
    return columnDefsM[col]->isReadOnly();
}

bool DataGridRows::getFieldInfo(unsigned row, unsigned col,
    DataGridFieldInfo& info)
{
    if (col >= columnDefsM.size() || row >= buffersM.size())
        return false;
    info.rowInserted = buffersM[row]->isInserted();
    info.rowDeleted = buffersM[row]->isDeleted();
    info.fieldReadOnly = readOnlyM || info.rowDeleted
        || isColumnReadonly(col) || isFieldReadonly(row, col);
    info.fieldModified = !info.rowDeleted
        && buffersM[row]->isFieldModified(col);
    info.fieldNull = buffersM[row]->isFieldNull(col);
    info.fieldNA = buffersM[row]->isFieldNA(col);
    info.fieldNumeric = isColumnNumeric(col);
    info.fieldBlob = isBlobColumn(col);
    return true;
}

bool DataGridRows::isFieldReadonly(unsigned row, unsigned col)
{
    if (col >= columnDefsM.size() || row >= buffersM.size())
        return false;
    if (columnDefsM[col]->isReadOnly())
        return true;

    // if row is loaded from the database and not inserted by user, we don't
    // need to check anything else
    if (!buffersM[row]->isInserted())
        return false;
    if (!statementDALM)
        return true;

    wxString table = std2wxIdentifier(statementDALM->getColumnTable(col),
        databaseM->getCharsetConverter());
    int colCount = statementDALM->getColumnCount();

    std::map<wxString, UniqueConstraint *>::iterator it =
        statementTablesM.find(table);
    if (it == statementTablesM.end() || (*it).second == 0)
        return true;

    // check if some of PK/UNQ columns contains N/A for that row
    for (ColumnConstraint::const_iterator ci = (*it).second->begin(); ci !=
        (*it).second->end(); ++ci)
    {
        for (int c2 = 0; c2 < colCount; ++c2)
        {
            wxString cn = std2wxIdentifier(statementDALM->getColumnName(c2),
                databaseM->getCharsetConverter());
            wxString tn = std2wxIdentifier(statementDALM->getColumnTable(c2),
                databaseM->getCharsetConverter());

            if ((*ci) != cn)
                continue;
            if (tn == table && buffersM[row]->isFieldNA(c2))
                return true;
        }
    }
    return false;
}

wxString DataGridRows::getFieldValue(unsigned row, unsigned col)
{
    if (row >= buffersM.size() || col >= columnDefsM.size())
        return wxEmptyString;
    return columnDefsM[col]->getAsString(buffersM[row], databaseM);
}

wxString DataGridRows::getFieldFirebirdValue(unsigned row, unsigned col)
{
    if (row >= buffersM.size() || col >= columnDefsM.size())
        return wxEmptyString;
    return columnDefsM[col]->getAsFirebirdString(buffersM[row]);
}

void DataGridRows::prepareForBackgroundFilter()
{
    GridCellFormats::get().warmCache();
}

void DataGridRows::snapshotBuffers(
    std::vector<const DataGridRowBuffer*>& out) const
{
    out.clear();
    out.reserve(buffersM.size());
    for (const DataGridRowBuffer* buf : buffersM)
        out.push_back(buf);
}

const DataGridRowBuffer* DataGridRows::getRowBuffer(unsigned row) const
{
    if (row >= buffersM.size())
        return nullptr;
    return buffersM[row];
}

bool DataGridRows::rowMatchesFilterCached(const DataGridRowBuffer* buffer,
    const CaseInsensitiveNeedle& needle) const
{
    if (needle.empty())
        return true;
    if (!buffer)
        return false;

    const size_t cols = columnDefsM.size();
    for (size_t c = 0; c < cols; ++c)
    {
        if (buffer->isFieldNull(static_cast<unsigned>(c))
            || buffer->isFieldNA(static_cast<unsigned>(c)))
        {
            continue;
        }
        if (const wxString* direct = columnDefsM[c]->getDirectCachedString(buffer))
        {
            if (needle.matches(*direct))
                return true;
        }
        else
        {
            wxString formatted = columnDefsM[c]->getAsCachedString(buffer, databaseM);
            if (needle.matches(formatted))
                return true;
        }
    }
    return false;
}

wxString DataGridRows::getCachedFieldValue(const DataGridRowBuffer* buffer,
    unsigned col) const
{
    if (!buffer || col >= columnDefsM.size()
        || buffer->isFieldNull(col) || buffer->isFieldNA(col))
    {
        return wxEmptyString;
    }
    return columnDefsM[col]->getAsCachedString(buffer, databaseM);
}

int DataGridRows::compareCachedFieldValues(const DataGridRowBuffer* a,
    const DataGridRowBuffer* b, unsigned col) const
{
    if (!a || !b || col >= columnDefsM.size())
        return 0;
    return columnDefsM[col]->compareValues(a, b, databaseM);
}

bool DataGridRows::isFieldNull(unsigned row, unsigned col)
{
    if (row >= buffersM.size())
        return false;
    return buffersM[row]->isFieldNull(col);
}

bool DataGridRows::isFieldNA(unsigned row, unsigned col)
{
    if (row >= buffersM.size())
        return false;
    return buffersM[row]->isFieldNA(col);
}



fr::IStatementPtr DataGridRows::addWhereDAL(UniqueConstraint* uq, wxString& stm,
    const wxString& table, DataGridRowBuffer *buffer)
{
    bool have_dbkey = false;
    for (ColumnConstraint::const_iterator ci = uq->begin(); ci !=
        uq->end(); ++ci)
    {
        if ((*ci) == "DB_KEY")
        {
            stm += " RDB$DB_KEY = ?";
            have_dbkey = true;
            break;
        }
        
        int colCount = statementDALM->getColumnCount();

        for (int c2 = 0; c2 < colCount; ++c2)
        {
            wxString cn;
            wxString tn;
            cn = std2wxIdentifier(statementDALM->getColumnName(c2),
                databaseM->getCharsetConverter());
            tn = std2wxIdentifier(statementDALM->getColumnTable(c2),
                databaseM->getCharsetConverter());

            if (cn == (*ci) && tn == table) // found it, add to WHERE list
            {
                if (buffer->isFieldNA(c2))
                    throw FRError(_("N/A value in key column."));
                if (ci != uq->begin())
                    stm += " AND ";
                
                fr::ColumnType type = statementDALM->getColumnType(c2);
                int subtype = statementDALM->getColumnSubtype(c2);

                if ((type == fr::ColumnType::Char || type == fr::ColumnType::Varchar) && (subtype == 1) ) //OCTET
                {
                    stm += Identifier(cn).getQuoted() + " = x'";
                    wxString hexVal = columnDefsM[c2]->getAsFirebirdString(buffer);
                    hexVal.Replace("-", "");
                    hexVal.Replace("{", "");
                    hexVal.Replace("}", "");
                    hexVal.Replace(" ", "");
                    stm += hexVal;
                    stm += "'";
                }
                else
                {
                    stm += Identifier(cn).getQuoted() + " = '";
                    stm += columnDefsM[c2]->getAsFirebirdString(buffer);
                    stm += "'";
                }
                break;
            }
        }
    }

    fr::IStatementPtr st = statementDALM->getDatabase()->createStatement(statementDALM->getTransaction());
    st->prepare(wx2std(stm, databaseM->getCharsetConverter()));
    if (have_dbkey)  // find the column and set the parameter
    {
        for (int c2 = 0; c2 < (int)columnDefsM.size(); ++c2)
        {
            wxString cn = std2wxIdentifier(statementDALM->getColumnName(c2),
                databaseM->getCharsetConverter());
            wxString tn = std2wxIdentifier(statementDALM->getColumnTable(c2),
                databaseM->getCharsetConverter());

            if (cn == "DB_KEY" && tn == table)
            {
                DBKeyColumnDef *dbk = dynamic_cast<DBKeyColumnDef *>(columnDefsM[c2]);
                if (!dbk) throw FRError(_("Invalid Column"));
                if (buffer->isFieldNA(c2)) throw FRError(_("N/A value in DB_KEY column."));
                fr::DBKey keyBuf{};
                dbk->getDBKey(keyBuf, buffer);
                st->setBytes(st->getParameterCount() - 1, keyBuf.data(), 8);
                break;
            }
        }
    }
    return st;
}

bool DataGridRows::isBlobColumn(unsigned col, bool* pIsTextual)
{
    if (col >= columnDefsM.size())
        return false;
    const ResultsetColumnDef* def = columnDefsM[col];
    if (!def->isBlob())
        return false;
    if (pIsTextual)
        *pIsTextual = def->isTextualBlob();
    return true;
}

fr::IBlobPtr DataGridRows::getBlob(unsigned row, unsigned col, bool validateBlob)
{
    if (row >= buffersM.size())
      throw FRError(_("Invalid row index."));
    if (col >= columnDefsM.size())
      throw FRError(_("Invalid col index."));
    fr::IBlobPtr b0 = buffersM[row]->getBlob(columnDefsM[col]->getIndex());
    if ((validateBlob) && (!b0))
        throw FRError(_("BLOB data not valid"));
    return b0;
}

// Creates a Blob (DataGridRowBlob-struct) to save data in DataGridRowsBlob.blob
// Finally the BLOB will be set with setBlob(...)
DataGridRowsBlob DataGridRows::setBlobPrepare(unsigned row, unsigned col)
{
    if (!statementDALM)
        throw FRError(_("Statement is not active."));
    wxString tn = std2wxIdentifier(statementDALM->getColumnTable(col),
        databaseM->getCharsetConverter());
    wxString cn = std2wxIdentifier(statementDALM->getColumnName(col),
        databaseM->getCharsetConverter());

    Identifier iTn(tn, databaseM->getSqlDialect());
    Identifier iCn(cn, databaseM->getSqlDialect());

    wxString stm = "UPDATE " + iTn.getQuoted()
        + " SET " + iCn.getQuoted()
        + " = ? WHERE ";
    std::map<wxString, UniqueConstraint *>::iterator it =
        statementTablesM.find(tn);
    if (it == statementTablesM.end() || (*it).second == 0)
        throw FRError(_("Blob table not found."));

    DataGridRowsBlob b;
    b.row = row;
    b.col = col;
    b.stDAL = addWhereDAL((*it).second, stm, tn, buffersM[row]);
    b.blob = b.stDAL->getDatabase()->createBlob(b.stDAL->getTransaction());
    return b;
}

void DataGridRows::setBlob(DataGridRowsBlob &b)
{
    if (b.blob != nullptr)
    {
        b.stDAL->setBlob(0, b.blob);
        b.stDAL->execute();
    }
    
    buffersM[b.row]->setBlob(columnDefsM[b.col]->getIndex(), b.blob);
    
    buffersM[b.row]->setFieldNull(b.col, (b.blob == nullptr));
    buffersM[b.row]->setFieldNA(b.col, false);
    BlobColumnDef *bcd = dynamic_cast<BlobColumnDef *>(columnDefsM[b.col]);
    if (!bcd)
        throw FRError(_("Not a BLOB column."));
    bcd->reset(buffersM[b.row]);  // reset cached blob data
}

void DataGridRows::exportBlobFile(const wxString& filename, unsigned row,
    unsigned col, ProgressIndicator *pi)
{
    wxFFile fl(filename, "wb+");
    if (!fl.IsOpened())
        throw FRError(_("Cannot open destination file."));
    fr::IBlobPtr b = getBlob(row, col, true);

    if (b)
    {
        b->open();
        if (pi)
        {
            pi->initProgress(_("Saving..."), b->getLength());
        }
        while (!pi || !pi->isCanceled())
        {
            uint8_t buffer[32768];
            int size = b->read((void*)buffer, 32767);
            if (size < 1)
                break;
            fl.Write(buffer, size);
            if (pi)
                pi->stepProgress(size);
        }
        fl.Close();
        b->close();
    }
}

void DataGridRows::importBlobFile(const wxString& filename, unsigned row,
    unsigned col, ProgressIndicator *pi)
{
    wxFFile fl(filename, "rb");
    if (!fl.IsOpened())
        throw FRError(_("Cannot open BLOB file."));
    if (pi)
        pi->initProgress(_("Loading..."), fl.Length()); // wxFileOffset

    DataGridRowsBlob b = setBlobPrepare(row, col);
    if (b.blob)
    {
        b.blob->create();
        uint8_t buffer[32768];
        while (!fl.Eof())
        {
            size_t len = fl.Read(buffer, 32767);    // slow when not 32k
            if (len < 1 || (pi && pi->isCanceled()))
                break;
            b.blob->write(buffer, (int)len);
            if (pi)
                pi->stepProgress(len);
        }
        fl.Close();
        b.blob->close();
    }
    if (pi && pi->isCanceled())
        return;

    setBlob(b);
}

// returns the executed SQL statement
wxString DataGridRows::setFieldValue(unsigned row, unsigned col,
    const wxString& value, bool setNull)
{
    if (!statementDALM)
        throw FRError(_("Statement is not active."));
    wxString localValue = value;

    fr::ColumnType t = statementDALM->getColumnType(col);
    bool isRational = (t == fr::ColumnType::Float || t == fr::ColumnType::Double || t == fr::ColumnType::Numeric || t == fr::ColumnType::Decimal);

    if (isRational)
    {
        // Normalize decimal separator: if the value contains a comma but no
        // dot, treat the comma as decimal separator and replace it with a dot
        // so Firebird SQL always receives a dot as decimal separator.
        if (localValue.Contains(",") && !localValue.Contains("."))
            localValue.Replace(",", ".", true);
    }

    if (row >= buffersM.size() || col >= columnDefsM.size())
        return wxEmptyString;

    if (columnDefsM[col]->isReadOnly())
        throw FRError(_("This column is not editable."));

    bool isNullString = (localValue == "[null]" || localValue.Strip(wxString::both).Lower() == "[null]");

    // user wants to store null
    bool newIsNull = (
        (!dynamic_cast<StringColumnDef*>(columnDefsM[col]) && (localValue.IsEmpty() || isNullString))
        || (setNull && isNullString)
        || isNullString);

    if (newIsNull && !columnDefsM[col]->isNullable())
        throw FRError(_("This column does not accept NULLs."));

    // If cell was already NULL and remains NULL, no update needed
    if (buffersM[row]->isFieldNull(col) && newIsNull)
        return wxEmptyString;

    // If cell was not NULL and value is unchanged, no update needed
    if (!buffersM[row]->isFieldNull(col) && !newIsNull
        && getFieldValue(row, col) == localValue)
    {
        return wxEmptyString;
    }

    // to ensure atomicity, we create a temporary buffer, try to store value
    // in it and also in database. if anything fails, we revert to the values
    // from temp buffer
    DataGridRowBuffer *oldRecord;
    // we create a copy of appropriate type
    InsertedGridRowBuffer* test =
        dynamic_cast<InsertedGridRowBuffer *>(buffersM[row]);
    if (test)
        oldRecord = new InsertedGridRowBuffer(test);
    else
        oldRecord = new DataGridRowBuffer(buffersM[row]);
    try
    {
        buffersM[row]->setFieldNA(col, false);
        if (newIsNull)
            buffersM[row]->setFieldNull(col, true);
        else
        {
            columnDefsM[col]->setFromString(buffersM[row], localValue);
            buffersM[row]->setFieldNull(col, false);
        }

        // run the UPDATE statement
        wxString tn = std2wxIdentifier(statementDALM->getColumnTable(col),
            databaseM->getCharsetConverter());
        wxString cn = std2wxIdentifier(statementDALM->getColumnName(col),
            databaseM->getCharsetConverter());

        Identifier iTn(tn, databaseM->getSqlDialect());
        Identifier iCn(cn, databaseM->getSqlDialect());

        wxString stm = "UPDATE " + iTn.getQuoted()
            + " SET " + iCn.getQuoted();
        if (newIsNull)
            stm += " = NULL WHERE ";
        else
        {
            fr::ColumnType type = statementDALM->getColumnType(col);
            int subtype = statementDALM->getColumnSubtype(col);

            if ((type == fr::ColumnType::Char || type == fr::ColumnType::Varchar) && (subtype == 1)) //OCTET
            {
                stm += " = x'";
                wxString lval = columnDefsM[col]->getAsFirebirdString(buffersM[row]);
                lval.Replace("-", "");
                lval.Replace("{", "");
                lval.Replace("}", "");
                lval.Replace(" ", "");
                stm += lval + "' WHERE ";
            }
            else
            {
                stm += " = '";
                wxString lval = columnDefsM[col]->getAsFirebirdString(buffersM[row]);
                if (isRational) //Fix locale problem for "," as decimal separator
                    lval.Replace(",", ".");
                stm += lval
                    + "' WHERE ";
            }
        }

        std::map<wxString, UniqueConstraint *>::iterator it =
            statementTablesM.find(tn);

        // MB: please do not remove this check. Although it is not needed,
        //     it helped me detect some subtle bugs much easier
        if (it == statementTablesM.end() || (*it).second == 0)
            throw FRError(_("This column should not be editable"));

        fr::IStatementPtr st = addWhereDAL((*it).second, stm, tn, oldRecord);
        st->execute();
        delete oldRecord;

        return stm;

    }
    catch(...)
    {
        DataGridRowBufferPool::destroy(buffersM[row]);       // delete the new record as it is invalid
        buffersM[row] = oldRecord;
        throw;
    }
}

