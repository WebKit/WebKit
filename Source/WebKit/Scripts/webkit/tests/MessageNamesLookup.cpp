/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MessageNames.h"

namespace IPC {

namespace Detail {

std::atomic<const MessageTable*> installedMessageTable;

const MessageTable& installCompleteMessageTableIfNoneInstalled()
{
    ASSERT_NOT_REACHED_WITH_MESSAGE("No IPC message table is installed: call IPC::setMessageTable() before the first lookup");
    // If the process installed its own table in the meantime, keep it.
    const MessageTable* installed = nullptr;
    if (installedMessageTable.compare_exchange_strong(installed, &completeMessageTable(), std::memory_order_relaxed))
        return completeMessageTable();
    return *installed;
}

} // namespace Detail

void setMessageTable(const MessageTable& table)
{
    Detail::installedMessageTable.store(&table, std::memory_order_relaxed);
}

ASCIILiteral processLiteral(ProcessName name)
{
    switch (name) {
    case ProcessName::UI:
        return "UI";
    case ProcessName::Networking:
        return "Networking";
    case ProcessName::GPU:
        return "GPU";
    case ProcessName::WebContent:
        return "WebContent";
    case ProcessName::Model:
        return "Model";
    case ProcessName::Unknown:
        return "Unknown";
    default:
        RELEASE_ASSERT_NOT_REACHED();
    }
};

ASCIILiteral dispatchedFrom(MessageName name)
{
    return processLiteral(Detail::messageDescription(name).dispatchedFrom);
};

ASCIILiteral dispatchedTo(MessageName name)
{
    return processLiteral(Detail::messageDescription(name).dispatchedTo);
};

} // namespace IPC
