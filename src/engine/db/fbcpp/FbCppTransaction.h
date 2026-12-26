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

#ifndef FR_FBCPP_TRANSACTION_H
#define FR_FBCPP_TRANSACTION_H

#include "engine/db/ITransaction.h"
#include "engine/db/fbcpp/FbCppExtensions.h"
#include <atomic>
#include <cstdint>
#include <memory>

namespace fr
{

class FbCppDatabase;

class FbCppTransaction : public ITransaction
{
public:
    explicit FbCppTransaction(std::shared_ptr<FbCppDatabase> database);
    virtual ~FbCppTransaction() = default;

    virtual void start() override;
    virtual void commit() override;
    virtual void rollback() override;
    virtual void commitRetain() override;
    virtual void rollbackRetain() override;
    virtual bool isActive() override;

    virtual void setAccessMode(TransactionAccessMode mode) override;
    virtual void setIsolationLevel(TransactionIsolationLevel level) override;
    virtual void setLockResolution(TransactionLockResolution resolution) override;

    fbcpp::Transaction& getFbCppTransaction();
    std::shared_ptr<fbcpp::TransactionExt> getFbCppTransactionPtr() const { return transactionM; }
    std::shared_ptr<fbcpp::Attachment> getAttachmentSnapshot() const { return attachmentSnapshotM; }
    uint64_t getGeneration() const { return generationM.load(std::memory_order_acquire); }
    bool isValidForGeneration(uint64_t expectedGen) const;

    static bool isConnectionOrHandleLost(const fbcpp::DatabaseException& e) noexcept;

private:
    void discardDeadTransaction() noexcept;

    std::shared_ptr<FbCppDatabase> databaseM;
    std::shared_ptr<fbcpp::Attachment> attachmentSnapshotM;
    std::shared_ptr<fbcpp::TransactionExt> transactionM;
    std::atomic<bool> startedM{false};
    std::atomic<uint64_t> generationM{0};
    uint64_t attachmentGenerationM = 0;
    TransactionAccessMode modeM;
    TransactionIsolationLevel levelM;
    TransactionLockResolution resolutionM;
};

} // namespace fr

#endif // FR_FBCPP_TRANSACTION_H
