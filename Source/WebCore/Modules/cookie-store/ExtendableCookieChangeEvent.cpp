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

#include "config.h"
#include "ExtendableCookieChangeEvent.h"

#include "JSExtendableCookieChangeEvent.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(ExtendableCookieChangeEvent);

Ref<ExtendableCookieChangeEvent> ExtendableCookieChangeEvent::create(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
{
    return adoptRef(*new ExtendableCookieChangeEvent(type, WTF::move(initializer), isTrusted));
}

ExtendableCookieChangeEvent::ExtendableCookieChangeEvent(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
    : ExtendableEvent(EventInterfaceType::ExtendableCookieChangeEvent, type, WTF::move(initializer), isTrusted)
    , m_changed(WTF::move(initializer.changed).value_or(Vector<CookieListItem> { }))
    , m_deleted(WTF::move(initializer.deleted).value_or(Vector<CookieListItem> { }))
{
}

ExtendableCookieChangeEvent::~ExtendableCookieChangeEvent() = default;

} // namespace WebCore
