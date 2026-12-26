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

#ifndef FR_FBCPP_EXTENSIONS_H
#define FR_FBCPP_EXTENSIONS_H

#include <fb-cpp/fb-cpp.h>
#include <fb-cpp/Attachment.h>
#include <fb-cpp/Blob.h>
#include <fb-cpp/Statement.h>
#include <fb-cpp/Transaction.h>

namespace fbcpp
{

namespace detail
{

// Terminal Firebird OO API methods (IBlob::close/cancel, IResultSet::close,
// IStatement::free, ITransaction::commit/rollback,
// IAttachment::detach/dropDatabase) consume the caller's reference count via
// Why::YHelper::destroy2(DF_RELEASE) when they succeed without errors, while
// FbRef::reset() / ~FbRef() also calls release(). Taking an extra reference
// around the terminal call prevents double-release use-after-free (#779).
template <typename H, typename Fn>
void closeAndResetFbRef(FbRef<H>& ref, Fn&& closeFn)
{
    if (!ref)
        return;

    H* raw = ref.get();
    raw->addRef();
    try
    {
        closeFn(raw);
    }
    catch (...)
    {
        raw->release();
        throw;
    }
    ref.reset();
}

} // namespace detail

class AttachmentExt : public Attachment
{
public:
    using Attachment::Attachment;

    AttachmentExt(AttachmentExt&&) noexcept = default;
    AttachmentExt& operator=(AttachmentExt&& o) noexcept;

    AttachmentExt(const AttachmentExt&) = delete;
    AttachmentExt& operator=(const AttachmentExt&) = delete;

    ~AttachmentExt() noexcept;

    void disconnect();
    void dropDatabase();

private:
    void disconnectOrDropSafe(bool drop);
};

class BlobExt : public Blob
{
public:
    using Blob::Blob;

    BlobExt(BlobExt&&) noexcept = default;
    BlobExt& operator=(BlobExt&&) = delete;

    BlobExt(const BlobExt&) = delete;
    BlobExt& operator=(const BlobExt&) = delete;

    ~BlobExt() noexcept;

    void cancel();
    void close();
};

class StatementExt : public Statement
{
public:
    StatementExt(Attachment& attachment, Transaction& transaction, std::string_view sql,
        const StatementOptions& options = {});

    StatementExt(StatementExt&&) noexcept = default;
    StatementExt& operator=(StatementExt&& o) noexcept;

    StatementExt(const StatementExt&) = delete;
    StatementExt& operator=(const StatementExt&) = delete;

    ~StatementExt() noexcept;

    void free();
    void closeCursor();
    bool execute(Transaction& transaction);

private:
    Transaction* cursorTransactionM = nullptr;
};

class TransactionExt : public Transaction
{
public:
    explicit TransactionExt(Client& client);

    TransactionExt(TransactionExt&&) noexcept = default;
    TransactionExt& operator=(TransactionExt&&) = delete;

    TransactionExt(const TransactionExt&) = delete;
    TransactionExt& operator=(const TransactionExt&) = delete;

    ~TransactionExt() noexcept;

    void start(Attachment& attachment, const TransactionOptions& options = {});
    void commit();
    void rollback();
    void abandon() noexcept;

private:
    Attachment* attachmentM = nullptr;
};

} // namespace fbcpp

#endif // FR_FBCPP_EXTENSIONS_H
