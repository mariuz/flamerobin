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

#include <algorithm>
#include <cstring>

#include "gui/controls/DataGridRowBuffer.h"

// Time + timestamp internal struct
union TimeZoneBufferValue
{
    int rawValue;
    struct _s
    {
        uint16_t timeZone16;
        uint8_t isGmtFallback:1;
    } s;
};

unsigned DataGridRowBuffer::extraWordCount() const
{
    if (fieldCountM <= 64)
        return 0;
    return (fieldCountM - 64 + 63) / 64;
}

uint8_t* DataGridRowBuffer::dataPtr()
{
    return heapDataM ? heapDataM.get() : inlineDataM;
}

const uint8_t* DataGridRowBuffer::dataPtr() const
{
    return heapDataM ? heapDataM.get() : inlineDataM;
}

void DataGridRowBuffer::ensureDataSize(unsigned needed)
{
    if (needed <= dataSizeM)
        return;

    if (needed <= dataCapacityM)
    {
        std::memset(dataPtr() + dataSizeM, 0, needed - dataSizeM);
        dataSizeM = needed;
        return;
    }

    unsigned newCap = std::max(needed, dataCapacityM * 2u);
    std::unique_ptr<uint8_t[]> newBuf(new uint8_t[newCap]());
    if (dataSizeM > 0)
        std::memcpy(newBuf.get(), dataPtr(), dataSizeM);
    heapDataM = std::move(newBuf);
    dataCapacityM = newCap;
    dataSizeM = needed;
}

DataGridRowBuffer::DataGridRowBuffer(unsigned fieldCount,
    unsigned initialDataBytes, unsigned stringCapacity, unsigned blobCapacity)
    : fieldCountM(fieldCount), dataSizeM(0), dataCapacityM(kInlineDataBytes),
      flagsM(0), inlineNullBitsM(0), inlineLoadedBitsM(0)
{
    // Initialize all fields as NULL and strings as not loaded.
    if (fieldCountM >= 64)
        inlineNullBitsM = ~uint64_t(0);
    else if (fieldCountM > 0)
        inlineNullBitsM = (uint64_t(1) << fieldCountM) - 1;

    const unsigned extraWords = extraWordCount();
    if (extraWords > 0)
    {
        extraBitWordsM.reset(new uint64_t[extraWords * 2]());
        for (unsigned w = 0; w < extraWords; ++w)
            extraBitWordsM[w] = ~uint64_t(0);
    }

    if (initialDataBytes > 0)
        ensureDataSize(initialDataBytes);
    if (stringCapacity > 0)
        stringsM.reserve(stringCapacity);
    if (blobCapacity > 0)
        blobsM.reserve(blobCapacity);
}

DataGridRowBuffer::DataGridRowBuffer(const DataGridRowBuffer* other)
    : fieldCountM(other->fieldCountM), dataSizeM(0),
      dataCapacityM(kInlineDataBytes),
      flagsM(static_cast<uint8_t>(other->flagsM & ~kFlagPooled)),
      inlineNullBitsM(other->inlineNullBitsM),
      inlineLoadedBitsM(other->inlineLoadedBitsM),
      stringsM(other->stringsM), blobsM(other->blobsM)
{
    const unsigned extraWords = extraWordCount();
    if (extraWords > 0 && other->extraBitWordsM)
    {
        extraBitWordsM.reset(new uint64_t[extraWords * 2]);
        std::memcpy(extraBitWordsM.get(), other->extraBitWordsM.get(),
            extraWords * 2 * sizeof(uint64_t));
    }

    if (other->dataSizeM > 0)
    {
        ensureDataSize(other->dataSizeM);
        std::memcpy(dataPtr(), other->dataPtr(), other->dataSizeM);
    }
}

wxString DataGridRowBuffer::getString(unsigned index) const
{
    if (index >= stringsM.size())
        return wxEmptyString;
    return stringsM[index];
}

const wxString& DataGridRowBuffer::getStringRef(unsigned index) const
{
    static const wxString emptyStr;
    if (index >= stringsM.size())
        return emptyStr;
    return stringsM[index];
}

fr::IBlobPtr DataGridRowBuffer::getBlob(unsigned index) const
{
    if (index >= blobsM.size())
        return nullptr;
    return blobsM[index];
}

bool DataGridRowBuffer::getValue(unsigned offset, double& value) const
{
    if (offset + sizeof(double) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(double));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, float& value) const
{
    if (offset + sizeof(float) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(float));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, dec16_t& value) const
{
    if (offset + sizeof(dec16_t) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(dec16_t));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, dec34_t& value) const
{
    if (offset + sizeof(dec34_t) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(dec34_t));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, int& value) const
{
    if (offset + sizeof(int) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(int));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, int64_t& value) const
{
    if (offset + sizeof(int64_t) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(int64_t));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, int128_t& value) const
{
    if (offset + sizeof(int128_t) > dataSizeM)
        return false;
    std::memcpy(&value, dataPtr() + offset, sizeof(int128_t));
    return true;
}

bool DataGridRowBuffer::getValue(unsigned offset, fr::DBKey& value,
    unsigned size) const
{
    if (offset + size > dataSizeM)
        return false;
    std::memcpy(value.data(), dataPtr() + offset,
        std::min(static_cast<unsigned>(value.size()), size));
    return true;
}

bool DataGridRowBuffer::getValue32(unsigned offset, int& timeZone, bool& isGmtFallback) const
{
    TimeZoneBufferValue value;
    if (!getValue(offset, value.rawValue))
        return false;
    timeZone = value.s.timeZone16;
    isGmtFallback = (bool)value.s.isGmtFallback;
    return true;
}

bool DataGridRowBuffer::isFieldNA(unsigned /*num*/) const
{
    return false;
}

void DataGridRowBuffer::setFieldNA(unsigned /* num */, bool /* isNA */)
{
    // should never happen
    invalidateIsDeletable();
}

bool DataGridRowBuffer::isFieldNull(unsigned num) const
{
    if (num >= fieldCountM)
        return false;
    if (num < 64)
        return ((inlineNullBitsM >> num) & uint64_t(1)) != 0;
    const unsigned extraIdx = num - 64;
    return ((extraBitWordsM[extraIdx / 64] >> (extraIdx % 64)) & uint64_t(1)) != 0;
}

void DataGridRowBuffer::setFieldNull(unsigned num, bool isNull)
{
    if (num >= fieldCountM)
        return;
    if (num < 64)
    {
        const uint64_t mask = uint64_t(1) << num;
        if (isNull)
            inlineNullBitsM |= mask;
        else
            inlineNullBitsM &= ~mask;
    }
    else
    {
        const unsigned extraIdx = num - 64;
        const uint64_t mask = uint64_t(1) << (extraIdx % 64);
        if (isNull)
            extraBitWordsM[extraIdx / 64] |= mask;
        else
            extraBitWordsM[extraIdx / 64] &= ~mask;
    }
    invalidateIsDeletable();
}

bool DataGridRowBuffer::isStringLoaded(unsigned num) const
{
    if (num >= fieldCountM)
        return false;
    if (num < 64)
        return ((inlineLoadedBitsM >> num) & uint64_t(1)) != 0;
    const unsigned extraWords = extraWordCount();
    const unsigned extraIdx = num - 64;
    return ((extraBitWordsM[extraWords + (extraIdx / 64)] >> (extraIdx % 64)) & uint64_t(1)) != 0;
}

void DataGridRowBuffer::setStringLoaded(unsigned num, bool isLoaded)
{
    if (num >= fieldCountM)
        return;
    if (num < 64)
    {
        const uint64_t mask = uint64_t(1) << num;
        if (isLoaded)
            inlineLoadedBitsM |= mask;
        else
            inlineLoadedBitsM &= ~mask;
    }
    else
    {
        const unsigned extraWords = extraWordCount();
        const unsigned extraIdx = num - 64;
        const uint64_t mask = uint64_t(1) << (extraIdx % 64);
        if (isLoaded)
            extraBitWordsM[extraWords + (extraIdx / 64)] |= mask;
        else
            extraBitWordsM[extraWords + (extraIdx / 64)] &= ~mask;
    }
    invalidateIsDeletable();
}

void DataGridRowBuffer::setString(unsigned num, const wxString& value)
{
    if (num >= stringsM.size())
        stringsM.resize(num + 1, wxEmptyString);
    stringsM[num] = value;
    setStringLoaded(num, true);
}

void DataGridRowBuffer::setBlob(unsigned num, fr::IBlobPtr value)
{
    if (num >= blobsM.size())
        blobsM.resize(num + 1);
    blobsM[num] = value;
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, double value)
{
    ensureDataSize(offset + sizeof(double));
    std::memcpy(dataPtr() + offset, &value, sizeof(double));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, float value)
{
    ensureDataSize(offset + sizeof(float));
    std::memcpy(dataPtr() + offset, &value, sizeof(float));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, dec16_t value)
{
    ensureDataSize(offset + sizeof(dec16_t));
    std::memcpy(dataPtr() + offset, &value, sizeof(dec16_t));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, dec34_t value)
{
    ensureDataSize(offset + sizeof(dec34_t));
    std::memcpy(dataPtr() + offset, &value, sizeof(dec34_t));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, int value)
{
    ensureDataSize(offset + sizeof(int));
    std::memcpy(dataPtr() + offset, &value, sizeof(int));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, int64_t value)
{
    ensureDataSize(offset + sizeof(int64_t));
    std::memcpy(dataPtr() + offset, &value, sizeof(int64_t));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, int128_t value)
{
    ensureDataSize(offset + sizeof(int128_t));
    std::memcpy(dataPtr() + offset, &value, sizeof(int128_t));
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue(unsigned offset, fr::DBKey value)
{
    ensureDataSize(offset + static_cast<unsigned>(value.size()));
    std::memcpy(dataPtr() + offset, value.data(), value.size());
    invalidateIsDeletable();
}

void DataGridRowBuffer::setValue32(unsigned offset, int timeZone, bool isGmtFallback)
{
    TimeZoneBufferValue value{};
    value.s.timeZone16 = (uint16_t)timeZone;
    value.s.isGmtFallback = isGmtFallback;
    setValue(offset, value.rawValue);
}

bool DataGridRowBuffer::isInserted()
{
    return false;
}

bool DataGridRowBuffer::isFieldModified(unsigned /*num*/)
{
    // TODO: maintain on a per-field basis
    return (flagsM & kFlagModified) != 0;
}

void DataGridRowBuffer::setIsModified(bool value)
{
    if (value)
        flagsM |= kFlagModified;
    else
        flagsM &= static_cast<uint8_t>(~kFlagModified);
}

void DataGridRowBuffer::invalidateIsDeletable()
{
    flagsM &= static_cast<uint8_t>(~(kFlagDeletableSet | kFlagDeletable));
}

bool DataGridRowBuffer::isDeletable()
{
    wxASSERT((flagsM & kFlagDeletableSet) != 0);
    return (flagsM & kFlagDeletable) != 0;
}

bool DataGridRowBuffer::isDeletableIsSet()
{
    return (flagsM & kFlagDeletableSet) != 0;
}

void DataGridRowBuffer::setIsDeletable(bool value)
{
    flagsM |= kFlagDeletableSet;
    if (value)
        flagsM |= kFlagDeletable;
    else
        flagsM &= static_cast<uint8_t>(~kFlagDeletable);
}

bool DataGridRowBuffer::isDeleted()
{
    return (flagsM & kFlagDeleted) != 0;
}

void DataGridRowBuffer::setIsDeleted(bool value)
{
    if (value)
        flagsM |= kFlagDeleted;
    else
        flagsM &= static_cast<uint8_t>(~kFlagDeleted);
}

InsertedGridRowBuffer::InsertedGridRowBuffer(unsigned fieldCount)
    :DataGridRowBuffer(fieldCount)
{
}

InsertedGridRowBuffer::InsertedGridRowBuffer(const InsertedGridRowBuffer* b2)
    :DataGridRowBuffer(b2)
{
    naFieldsM = b2->naFieldsM;
}

bool InsertedGridRowBuffer::isInserted()
{
    return true;
}

bool InsertedGridRowBuffer::isFieldNA(unsigned num) const
{
    return (num < naFieldsM.size() && naFieldsM[num]);
}

void InsertedGridRowBuffer::setFieldNA(unsigned num, bool isNA)
{
    if (num < naFieldsM.size())
        naFieldsM[num] = isNA;
    else if (isNA)  // we need to resize and set
    {
        naFieldsM.resize(num + 1, false);
        naFieldsM[num] = true;
    }
    invalidateIsDeletable();
}
