/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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

#if USE(MEDIATOOLBOX)

#include "WebKitSharedExportMacros.h"
#include <WebCore/CAAudioStreamDescription.h>
#include <WebCore/CARingBuffer.h>
#include <WebCore/SharedMemory.h>
#include <bit>
#include <limits>
#include <wtf/Atomics.h>
#include <wtf/Function.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit {

class SharedCARingBufferBase : public WebCore::CARingBuffer {
    WTF_MAKE_TZONE_ALLOCATED(SharedCARingBufferBase);
protected:
    SharedCARingBufferBase(size_t bytesPerFrame, size_t frameCount, uint32_t numChannelStream, Ref<WebCore::SharedMemory>);
    void* data() final { return byteCast<Byte>(m_storage->mutableSpan().subspan(sizeof(TimeBoundsBuffer)).data()); }
    TimeBoundsBuffer& timeBoundsBuffer() final { return spanReinterpretCast<TimeBoundsBuffer>(m_storage->mutableSpan().first(sizeof(TimeBoundsBuffer))).front(); }

    const Ref<WebCore::SharedMemory> m_storage;
};

struct ConsumerSharedCARingBufferHandle {
    static constexpr uint64_t maximumFrameCount = std::bit_floor(std::numeric_limits<uint32_t>::max());

    WebCore::SharedMemory::Handle memory;
    uint64_t frameCount { 0 };

    void takeOwnershipOfMemory(WebCore::MemoryLedger ledger) { memory.takeOwnershipOfMemory(ledger); }
};

class ConsumerSharedCARingBuffer final : public SharedCARingBufferBase {
    WTF_MAKE_TZONE_ALLOCATED(ConsumerSharedCARingBuffer);
public:
    using Handle = ConsumerSharedCARingBufferHandle;

    // FIXME: Remove this deprecated constructor.
    static std::unique_ptr<ConsumerSharedCARingBuffer> map(const WebCore::CAAudioStreamDescription& format, Handle&& handle)
    {
        return map(format.bytesPerFrame(), format.numberOfChannelStreams(), WTF::move(handle));
    }
    WEBKIT_SHARED_EXPORT static std::unique_ptr<ConsumerSharedCARingBuffer> map(uint32_t bytesPerFrame, uint32_t numChannelStreams, Handle&&);
protected:
    using SharedCARingBufferBase::SharedCARingBufferBase;
};

class ProducerSharedCARingBuffer final : public SharedCARingBufferBase {
    WTF_MAKE_TZONE_ALLOCATED(ProducerSharedCARingBuffer);
public:
    struct Pair {
        std::unique_ptr<ProducerSharedCARingBuffer> producer;
        ConsumerSharedCARingBuffer::Handle consumer;
    };
    WEBKIT_SHARED_EXPORT static std::optional<Pair> allocate(const WebCore::CAAudioStreamDescription& format, size_t frameCount);
protected:
    using SharedCARingBufferBase::SharedCARingBufferBase;
};

}

#endif
