/*
 * Copyright (C) 2017-2018 Apple Inc. All rights reserved.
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

#if ENABLE(PAYMENT_REQUEST)

#include "ActiveDOMObject.h"
#include "ContextDestructionObserver.h"
#include "EventTarget.h"
#include "EventTargetInterfaces.h"
#include "ExceptionOr.h"
#include "JSValueInWrappedObject.h"
#include "PaymentAddress.h"
#include <JavaScriptCore/Strong.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class Document;
class PaymentRequest;

struct PaymentCompleteDetails;
struct PaymentValidationErrors;

enum class PaymentComplete;

template<typename IDLType> class DOMPromiseDeferred;

class PaymentResponse final : public ActiveDOMObject, public EventTarget, public RefCounted<PaymentResponse> {
    WTF_MAKE_TZONE_ALLOCATED(PaymentResponse);
public:
    using DetailsFunction = Function<JSC::Strong<JSC::JSObject>(JSC::JSGlobalObject&)>;

    static Ref<PaymentResponse> create(ScriptExecutionContext* context, PaymentRequest& request)
    {
        auto response = adoptRef(*new PaymentResponse(context, request));
        response->finishConstruction();
        return response;
    }

    ~PaymentResponse();

    // ContextDestructionObserver.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    const RefPtr<StringImpl>& requestId() const LIFETIME_BOUND { return m_requestId; }
    void setRequestId(StringImpl* requestId) { m_requestId = requestId; }

    const RefPtr<StringImpl>& methodName() const LIFETIME_BOUND { return m_methodName; }
    void setMethodName(StringImpl* methodName) { m_methodName = methodName; }

    const DetailsFunction& detailsFunction() const LIFETIME_BOUND { return m_detailsFunction; }
    void setDetailsFunction(DetailsFunction&&);

    JSValueInWrappedObject& cachedDetails() LIFETIME_BOUND { return m_cachedDetails; }

    PaymentAddress* shippingAddress() const LIFETIME_BOUND { return m_shippingAddress.get(); }
    void setShippingAddress(PaymentAddress* shippingAddress) { m_shippingAddress = shippingAddress; }

    const RefPtr<StringImpl>& shippingOption() const LIFETIME_BOUND { return m_shippingOption; }
    void setShippingOption(StringImpl* shippingOption) { m_shippingOption = shippingOption; }

    const RefPtr<StringImpl>& payerName() const LIFETIME_BOUND { return m_payerName; }
    void setPayerName(StringImpl* payerName) { m_payerName = payerName; }

    const RefPtr<StringImpl>& payerEmail() const LIFETIME_BOUND { return m_payerEmail; }
    void setPayerEmail(StringImpl* payerEmail) { m_payerEmail = payerEmail; }

    const RefPtr<StringImpl>& payerPhone() const LIFETIME_BOUND { return m_payerPhone; }
    void setPayerPhone(StringImpl* payerPhone) { m_payerPhone = payerPhone; }

    void complete(Document&, std::optional<PaymentComplete>&&, std::optional<PaymentCompleteDetails>&&, DOMPromiseDeferred<void>&&);
    void retry(const Document&, PaymentValidationErrors&&, DOMPromiseDeferred<void>&&);
    void abortWithException(Exception&&);
    bool hasRetryPromise() const { return !!m_retryPromise; }
    void settleRetryPromise(ExceptionOr<void>&& = { });

private:
    PaymentResponse(ScriptExecutionContext*, PaymentRequest&);
    void finishConstruction();

    // ActiveDOMObject
    void stop() final;
    void suspend(ReasonForSuspension) final;

    // EventTarget
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::PaymentResponse; }
    NODELETE ScriptExecutionContext* scriptExecutionContext() const final;
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }

    enum class State {
        Created,
        Completed,
        Stopped,
    };

    WeakPtr<PaymentRequest, WeakPtrImplWithEventTargetData> m_request;
    RefPtr<StringImpl> m_requestId;
    RefPtr<StringImpl> m_methodName;
    DetailsFunction m_detailsFunction;
    JSValueInWrappedObject m_cachedDetails;
    RefPtr<PaymentAddress> m_shippingAddress;
    RefPtr<StringImpl> m_shippingOption;
    RefPtr<StringImpl> m_payerName;
    RefPtr<StringImpl> m_payerEmail;
    RefPtr<StringImpl> m_payerPhone;
    State m_state { State::Created };
    std::unique_ptr<DOMPromiseDeferred<void>> m_retryPromise;
    RefPtr<PendingActivity<PaymentResponse>> m_pendingActivity;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(PaymentResponse)

#endif // ENABLE(PAYMENT_REQUEST)
