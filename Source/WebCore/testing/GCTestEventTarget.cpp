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
#include "GCTestEventTarget.h"

#include "JSGCTestEventTarget.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(GCTestEventTarget);

static unsigned s_liveCount;

Ref<GCTestEventTarget> GCTestEventTarget::create(const String& name)
{
    return adoptRef(*new GCTestEventTarget(name));
}

GCTestEventTarget::GCTestEventTarget(const String& name)
    : m_name(name)
{
    // GCMemberTraits<EventTarget> finds the cell at (EventTarget*) - 16.
    RELEASE_ASSERT(std::bit_cast<uintptr_t>(static_cast<EventTarget*>(this)) == std::bit_cast<uintptr_t>(this));
    setEventTargetFlag(EventTargetFlag::IsGCAllocatedNonNode);
    didConstructGCRoot(this);
    ++s_liveCount;
}

GCTestEventTarget::~GCTestEventTarget()
{
    ASSERT(s_liveCount);
    --s_liveCount;
}

unsigned GCTestEventTarget::liveCount()
{
    return s_liveCount;
}

} // namespace WebCore
