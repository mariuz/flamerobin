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

#include "engine/db/fbcpp/FbCppExtensions.h"
#include <fb-cpp/Attachment.h>
#include <fb-cpp/Client.h>
#include <fb-cpp/Row.h>
#include <fb-cpp/Exception.h>
#include <firebird/Interface.h>

namespace fbcpp
{

StatementExt::StatementExt(Attachment& attachment, Transaction& transaction, std::string_view sql,
    const StatementOptions& options)
    : Statement(attachment)
{
    unsigned flags = fb::IStatement::PREPARE_PREFETCH_METADATA;

    if (options.getPrefetchLegacyPlan())
        flags |= fb::IStatement::PREPARE_PREFETCH_LEGACY_PLAN;

    if (options.getPrefetchPlan())
        flags |= fb::IStatement::PREPARE_PREFETCH_DETAILED_PLAN;

    // Use transaction for prepare to avoid "invalid transaction handle" on FB 3.
    statementHandle.reset(attachment.getHandle()->prepare(&statusWrapper, transaction.getHandle().get(),
        static_cast<unsigned>(sql.length()), sql.data(), options.getDialect(), flags));

    if (options.getCursorName().has_value())
        statementHandle->setCursorName(&statusWrapper, options.getCursorName()->c_str());

    if (options.getCursorType() == CursorType::SCROLLABLE)
        cursorFlags = fb::IStatement::CURSOR_TYPE_SCROLLABLE;

    type = static_cast<StatementType>(statementHandle->getType(&statusWrapper));

    auto processMetadata = [&](FbRef<fb::IMessageMetadata>& metadata, std::vector<Descriptor>& descriptors,
                                     std::vector<std::byte>& message)
    {
        if (!metadata)
            return;

        message.resize(metadata->getMessageLength(&statusWrapper));

        FbRef<fb::IMetadataBuilder> builder;

        const auto count = metadata->getCount(&statusWrapper);
        descriptors.reserve(count);
        auto safeString = [](const char* s) -> std::string {
            return s ? std::string(s) : std::string();
        };

        for (unsigned index = 0u; index < count; ++index)
        {
            Descriptor descriptor{
                .originalType = static_cast<DescriptorOriginalType>(metadata->getType(&statusWrapper, index)),
                .adjustedType = static_cast<DescriptorAdjustedType>(metadata->getType(&statusWrapper, index)),
                .scale = metadata->getScale(&statusWrapper, index),
                .length = metadata->getLength(&statusWrapper, index),
                .offset = 0,
                .nullOffset = 0,
                .isNullable = static_cast<bool>(metadata->isNullable(&statusWrapper, index)),
                .name = safeString(metadata->getField(&statusWrapper, index)),
                .relation = safeString(metadata->getRelation(&statusWrapper, index)),
                .alias = safeString(metadata->getAlias(&statusWrapper, index)),
                .owner = safeString(metadata->getOwner(&statusWrapper, index)),
                .charSetId = metadata->getCharSet(&statusWrapper, index),
                .subType = metadata->getSubType(&statusWrapper, index),
            };

            switch (descriptor.originalType)
            {
                case DescriptorOriginalType::TEXT:
                    if (!builder)
                        builder.reset(metadata->getBuilder(&statusWrapper));

                    builder->setType(&statusWrapper, index, static_cast<unsigned>(DescriptorOriginalType::VARYING));
                    builder->setLength(&statusWrapper, index, descriptor.length + 2);
                    if (descriptor.charSetId != 1)
                    {
                        builder->setCharSet(&statusWrapper, index, 127); // CS_dynamic
                        descriptor.charSetId = 127;
                    }
                    else
                    {
                        builder->setCharSet(&statusWrapper, index, 1);
                    }

                    descriptor.adjustedType = DescriptorAdjustedType::STRING;
                    descriptor.length += 2;
                    break;

                case DescriptorOriginalType::VARYING:
                    if (descriptor.charSetId != 1)
                    {
                        if (!builder)
                            builder.reset(metadata->getBuilder(&statusWrapper));

                        builder->setCharSet(&statusWrapper, index, 127); // CS_dynamic
                        descriptor.charSetId = 127;
                    }
                    descriptor.adjustedType = DescriptorAdjustedType::STRING;
                    break;

                case DescriptorOriginalType::SHORT:
                case DescriptorOriginalType::LONG:
                case DescriptorOriginalType::INT64:
                    if (descriptor.scale != 0)
                        descriptor.adjustedType = DescriptorAdjustedType::INT64;
                    else
                    {
                        switch (descriptor.originalType)
                        {
                            case DescriptorOriginalType::SHORT:
                                descriptor.adjustedType = DescriptorAdjustedType::INT16;
                                break;
                            case DescriptorOriginalType::LONG:
                                descriptor.adjustedType = DescriptorAdjustedType::INT32;
                                break;
                            case DescriptorOriginalType::INT64:
                                descriptor.adjustedType = DescriptorAdjustedType::INT64;
                                break;
                            default:
                                break;
                        }
                    }
                    break;

                case DescriptorOriginalType::FLOAT:
                    descriptor.adjustedType = DescriptorAdjustedType::FLOAT;
                    break;

                case DescriptorOriginalType::DOUBLE:
                    descriptor.adjustedType = DescriptorAdjustedType::DOUBLE;
                    break;

                case DescriptorOriginalType::TIMESTAMP:
                    descriptor.adjustedType = DescriptorAdjustedType::TIMESTAMP;
                    break;

                case DescriptorOriginalType::DATE:
                    descriptor.adjustedType = DescriptorAdjustedType::DATE;
                    break;

                case DescriptorOriginalType::TIME:
                    descriptor.adjustedType = DescriptorAdjustedType::TIME;
                    break;

                case DescriptorOriginalType::TIMESTAMP_TZ:
                    descriptor.adjustedType = DescriptorAdjustedType::TIMESTAMP_TZ;
                    break;

                case DescriptorOriginalType::TIMESTAMP_TZ_EX:
                    if (!builder)
                        builder.reset(metadata->getBuilder(&statusWrapper));

                    builder->setType(&statusWrapper, index, SQL_TIMESTAMP_TZ);
                    descriptor.adjustedType = DescriptorAdjustedType::TIMESTAMP_TZ;
                    break;

                case DescriptorOriginalType::TIME_TZ:
                    descriptor.adjustedType = DescriptorAdjustedType::TIME_TZ;
                    break;

                case DescriptorOriginalType::TIME_TZ_EX:
                    if (!builder)
                        builder.reset(metadata->getBuilder(&statusWrapper));

                    builder->setType(&statusWrapper, index, SQL_TIME_TZ);
                    descriptor.adjustedType = DescriptorAdjustedType::TIME_TZ;
                    break;

                case DescriptorOriginalType::INT128:
                    descriptor.adjustedType = DescriptorAdjustedType::INT128;
                    break;

                case DescriptorOriginalType::DEC16:
                    descriptor.adjustedType = DescriptorAdjustedType::DECFLOAT16;
                    break;

                case DescriptorOriginalType::DEC34:
                    descriptor.adjustedType = DescriptorAdjustedType::DECFLOAT34;
                    break;

                case DescriptorOriginalType::BOOLEAN:
                    descriptor.adjustedType = DescriptorAdjustedType::BOOLEAN;
                    break;

                case DescriptorOriginalType::BLOB:
                    descriptor.adjustedType = DescriptorAdjustedType::BLOB;
                    break;

                default:
                    break;
            }

            descriptors.push_back(std::move(descriptor));
        }

        if (builder)
        {
            metadata.reset(builder->getMetadata(&statusWrapper));
            message.resize(metadata->getMessageLength(&statusWrapper));
        }

        for (unsigned index = 0u; index < count; ++index)
        {
            descriptors[index].offset = metadata->getOffset(&statusWrapper, index);
            descriptors[index].nullOffset = metadata->getNullOffset(&statusWrapper, index);
            descriptors[index].length = metadata->getLength(&statusWrapper, index);
        }
    };

    inMetadata.reset(statementHandle->getInputMetadata(&statusWrapper));
    processMetadata(inMetadata, inDescriptors, inMessage);

    outMetadata.reset(statementHandle->getOutputMetadata(&statusWrapper));
    processMetadata(outMetadata, outDescriptors, outMessage);

    outRow = std::make_unique<Row>(attachment.getClient(), outDescriptors, std::span{outMessage});
}

void StatementExt::free()
{
    assert(isValid());

    closeCursor();

    if (!attachment || !attachment->isValid())
    {
        statementHandle.reset();
        return;
    }

    detail::closeAndResetFbRef(statementHandle, [this](fb::IStatement* raw) {
        raw->free(&statusWrapper);
    });
}

void StatementExt::closeCursor()
{
    assert(isValid());

    if (resultSetHandle)
    {
        const bool attValid = (attachment != nullptr && attachment->isValid());
        const bool txValid = (cursorTransactionM == nullptr || cursorTransactionM->isValid());

        if (!txValid)
        {
            // YTransaction::destroy(0) already detached this cursor without
            // DF_RELEASE; drop both our extra guard ref and FbRef's ref
            // directly without entering YEntry (which in Firebird's YResultSet
            // retains a raw YAttachment* even after commit + disconnect).
            resultSetHandle->release();
            resultSetHandle.reset();
        }
        else if (!attValid)
        {
            // YAttachment::destroy(0) -> YStatement::destroy(0) already called
            // cursor->destroy(DF_RELEASE), consuming the extra guard ref (2 -> 1).
            resultSetHandle.reset();
        }
        else
        {
            // Both attachment and transaction are active: close() consumes the
            // extra guard ref (2 -> 1) and reset() consumes FbRef's ref (1 -> 0).
            try
            {
                resultSetHandle->close(&statusWrapper);
            }
            catch (...)
            {
                cursorTransactionM = nullptr;
                resultSetHandle->release();
                resultSetHandle.reset();
                currentRow = false;
                throw;
            }
            resultSetHandle.reset();
        }
        cursorTransactionM = nullptr;
    }

    currentRow = false;
}

bool StatementExt::execute(Transaction& transaction)
{
    assert(isValid());
    assert(transaction.isValid());

    closeCursor();

    const auto outMessageData = outMessage.data();

    if (outMessageData)
    {
        for (const auto& descriptor : outDescriptors)
            *reinterpret_cast<std::int16_t*>(&outMessageData[descriptor.nullOffset]) = FB_TRUE;
    }

    switch (type)
    {
        case StatementType::SELECT:
        case StatementType::SELECT_FOR_UPDATE:
            resultSetHandle.reset(statementHandle->openCursor(&statusWrapper, transaction.getHandle().get(),
                inMetadata.get(), inMessage.data(), outMetadata.get(), cursorFlags));
            if (resultSetHandle)
            {
                // Hold a guard reference so YStatement::destroy(0) on sudden
                // attachment disconnect cannot delete YResultSet behind FbRef.
                resultSetHandle->addRef();
                cursorTransactionM = &transaction;
            }
            currentRow = resultSetHandle &&
                resultSetHandle->fetchNext(&statusWrapper, outMessageData) == fb::IStatus::RESULT_OK;
            return currentRow;

        default:
            statementHandle->execute(&statusWrapper, transaction.getHandle().get(), inMetadata.get(), inMessage.data(),
                outMetadata.get(), outMessageData);
            currentRow = !outDescriptors.empty();
            return true;
    }
}

StatementExt& StatementExt::operator=(StatementExt&& o) noexcept
{
    if (this != &o)
    {
        if (isValid())
        {
            try
            {
                free();
            }
            catch (...)
            {
                cursorTransactionM = nullptr;
                resultSetHandle.reset();
                statementHandle.reset();
                currentRow = false;
            }
        }
        cursorTransactionM = o.cursorTransactionM;
        o.cursorTransactionM = nullptr;
        Statement::operator=(std::move(o));
    }
    return *this;
}

StatementExt::~StatementExt() noexcept
{
    if (isValid())
    {
        try
        {
            free();
        }
        catch (...)
        {
            cursorTransactionM = nullptr;
            resultSetHandle.reset();
            statementHandle.reset();
            currentRow = false;
        }
    }
}

AttachmentExt& AttachmentExt::operator=(AttachmentExt&& o) noexcept
{
    if (this != &o)
    {
        if (isValid())
        {
            try
            {
                disconnect();
            }
            catch (...)
            {
                handle.reset();
            }
        }
        Attachment::operator=(std::move(o));
    }
    return *this;
}

AttachmentExt::~AttachmentExt() noexcept
{
    if (isValid())
    {
        try
        {
            disconnect();
        }
        catch (...)
        {
            handle.reset();
        }
    }
}

void AttachmentExt::disconnectOrDropSafe(bool drop)
{
    assert(isValid());

    impl::StatusWrapper statusWrapper{*client};

    detail::closeAndResetFbRef(handle, [&](fb::IAttachment* raw) {
        if (drop)
            raw->dropDatabase(&statusWrapper);
        else
            raw->detach(&statusWrapper);
    });
}

void AttachmentExt::disconnect()
{
    disconnectOrDropSafe(false);
}

void AttachmentExt::dropDatabase()
{
    disconnectOrDropSafe(true);
}

BlobExt::~BlobExt() noexcept
{
    if (isValid())
    {
        try
        {
            close();
        }
        catch (...)
        {
            handle.reset();
        }
    }
}

void BlobExt::cancel()
{
    assert(isValid());

    if (!attachment.isValid() || !transaction.isValid())
    {
        handle.reset();
        return;
    }

    detail::closeAndResetFbRef(handle, [this](fb::IBlob* raw) {
        raw->cancel(&statusWrapper);
    });
}

void BlobExt::close()
{
    assert(isValid());

    if (!attachment.isValid() || !transaction.isValid())
    {
        handle.reset();
        return;
    }

    detail::closeAndResetFbRef(handle, [this](fb::IBlob* raw) {
        raw->close(&statusWrapper);
    });
}

TransactionExt::TransactionExt(Client& client)
    : Transaction(client)
{
}

TransactionExt::~TransactionExt() noexcept
{
    if (isValid())
    {
        try
        {
            if (state == TransactionState::ACTIVE && (!attachmentM || attachmentM->isValid()))
                rollback();
            else
            {
                handle.reset();
                state = TransactionState::ROLLED_BACK;
            }
        }
        catch (...)
        {
            handle.reset();
            state = TransactionState::ROLLED_BACK;
        }
    }
}

void TransactionExt::start(Attachment& attachment, const TransactionOptions& options)
{
    assert(!isValid());

    const auto master = client.getMaster();
    impl::StatusWrapper statusWrapper{client};

    auto tpbBuilder = Transaction::buildTpb(master, statusWrapper, options);
    const auto tpbBuffer = tpbBuilder->getBuffer(&statusWrapper);
    const auto tpbBufferLen = tpbBuilder->getBufferLength(&statusWrapper);

    handle.reset(attachment.getHandle()->startTransaction(&statusWrapper, tpbBufferLen, tpbBuffer));
    attachmentM = &attachment;
    state = TransactionState::ACTIVE;
}

void TransactionExt::commit()
{
    assert(isValid());
    assert(state == TransactionState::ACTIVE || state == TransactionState::PREPARED);

    if (attachmentM && !attachmentM->isValid())
    {
        handle.reset();
        attachmentM = nullptr;
        state = TransactionState::ROLLED_BACK;
        throw FbCppException("Database attachment is no longer connected");
    }

    impl::StatusWrapper statusWrapper{client};

    detail::closeAndResetFbRef(handle, [&](fb::ITransaction* raw) {
        raw->commit(&statusWrapper);
    });
    attachmentM = nullptr;
    state = TransactionState::COMMITTED;
}

void TransactionExt::rollback()
{
    assert(isValid());
    assert(state == TransactionState::ACTIVE || state == TransactionState::PREPARED);

    if (attachmentM && !attachmentM->isValid())
    {
        handle.reset();
        attachmentM = nullptr;
        state = TransactionState::ROLLED_BACK;
        return;
    }

    impl::StatusWrapper statusWrapper{client};

    detail::closeAndResetFbRef(handle, [&](fb::ITransaction* raw) {
        raw->rollback(&statusWrapper);
    });
    attachmentM = nullptr;
    state = TransactionState::ROLLED_BACK;
}

void TransactionExt::abandon() noexcept
{
    handle.reset();
    attachmentM = nullptr;
    state = TransactionState::ROLLED_BACK;
}

} // namespace fbcpp
