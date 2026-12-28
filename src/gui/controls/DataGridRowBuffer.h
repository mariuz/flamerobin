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

#ifndef FR_DATAGRIDROWBUFFER_H
#define FR_DATAGRIDROWBUFFER_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

#include "engine/db/IBlob.h"
#include <core/FRInt128.h>
#include <core/FRDecimal.h>

// DataGridRowBuffer class
class DataGridRowBuffer
{
private:
    static constexpr uint8_t kFlagModified      = 1u << 0;
    static constexpr uint8_t kFlagDeleted       = 1u << 1;
    static constexpr uint8_t kFlagDeletableSet  = 1u << 2;
    static constexpr uint8_t kFlagDeletable     = 1u << 3;
    static constexpr uint8_t kFlagPooled        = 1u << 4;
    static constexpr unsigned kInlineDataBytes  = 32;

    uint32_t fieldCountM;
    uint32_t dataSizeM;
    uint32_t dataCapacityM;
    uint8_t flagsM;

    // Inline 64-column bitsets eliminate heap allocations for <= 64 columns.
    // For > 64 columns, extraBitWordsM stores [nullWords | stringLoadedWords].
    uint64_t inlineNullBitsM;
    uint64_t inlineLoadedBitsM;
    std::unique_ptr<uint64_t[]> extraBitWordsM;

    // Inline binary storage eliminates heap allocations when fixed-width
    // numeric/date/time payload fits within 32 bytes.
    alignas(8) uint8_t inlineDataM[kInlineDataBytes];
    std::unique_ptr<uint8_t[]> heapDataM;

    unsigned extraWordCount() const;
    uint8_t* dataPtr();
    const uint8_t* dataPtr() const;
    void ensureDataSize(unsigned needed);

protected:
    std::vector<wxString> stringsM;
    std::vector<fr::IBlobPtr> blobsM;
    void invalidateIsDeletable();
    void setIsModified(bool value);
public:
    explicit DataGridRowBuffer(unsigned fieldCount,
        unsigned initialDataBytes = 0,
        unsigned stringCapacity = 0,
        unsigned blobCapacity = 0);
    DataGridRowBuffer(const DataGridRowBuffer* other);
    virtual ~DataGridRowBuffer() {}

    bool isPooled() const { return (flagsM & kFlagPooled) != 0; }
    void setPooled(bool value)
    {
        if (value)
            flagsM |= kFlagPooled;
        else
            flagsM &= static_cast<uint8_t>(~kFlagPooled);
    }

    wxString getString(unsigned index) const;
    const wxString& getStringRef(unsigned index) const;
    fr::IBlobPtr getBlob(unsigned index) const;
    bool getValue(unsigned offset, double& value) const;
    bool getValue(unsigned offset, float& value) const;
    bool getValue(unsigned offset, dec16_t& value) const;
    bool getValue(unsigned offset, dec34_t& value) const;
    bool getValue(unsigned offset, int& value) const;
    bool getValue(unsigned offset, int64_t& value) const;
    bool getValue(unsigned offset, int128_t& value) const;
    bool getValue(unsigned offset, fr::DBKey& value, unsigned size) const;
    bool getValue32(unsigned offset, int& timeZone, bool& isGmtFallback) const;
    bool isFieldNull(unsigned num) const;
    void setFieldNull(unsigned num, bool isNull);
    virtual bool isFieldNA(unsigned num) const;
    virtual void setFieldNA(unsigned num, bool isNA);
    bool isStringLoaded(unsigned num) const;
    void setStringLoaded(unsigned num, bool isLoaded);
    void setString(unsigned num, const wxString& value);
    void setBlob(unsigned num, fr::IBlobPtr b);
    void setValue(unsigned offset, double value);
    void setValue(unsigned offset, float value);
    void setValue(unsigned offset, dec16_t value);
    void setValue(unsigned offset, dec34_t value);
    void setValue(unsigned offset, int value);
    void setValue(unsigned offset, int64_t value);
    void setValue(unsigned offset, int128_t value);
    void setValue(unsigned offset, fr::DBKey value);
    void setValue32(unsigned offset, int timeZone, bool isGmtFallback);

    virtual bool isInserted();
    bool isFieldModified(unsigned num);
    bool isDeletable();
    bool isDeletableIsSet();
    void setIsDeletable(bool value);
    bool isDeleted();
    void setIsDeleted(bool value);
};

// Chunked arena pool for fetched DataGridRowBuffer instances.
// Eliminates per-row heap allocations and improves cache locality across
// sorting, filtering, and painting. Callers destroy individual objects via
// destroy() (which invokes ~DataGridRowBuffer() for pooled buffers and
// delete for standalone heap buffers) before releaseChunks().
class DataGridRowBufferPool
{
public:
    static constexpr size_t kChunkSize = 256;

private:
    struct Chunk
    {
        alignas(DataGridRowBuffer) unsigned char storage[kChunkSize * sizeof(DataGridRowBuffer)];
        size_t used = 0;
    };

    std::mutex mutexM;
    std::vector<std::unique_ptr<Chunk>> chunksM;

public:
    DataGridRowBufferPool() = default;
    DataGridRowBufferPool(const DataGridRowBufferPool&) = delete;
    DataGridRowBufferPool& operator=(const DataGridRowBufferPool&) = delete;

    DataGridRowBuffer* allocate(unsigned fieldCount,
        unsigned initialDataBytes = 0,
        unsigned stringCapacity = 0,
        unsigned blobCapacity = 0)
    {
        void* slot = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutexM);
            if (chunksM.empty() || chunksM.back()->used >= kChunkSize)
                chunksM.push_back(std::make_unique<Chunk>());
            Chunk* chunk = chunksM.back().get();
            slot = chunk->storage + (chunk->used++ * sizeof(DataGridRowBuffer));
        }
        DataGridRowBuffer* buf = new (slot) DataGridRowBuffer(
            fieldCount, initialDataBytes, stringCapacity, blobCapacity);
        buf->setPooled(true);
        return buf;
    }

    static void destroy(DataGridRowBuffer* buf)
    {
        if (!buf)
            return;
        if (buf->isPooled())
            buf->~DataGridRowBuffer();
        else
            delete buf;
    }

    void releaseChunks()
    {
        std::lock_guard<std::mutex> lock(mutexM);
        chunksM.clear();
    }

    size_t chunkCount()
    {
        std::lock_guard<std::mutex> lock(mutexM);
        return chunksM.size();
    }
};

// class for rows inserted by user - to minimize memory usage of regular rows
// and also speed up code in DataGridRows::isFieldReadonly
class InsertedGridRowBuffer: public DataGridRowBuffer
{
protected:
    std::vector<bool> naFieldsM;
public:
    InsertedGridRowBuffer(unsigned fieldCount);
    InsertedGridRowBuffer(const InsertedGridRowBuffer* other);

    virtual bool isInserted();
    virtual bool isFieldNA(unsigned num) const;
    virtual void setFieldNA(unsigned num, bool isNA);
};

#endif
