/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#if ENABLE(APPLE_PAY)

#include "Event.h"
#include "JSValueInWrappedObject.h"
#include "PaymentSessionError.h"

namespace WebCore {

class PaymentSessionError;

class ApplePayCancelEvent : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(ApplePayCancelEvent);
public:
    static Ref<ApplePayCancelEvent> create(const AtomString& type, PaymentSessionError&& sessionError)
    {
        return adoptRef(*new ApplePayCancelEvent(type, WTF::move(sessionError)));
    }

    ApplePaySessionError sessionError() const;

    // [CachedAttribute] slots: a GC-allocated event caches in the C++ object, which its cell traces.
    JSValueInWrappedObject& cachedSessionError() LIFETIME_BOUND { return m_cachedSessionError; }

private:
    explicit ApplePayCancelEvent(const AtomString&, PaymentSessionError&&);

    PaymentSessionError m_sessionError;

    JSValueInWrappedObject m_cachedSessionError;
};

} // namespace WebCore

#endif // ENABLE(APPLE_PAY)
