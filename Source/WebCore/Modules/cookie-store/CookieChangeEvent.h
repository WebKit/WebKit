/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "CookieChangeEventInit.h"
#include "Event.h"
#include "JSValueInWrappedObject.h"
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class CookieChangeEvent final : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(CookieChangeEvent);
public:
    using Init = CookieChangeEventInit;

    NODELETE static Ref<CookieChangeEvent> create(const AtomString& type, Init&&, IsTrusted = IsTrusted::No);
    ~CookieChangeEvent();

    const Vector<CookieListItem>& changed() const LIFETIME_BOUND { return m_changed; }
    const Vector<CookieListItem>& deleted() const LIFETIME_BOUND { return m_deleted; }

    // [CachedAttribute] slots: a GC-allocated event caches in the C++ object, which its cell traces.
    JSValueInWrappedObject& cachedChanged() LIFETIME_BOUND { return m_cachedChanged; }
    JSValueInWrappedObject& cachedDeleted() LIFETIME_BOUND { return m_cachedDeleted; }

private:
    CookieChangeEvent(const AtomString& type, Init&&, IsTrusted);

    Vector<CookieListItem> m_changed;
    Vector<CookieListItem> m_deleted;

    JSValueInWrappedObject m_cachedChanged;
    JSValueInWrappedObject m_cachedDeleted;
};

} // namespace WebCore
