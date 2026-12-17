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

#import "config.h"
#import "NetworkConnectionToWebProcess.h"
#import "NetworkProcessProxyMessages.h"

#if PLATFORM(IOS_FAMILY)

#import "NetworkProcess.h"
#import "NetworkSessionCocoa.h"
#import "PaymentAuthorizationController.h"

namespace WebKit {
    
#if ENABLE(APPLE_PAY_REMOTE_UI)

WebPaymentCoordinatorProxy& NetworkConnectionToWebProcess::paymentCoordinator() LIFETIME_BOUND
{
    if (!m_paymentCoordinator)
        m_paymentCoordinator = WebPaymentCoordinatorProxy::create(*this);
    return *m_paymentCoordinator;
}

IPC::Connection* NetworkConnectionToWebProcess::paymentCoordinatorConnection(const WebPaymentCoordinatorProxy&)
{
    return &connection();
}

UIViewController *NetworkConnectionToWebProcess::paymentCoordinatorPresentingViewController(const WebPaymentCoordinatorProxy&)
{
    return nil;
}

#if ENABLE(APPLE_PAY_REMOTE_UI_USES_SCENE)
void NetworkConnectionToWebProcess::getWindowSceneAndBundleIdentifierForPaymentPresentation(WebPageProxyIdentifier webPageProxyIdentifier, CompletionHandler<void(const String&, const String&)>&& completionHandler)
{
    NetworkProcess::singleton().parentProcessConnection()->sendWithAsyncReply(Messages::NetworkProcessProxy::GetWindowSceneAndBundleIdentifierForPaymentPresentation(webPageProxyIdentifier), WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::notifyWillPresentPaymentUI(WebPageProxyIdentifier webPageProxyIdentifier)
{
    NetworkProcess::singleton().parentProcessConnection()->send(Messages::NetworkProcessProxy::NotifyWillPresentPaymentUI(webPageProxyIdentifier), 0);
}
#endif

void NetworkConnectionToWebProcess::getPaymentCoordinatorEmbeddingUserAgent(WebPageProxyIdentifier webPageProxyIdentifier, CompletionHandler<void(const String&)>&& completionHandler)
{
    protect(NetworkProcess::singleton().parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::GetPaymentCoordinatorEmbeddingUserAgent { webPageProxyIdentifier }, WTF::move(completionHandler));
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
void NetworkConnectionToWebProcess::paymentCoordinatorConsumeUserActivationForReferencePayment(WebPageProxyIdentifier webPageProxyIdentifier, CompletionHandler<void(ReferencePaymentUIAllowed)>&& completionHandler)
{
    protect(NetworkProcess::singleton().parentProcessConnection())->sendWithAsyncReply(Messages::NetworkProcessProxy::ConsumeUserActivationForReferencePayment { webProcessIdentifier(), webPageProxyIdentifier }, WTF::move(completionHandler));
}

void NetworkConnectionToWebProcess::paymentCoordinatorDidUseUserActivation(WebPageProxyIdentifier webPageProxyIdentifier)
{
    protect(NetworkProcess::singleton().parentProcessConnection())->send(Messages::NetworkProcessProxy::DidUseUserActivationForPaymentUI { webProcessIdentifier(), webPageProxyIdentifier }, 0);
}
#endif

CocoaWindow *NetworkConnectionToWebProcess::paymentCoordinatorPresentingWindow(const WebPaymentCoordinatorProxy&) const
{
    return nil;
}

std::optional<SharedPreferencesForWebProcess> NetworkConnectionToWebProcess::sharedPreferencesForWebPaymentMessages() const
{
    return m_sharedPreferencesForWebProcess;
}

const String& NetworkConnectionToWebProcess::paymentCoordinatorBoundInterfaceIdentifier(const WebPaymentCoordinatorProxy&)
{
    if (auto* session = downcast<NetworkSessionCocoa>(networkSession()))
        return session->boundInterfaceIdentifier();
    return emptyString();
}

const String& NetworkConnectionToWebProcess::paymentCoordinatorCTDataConnectionServiceType(const WebPaymentCoordinatorProxy&)
{
    if (auto* session = downcast<NetworkSessionCocoa>(networkSession()))
        return session->dataConnectionServiceType();
    return emptyString();
}

const String& NetworkConnectionToWebProcess::paymentCoordinatorSourceApplicationBundleIdentifier(const WebPaymentCoordinatorProxy&)
{
    if (auto* session = downcast<NetworkSessionCocoa>(networkSession()))
        return session->sourceApplicationBundleIdentifier();
    return emptyString();
}

const String& NetworkConnectionToWebProcess::paymentCoordinatorSourceApplicationSecondaryIdentifier(const WebPaymentCoordinatorProxy&)
{
    if (auto* session = downcast<NetworkSessionCocoa>(networkSession()))
        return session->sourceApplicationSecondaryIdentifier();
    return emptyString();
}

Ref<PaymentAuthorizationPresenter> NetworkConnectionToWebProcess::paymentCoordinatorAuthorizationPresenter(WebPaymentCoordinatorProxy& coordinator, PKPaymentRequest *request)
{
    return PaymentAuthorizationController::create(coordinator, request);
}

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
RefPtr<PaymentAuthorizationPresenter> NetworkConnectionToWebProcess::paymentCoordinatorDelegatedWebCheckoutPresenter(WebPaymentCoordinatorProxy& coordinator, const URL& originatingURL, const Vector<URL>& linkIconURLs)
{
    return PaymentAuthorizationController::createForDelegatedWebCheckout(coordinator, originatingURL, linkIconURLs);
}
#endif

void NetworkConnectionToWebProcess::paymentCoordinatorAddMessageReceiver(WebPaymentCoordinatorProxy&, IPC::ReceiverName, IPC::MessageReceiver&)
{
}

void NetworkConnectionToWebProcess::paymentCoordinatorRemoveMessageReceiver(WebPaymentCoordinatorProxy&, IPC::ReceiverName)
{
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
bool NetworkConnectionToWebProcess::paymentCoordinatorHostAppHasWebBrowserEntitlement(const WebPaymentCoordinatorProxy&)
{
    return NetworkProcess::singleton().parentProcessHasEntitlement("com.apple.developer.web-browser"_s);
}
#endif

#endif // ENABLE(APPLE_PAY_REMOTE_UI)

} // namespace WebKit

#endif // PLATFORM(IOS_FAMILY)
