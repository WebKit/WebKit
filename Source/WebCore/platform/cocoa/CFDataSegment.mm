/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#import "config.h"
#import "CFDataSegment.h"

#import <wtf/OSAllocator.h>
#import <wtf/cf/VectorCF.h>

namespace WebCore {

// The static analyzer can't see into CFDataGetBytePtr() and CFDataGetLength(). They may flatten a discontiguous NSData
// into new memory, but they can't destroy WebKit objects.
SUPPRESS_NODELETE NODELETE static std::span<const uint8_t> cfDataSpan(CFDataRef data)
{
    return WTF::span(data);
}

Ref<CFDataSegment> CFDataSegment::create(RetainPtr<CFDataRef>&& data)
{
    return adoptRef(*new CFDataSegment(WTF::move(data)));
}

CFDataSegment::CFDataSegment(RetainPtr<CFDataRef>&& data)
    : m_data(WTF::move(data))
{
}

std::span<const uint8_t> CFDataSegment::span() const LIFETIME_BOUND
{
    return cfDataSpan(m_data.get());
}

void CFDataSegment::iterate(NOESCAPE const Function<void(std::span<const uint8_t>)>& apply) const
{
    [(__bridge NSData *)m_data.get() enumerateByteRangesUsingBlock:^(const void *bytes, NSRange byteRange, BOOL *) {
        apply(unsafeMakeSpan(static_cast<const uint8_t*>(bytes), byteRange.length));
    }];
}

void CFDataSegment::hintMemoryNotNeededSoon() const
{
    OSAllocator::hintMemoryNotNeededSoon(const_cast<UInt8*>(CFDataGetBytePtr(m_data.get())), CFDataGetLength(m_data.get()));
}

} // namespace WebCore
