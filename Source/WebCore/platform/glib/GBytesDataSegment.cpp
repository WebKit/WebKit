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

#include "config.h"
#include "GBytesDataSegment.h"

#include <wtf/glib/GSpanExtras.h>

namespace WebCore {

// The static analyzer can't see into g_bytes_get_data(), which can't destroy WebKit objects.
SUPPRESS_NODELETE NODELETE static std::span<const uint8_t> gBytesSpan(const GRefPtr<GBytes>& data)
{
    return WTF::span(data);
}

Ref<GBytesDataSegment> GBytesDataSegment::create(GRefPtr<GBytes>&& data)
{
    return adoptRef(*new GBytesDataSegment(WTF::move(data)));
}

GBytesDataSegment::GBytesDataSegment(GRefPtr<GBytes>&& data)
    : m_data(WTF::move(data))
{
}

std::span<const uint8_t> GBytesDataSegment::span() const LIFETIME_BOUND
{
    return gBytesSpan(m_data);
}

} // namespace WebCore
