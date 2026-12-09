/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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

#include "ApplePayPaymentMethod.h"
#include "Event.h"
#include "JSValueInWrappedObject.h"

namespace WebCore {

class PaymentMethod;

class ApplePayPaymentMethodSelectedEvent final : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(ApplePayPaymentMethodSelectedEvent);
public:
    static Ref<ApplePayPaymentMethodSelectedEvent> create(const AtomString& type, const PaymentMethod& paymentMethod)
    {
        return adoptRef(*new ApplePayPaymentMethodSelectedEvent(type, paymentMethod));
    }

    virtual ~ApplePayPaymentMethodSelectedEvent();

    const ApplePayPaymentMethod& paymentMethod() LIFETIME_BOUND { return m_paymentMethod; }

    // [CachedAttribute] slots: a GC-allocated event caches in the C++ object, which its cell traces.
    JSValueInWrappedObject& cachedPaymentMethod() LIFETIME_BOUND { return m_cachedPaymentMethod; }

private:
    ApplePayPaymentMethodSelectedEvent(const AtomString& type, const PaymentMethod&);

    const ApplePayPaymentMethod m_paymentMethod;

    JSValueInWrappedObject m_cachedPaymentMethod;
};

}

#endif
