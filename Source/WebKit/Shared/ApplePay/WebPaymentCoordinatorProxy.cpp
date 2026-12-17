/*
 * Copyright (C) 2015-2020 Apple Inc. All rights reserved.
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
#include "WebPaymentCoordinatorProxy.h"

#if ENABLE(APPLE_PAY)

#include "MessageReceiverMap.h"
#include "MessageSenderInlines.h"
#include "WebPageProxy.h"
#include "WebPaymentCoordinatorMessages.h"
#include "WebPaymentCoordinatorProxyMessages.h"
#include "WebProcessProxy.h"
#include <WebCore/ApplePayCouponCodeUpdate.h>
#include <WebCore/ApplePayPaymentAuthorizationResult.h>
#include <WebCore/ApplePayPaymentMethodUpdate.h>
#include <WebCore/ApplePayReferenceRequest.h>
#include <WebCore/ApplePayShippingContactUpdate.h>
#include <WebCore/ApplePayShippingMethodUpdate.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
#include <WebCore/PaymentSessionError.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, *messageSenderConnection())
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, *messageSenderConnection(), completion)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebPaymentCoordinatorProxy);

NODELETE static WeakPtr<WebPaymentCoordinatorProxy>& activePaymentCoordinatorProxy()
{
    static NeverDestroyed<WeakPtr<WebPaymentCoordinatorProxy>> activePaymentCoordinatorProxy;
    return activePaymentCoordinatorProxy.get();
}

IPC::Connection* WebPaymentCoordinatorProxy::messageSenderConnection() const
{
    CheckedPtr client = m_client.get();
    return client ? client->paymentCoordinatorConnection(*this) : nullptr;
}

uint64_t WebPaymentCoordinatorProxy::messageSenderDestinationID() const
{
    return m_destinationID->toUInt64();
}

void WebPaymentCoordinatorProxy::canMakePayments(CompletionHandler<void(bool)>&& reply)
{
    platformCanMakePayments(WTF::move(reply));
}

void WebPaymentCoordinatorProxy::canMakePaymentsWithActiveCard(const String& merchantIdentifier, const String& domainName, CompletionHandler<void(bool)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!merchantIdentifier.isNull(), completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!domainName.isNull(), completionHandler(false));
    platformCanMakePaymentsWithActiveCard(merchantIdentifier, domainName, WTF::move(completionHandler));
}

void WebPaymentCoordinatorProxy::openPaymentSetup(const String& merchantIdentifier, const String& domainName, CompletionHandler<void(bool)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!merchantIdentifier.isNull(), completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!domainName.isNull(), completionHandler(false));
    platformOpenPaymentSetup(merchantIdentifier, domainName, WTF::move(completionHandler));
}

void WebPaymentCoordinatorProxy::showPaymentUI(WebCore::PageIdentifier destinationID, WebPageProxyIdentifier webPageProxyID, const URL& originatingURL, const Vector<URL>& linkIconURLs, const WebCore::ApplePaySessionPaymentRequest& paymentRequest, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
    if (paymentRequest.isReferencePayment()) {
        showReferencePaymentUI(destinationID, webPageProxyID, originatingURL, linkIconURLs, paymentRequest, WTF::move(completionHandler));
        return;
    }
#endif

    becomeActivePaymentCoordinator(webPageProxyID);

    MESSAGE_CHECK_COMPLETION(canBegin(), completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!m_destinationID, completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!m_authorizationPresenter, completionHandler(false));
#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
    if (paymentRequest.usesDelegateValidation()) {
        auto sharedPreferences = sharedPreferencesForWebProcess();
        MESSAGE_CHECK_COMPLETION(sharedPreferences && sharedPreferences->applePayDelegatedWebCheckoutEnabled, completionHandler(false));
    }
#endif

    m_destinationID = destinationID;
    m_state = State::Activating;

    platformShowPaymentUI(webPageProxyID, originatingURL, linkIconURLs, paymentRequest, [weakThis = WeakPtr { *this }](bool result) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->didFinishShowingPaymentUI(result);
    });

    completionHandler(true);
}

void WebPaymentCoordinatorProxy::becomeActivePaymentCoordinator(WebPageProxyIdentifier webPageProxyID)
{
    if (RefPtr coordinator = activePaymentCoordinatorProxy())
        coordinator->didReachFinalState();
    activePaymentCoordinatorProxy() = *this;

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
    protect(m_client)->paymentCoordinatorDidUseUserActivation(webPageProxyID);
#else
    UNUSED_PARAM(webPageProxyID);
#endif
}

void WebPaymentCoordinatorProxy::didFinishShowingPaymentUI(bool result)
{
    if (m_state == State::Idle) {
        ASSERT(!activePaymentCoordinatorProxy());
        ASSERT(!m_destinationID);
        ASSERT(m_merchantValidationState == MerchantValidationState::Idle);
        return;
    }

    ASSERT(m_state == State::Activating);
    if (!result) {
        didReachFinalState();
        return;
    }

    m_state = State::Active;
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
void WebPaymentCoordinatorProxy::showReferencePaymentUI(WebCore::PageIdentifier destinationID, WebPageProxyIdentifier webPageProxyID, const URL& originatingURL, const Vector<URL>& linkIconURLs, const WebCore::ApplePaySessionPaymentRequest& paymentRequest, CompletionHandler<void(bool)>&& completionHandler)
{
    if (activePaymentCoordinatorProxy() != this) {
        MESSAGE_CHECK_COMPLETION(canBegin(), completionHandler(false));
        MESSAGE_CHECK_COMPLETION(!m_destinationID, completionHandler(false));
        MESSAGE_CHECK_COMPLETION(!m_authorizationPresenter, completionHandler(false));
    }
#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
    if (paymentRequest.usesDelegateValidation()) {
        auto sharedPreferences = sharedPreferencesForWebProcess();
        MESSAGE_CHECK_COMPLETION(sharedPreferences && sharedPreferences->applePayDelegatedWebCheckoutEnabled, completionHandler(false));
    }
#endif

    protect(m_client)->paymentCoordinatorConsumeUserActivationForReferencePayment(webPageProxyID, [weakThis = WeakPtr { *this }, destinationID, webPageProxyID, originatingURL, linkIconURLs, paymentRequest = paymentRequest, completionHandler = WTF::move(completionHandler)](ReferencePaymentUIAllowed allowed) mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return completionHandler(false);

        if (allowed == ReferencePaymentUIAllowed::No) {
            completionHandler(true);
            protectedThis->send(Messages::WebPaymentCoordinator::DidCancelPaymentSession(WebCore::PaymentSessionError { nullptr, WebCore::PaymentSessionError::Reason::UserActivationRequired }), destinationID);
            return;
        }

        if (activePaymentCoordinatorProxy() != protectedThis.get() && (!protectedThis->canBegin() || protectedThis->m_destinationID || protectedThis->m_authorizationPresenter))
            return completionHandler(false);

        paymentRequest.setIsReferencePayment(false);
        protectedThis->showPaymentUI(destinationID, webPageProxyID, originatingURL, linkIconURLs, paymentRequest, WTF::move(completionHandler));
    });
}
#endif

void WebPaymentCoordinatorProxy::completeMerchantValidation(const WebCore::PaymentMerchantSession& paymentMerchantSession)
{
    // It's possible that the payment has been canceled already.
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_merchantValidationState == MerchantValidationState::Validating);

    platformCompleteMerchantValidation(paymentMerchantSession);
    m_merchantValidationState = MerchantValidationState::ValidationComplete;
}

void WebPaymentCoordinatorProxy::completeShippingMethodSelection(std::optional<WebCore::ApplePayShippingMethodUpdate>&& update)
{
    // It's possible that the payment has been canceled already.
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_state == State::ShippingMethodSelected);

    platformCompleteShippingMethodSelection(WTF::move(update));
    m_state = State::Active;
}

void WebPaymentCoordinatorProxy::completeShippingContactSelection(std::optional<WebCore::ApplePayShippingContactUpdate>&& update)
{
    // It's possible that the payment has been canceled already.
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_state == State::ShippingContactSelected);

    platformCompleteShippingContactSelection(WTF::move(update));
    m_state = State::Active;
}

void WebPaymentCoordinatorProxy::completePaymentMethodSelection(std::optional<WebCore::ApplePayPaymentMethodUpdate>&& update)
{
    // It's possible that the payment has been canceled already.
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_state == State::PaymentMethodSelected);

    platformCompletePaymentMethodSelection(WTF::move(update));
    m_state = State::Active;
}

#if ENABLE(APPLE_PAY_COUPON_CODE)

void WebPaymentCoordinatorProxy::completeCouponCodeChange(std::optional<WebCore::ApplePayCouponCodeUpdate>&& update)
{
    // It's possible that the payment has been canceled already.
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_state == State::CouponCodeChanged);

    platformCompleteCouponCodeChange(WTF::move(update));
    m_state = State::Active;
}

#endif // ENABLE(APPLE_PAY_COUPON_CODE)

void WebPaymentCoordinatorProxy::completePaymentSession(WebCore::ApplePayPaymentAuthorizationResult&& result)
{
    // It's possible that the payment has been canceled already.
    if (!canCompletePayment())
        return;

    bool isFinalState = result.isFinalState();

    platformCompletePaymentSession(WTF::move(result));

    if (!isFinalState) {
        m_state = State::Active;
        return;
    }

    m_state = State::Completing;
}

void WebPaymentCoordinatorProxy::abortPaymentSession()
{
    // It's possible that the payment has been canceled already.
    if (!canAbort())
        return;

    didReachFinalState();
}

void WebPaymentCoordinatorProxy::cancelPaymentSession()
{
    if (!canCancel())
        return;

    didReachFinalState();
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)

void WebPaymentCoordinatorProxy::prepareReferenceSession(const WebCore::ApplePayReferenceRequest& request, bool shouldDiscloseCapability, CompletionHandler<void(std::optional<String>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION(!request.clientIdentifier.isEmpty(), completionHandler(std::nullopt));

    // PassKit admits the network process for any app with a web view, so check that the app is a web browser.
    CheckedPtr client = m_client;
    if (!client || !client->paymentCoordinatorHostAppHasWebBrowserEntitlement(*this))
        return completionHandler(std::nullopt);

    platformPrepareReferenceSession(request, shouldDiscloseCapability, WTF::move(completionHandler));
}

#endif // ENABLE(APPLE_PAY_REFERENCE_SESSION)

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)

void WebPaymentCoordinatorProxy::showDelegatedWebCheckoutUI(WebCore::PageIdentifier destinationID, WebPageProxyIdentifier webPageProxyID, const URL& originatingURL, const Vector<URL>& linkIconURLs, CompletionHandler<void(bool)>&& completionHandler)
{
    becomeActivePaymentCoordinator(webPageProxyID);

    MESSAGE_CHECK_COMPLETION(canBegin(), completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!m_destinationID, completionHandler(false));
    MESSAGE_CHECK_COMPLETION(!m_authorizationPresenter, completionHandler(false));

    m_destinationID = destinationID;
    m_state = State::Activating;

    platformShowDelegatedWebCheckoutUI(webPageProxyID, originatingURL, linkIconURLs, [weakThis = WeakPtr { *this }](bool result) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->didFinishShowingPaymentUI(result);
    });

    completionHandler(true);
}

void WebPaymentCoordinatorProxy::completeDelegateValidation(const std::optional<String>& delegateSession)
{
    if (m_state == State::Idle)
        return;

    MESSAGE_CHECK(m_delegateValidationState == DelegateValidationState::Validating);

    platformCompleteDelegateValidation(delegateSession);
    m_delegateValidationState = DelegateValidationState::ValidationComplete;
}

#endif // ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)

void WebPaymentCoordinatorProxy::presenterWillValidateMerchant(PaymentAuthorizationPresenter&, const URL& url)
{
    ASSERT(m_merchantValidationState == MerchantValidationState::Idle);

    m_merchantValidationState = MerchantValidationState::Validating;
    send(Messages::WebPaymentCoordinator::ValidateMerchant(url.string()));
}

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)

void WebPaymentCoordinatorProxy::presenterWillValidateDelegate(PaymentAuthorizationPresenter&)
{
    ASSERT(m_delegateValidationState == DelegateValidationState::Idle);

    m_delegateValidationState = DelegateValidationState::Validating;
    send(Messages::WebPaymentCoordinator::ValidateDelegate());
}

void WebPaymentCoordinatorProxy::presenterDidCompleteDelegatedWebCheckoutPayment(PaymentAuthorizationPresenter&)
{
    if (m_state != State::Active)
        return;

    m_state = State::Completing;
    send(Messages::WebPaymentCoordinator::DidCompleteDelegatedWebCheckoutPayment());
}

#endif // ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)

void WebPaymentCoordinatorProxy::presenterDidAuthorizePayment(PaymentAuthorizationPresenter&, const WebCore::Payment& payment)
{
    m_state = State::Authorized;
    send(Messages::WebPaymentCoordinator::DidAuthorizePayment(payment));
}

void WebPaymentCoordinatorProxy::presenterDidFinish(PaymentAuthorizationPresenter&, WebCore::PaymentSessionError&& error)
{
    didReachFinalState(WTF::move(error));
}

void WebPaymentCoordinatorProxy::presenterDidSelectShippingMethod(PaymentAuthorizationPresenter&, const WebCore::ApplePayShippingMethod& shippingMethod)
{
    ASSERT(m_state == State::Active);

    m_state = State::ShippingMethodSelected;
    send(Messages::WebPaymentCoordinator::DidSelectShippingMethod(shippingMethod));
}

#if ENABLE(APPLE_PAY_COUPON_CODE)

void WebPaymentCoordinatorProxy::presenterDidChangeCouponCode(PaymentAuthorizationPresenter&, const String& couponCode)
{
    ASSERT(m_state == State::Active);

    m_state = State::CouponCodeChanged;
    send(Messages::WebPaymentCoordinator::DidChangeCouponCode(couponCode));
}

#endif // ENABLE(APPLE_PAY_COUPON_CODE)

void WebPaymentCoordinatorProxy::presenterDidSelectShippingContact(PaymentAuthorizationPresenter&, const WebCore::PaymentContact& shippingContact)
{
    ASSERT(m_state == State::Active);

    m_state = State::ShippingContactSelected;
    send(Messages::WebPaymentCoordinator::DidSelectShippingContact(shippingContact));
}

CocoaWindow* WebPaymentCoordinatorProxy::presentingWindowForPaymentAuthorization(PaymentAuthorizationPresenter&) const
{
    CheckedPtr client = m_client.get();
    return client ? client->paymentCoordinatorPresentingWindow(*this) : nullptr;
}

void WebPaymentCoordinatorProxy::presenterDidSelectPaymentMethod(PaymentAuthorizationPresenter&, const WebCore::PaymentMethod& paymentMethod)
{
    ASSERT(m_state == State::Active);

    m_state = State::PaymentMethodSelected;
    send(Messages::WebPaymentCoordinator::DidSelectPaymentMethod(paymentMethod));
}

bool WebPaymentCoordinatorProxy::canBegin() const
{
    switch (m_state) {
    case State::Idle:
        return true;

    case State::Activating:
    case State::Active:
    case State::Authorized:
    case State::Completing:
    case State::ShippingMethodSelected:
    case State::ShippingContactSelected:
    case State::PaymentMethodSelected:
#if ENABLE(APPLE_PAY_COUPON_CODE)
    case State::CouponCodeChanged:
#endif
    case State::Deactivating:
        return false;
    }
}

bool WebPaymentCoordinatorProxy::canCancel() const
{
    switch (m_state) {
    case State::Activating:
    case State::Active:
    case State::Authorized:
    case State::ShippingMethodSelected:
    case State::ShippingContactSelected:
    case State::PaymentMethodSelected:
#if ENABLE(APPLE_PAY_COUPON_CODE)
    case State::CouponCodeChanged:
#endif
        return true;

    case State::Completing:
    case State::Idle:
    case State::Deactivating:
        return false;
    }
}

bool WebPaymentCoordinatorProxy::canCompletePayment() const
{
    switch (m_state) {
    case State::Authorized:
        return true;

    case State::Idle:
    case State::Activating:
    case State::Active:
    case State::Completing:
    case State::ShippingMethodSelected:
    case State::ShippingContactSelected:
    case State::PaymentMethodSelected:
#if ENABLE(APPLE_PAY_COUPON_CODE)
    case State::CouponCodeChanged:
#endif
    case State::Deactivating:
        return false;
    }
}

bool WebPaymentCoordinatorProxy::canAbort() const
{
    switch (m_state) {
    case State::Activating:
    case State::Active:
    case State::Authorized:
    case State::ShippingMethodSelected:
    case State::ShippingContactSelected:
    case State::PaymentMethodSelected:
#if ENABLE(APPLE_PAY_COUPON_CODE)
    case State::CouponCodeChanged:
#endif
        return true;

    case State::Completing:
    case State::Idle:
    case State::Deactivating:
        return false;
    }
}

void WebPaymentCoordinatorProxy::webProcessExited()
{
    if (m_state != State::Idle)
        m_state = State::Deactivating;
}

void WebPaymentCoordinatorProxy::didReachFinalState(WebCore::PaymentSessionError&& error)
{
    ASSERT(!canBegin());

    if (canCancel())
        send(Messages::WebPaymentCoordinator::DidCancelPaymentSession(error));

    platformHidePaymentUI();

    m_authorizationPresenter = nullptr;
    m_destinationID = std::nullopt;
    m_merchantValidationState = MerchantValidationState::Idle;
#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
    m_delegateValidationState = DelegateValidationState::Idle;
#endif
    m_state = State::Idle;

    ASSERT(activePaymentCoordinatorProxy() == this);
    activePaymentCoordinatorProxy() = nullptr;
}

}

#undef MESSAGE_CHECK

#endif
