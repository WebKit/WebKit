/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#if ENABLE(WEB_AUTHN)

#include "DigitalCredentialsProtocols.h"
#include "ExceptionOr.h"
#include "JSDOMPromiseDeferredForward.h"
#include "UnvalidatedDigitalCredentialRequest.h"
#include <JavaScriptCore/JSCJSValue.h>
#include <optional>
#include <wtf/Noncopyable.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {
class AbortSignal;
class BasicCredential;
class CredentialRequestCoordinatorClient;
class DigitalCredentialsSession;
class Document;
class LocalFrame;
class Page;
struct DigitalCredentialsResponseData;
struct ExceptionData;

using CredentialPromise = DOMPromiseDeferred<IDLNullable<IDLInterface<BasicCredential>>>;

// https://w3c-fedid.github.io/digital-credentials/#credential-request-coordinator
// One per Page: at most one interaction is active across all of the page's frames.
class CredentialRequestCoordinator final : public RefCountedAndCanMakeWeakPtr<CredentialRequestCoordinator> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(CredentialRequestCoordinator, WEBCORE_EXPORT);
    WTF_MAKE_NONCOPYABLE(CredentialRequestCoordinator);

public:
    NODELETE static Ref<CredentialRequestCoordinator> create(Ref<CredentialRequestCoordinatorClient>&&, Page&);
    WEBCORE_EXPORT void prepareCredentialRequests(const Document&, CredentialPromise&&, Vector<UnvalidatedDigitalCredentialRequest>&&, RefPtr<AbortSignal>);
    WEBCORE_EXPORT void abortTheCredentialRequest(JSC::JSValue);
    ~CredentialRequestCoordinator();

    void sessionDidFinish(const DigitalCredentialsSession&);
    void dismissChooser();

    ExceptionOr<JSC::JSObject*> parseDigitalCredentialsResponseData(JSC::JSGlobalObject&, const String&) const;

private:
    void rejectTheCredentialRequestWith(Exception&&);
    void rejectTheCredentialRequestWith(JSC::JSValue);

    enum class InteractionState : uint8_t {
        Idle,
        Requesting,
        Aborting
    }; // enum class InteractionState

    NODELETE bool canTransitionTo(InteractionState) const;
    NODELETE InteractionState interactionState() const;
    NODELETE void setInteractionState(InteractionState);

    void initiateTheCredentialRequest(const Document&, Vector<std::optional<ValidatedDigitalCredentialRequest>>&&, Vector<UnvalidatedDigitalCredentialRequest>&&, RefPtr<AbortSignal>);
    void processCredentialChooserResponse(std::expected<DigitalCredentialsResponseData, ExceptionData>&& responseOrException, DigitalCredentialsSession&, RefPtr<AbortSignal>);

    explicit CredentialRequestCoordinator(Ref<CredentialRequestCoordinatorClient>&&, Page&);
    const Ref<CredentialRequestCoordinatorClient> m_client;
    InteractionState m_interactionState { InteractionState::Idle };
    RefPtr<DigitalCredentialsSession> m_activeSession;
    WeakPtr<Page> m_page;
};

} // namespace WebCore

#endif // ENABLE(WEB_AUTHN)
