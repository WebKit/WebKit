/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "Attachment.h"
#include "MessageNames.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/PlatformExportMacros.h>
#include <WebCore/SharedBuffer.h>
#include <wtf/Forward.h>
#include <wtf/OptionSet.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

#if PLATFORM(COCOA)
#include <wtf/MmapSpan.h>
#endif

namespace IPC {

enum class MessageFlags : uint8_t;
enum class ShouldDispatchWhenWaitingForSyncReply : uint8_t;

template<typename> struct ArgumentCoder;

class WEBKIT_SHARED_EXPORT Encoder final {
    WTF_MAKE_TZONE_ALLOCATED(Encoder);
public:
    Encoder(MessageName, uint64_t destinationID);
    ~Encoder();

    Encoder(const Encoder&) = delete;
    Encoder(Encoder&&) = delete;
    Encoder& operator=(const Encoder&) = delete;
    Encoder& operator=(Encoder&&) = delete;

    ReceiverName messageReceiverName() const { return receiverName(m_messageName); }
    MessageName messageName() const { return m_messageName; }
    uint64_t destinationID() const { return m_destinationID; }

    bool isSyncMessage() const { return messageIsSync(messageName()); }

    NODELETE void setShouldDispatchMessageWhenWaitingForSyncReply(ShouldDispatchWhenWaitingForSyncReply);

    NODELETE bool isFullySynchronousModeForTesting() const;
    NODELETE void setFullySynchronousModeForTesting();
    NODELETE void setShouldMaintainOrderingWithAsyncMessages();
    bool isAllowedWhenWaitingForSyncReply() const { return messageAllowedWhenWaitingForSyncReply(messageName()) || isFullySynchronousModeForTesting(); }
    bool isAllowedWhenWaitingForUnboundedSyncReply() const { return messageAllowedWhenWaitingForUnboundedSyncReply(messageName()); }

    void wrapForTesting(UniqueRef<Encoder>&&);

    template<typename T, size_t Extent> void encodeSpan(std::span<T, Extent>);
    template<typename T> void encodeObject(const T&);

    template<typename T>
    Encoder& operator<<(T&& t)
    {
        SUPPRESS_FORWARD_DECL_ARG ArgumentCoder<std::remove_cvref_t<T>>::encode(*this, std::forward<T>(t));
        return *this;
    }

    Encoder& operator<<(Attachment&& attachment)
    {
        addAttachment(WTF::move(attachment));
        return *this;
    }

    std::span<uint8_t> mutableSpan() LIFETIME_BOUND { return bodyBuffer().first(m_bufferSize); }
    std::span<const uint8_t> span() const LIFETIME_BOUND { return bodyBuffer().first(m_bufferSize); }

    void addAttachment(Attachment&&);
    size_t attachmentCount() const { return m_attachments.size(); }
    Attachment takeLastAttachment() { return m_attachments.takeLast(); }
    Vector<Attachment> releaseAttachments();
#if PLATFORM(COCOA)
    MmapSpan<uint8_t> releaseOutOfLineBuffer();
#endif
    void reserve(size_t);

#if PLATFORM(COCOA)
    static constexpr size_t maximumInlineBodySize = 4096;

    bool hasOutOfLineBuffer() const { return !!m_outOfLineBuffer; }
#endif

    static constexpr bool isIPCEncoder = true;

private:
    std::span<uint8_t> grow(size_t alignment, size_t) LIFETIME_BOUND;

    NODELETE std::span<uint8_t> bodyBuffer() LIFETIME_BOUND;
    NODELETE std::span<const uint8_t> bodyBuffer() const LIFETIME_BOUND;
    NODELETE size_t capacity() const;

    NODELETE bool hasAttachments() const;

    void encodeHeader();
    NODELETE const OptionSet<MessageFlags>& messageFlags() const LIFETIME_BOUND;
    NODELETE OptionSet<MessageFlags>& messageFlags() LIFETIME_BOUND;

    void freeBufferIfNecessary();

    MessageName m_messageName;
    uint64_t m_destinationID;

    Vector<Attachment> m_attachments;

    size_t m_bufferSize { 0 };
#if PLATFORM(COCOA)
    MmapSpan<uint8_t> m_outOfLineBuffer;
#endif
    Vector<uint8_t, 512> m_buffer;

    // Don't add members after m_buffer. Put them before m_buffer so we pack live data closer together
    // in the case that m_buffer only holds a small amount of data in its inline storage.
};

template<typename T, size_t Extent>
inline void Encoder::encodeSpan(std::span<T, Extent> span)
{
    auto bytes = asBytes(span);
    constexpr size_t alignment = alignof(T);
    ASSERT(!(reinterpret_cast<uintptr_t>(bytes.data()) % alignment));

    auto buffer = grow(alignment, bytes.size());
    memcpySpan(buffer, bytes);
}

template<typename T>
inline void Encoder::encodeObject(const T& object)
{
    static_assert(std::is_trivially_copyable_v<T>);
    encodeSpan(singleElementSpan(object));
}

} // namespace IPC
