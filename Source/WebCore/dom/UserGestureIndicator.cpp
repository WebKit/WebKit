/*
 * Copyright (C) 2010 Apple Inc. All rights reserved.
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
#include "UserGestureIndicator.h"

#include "CommonVM.h"
#include "DocumentPage.h"
#include "DocumentSettingsValues.h"
#include "EventLoop.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "FrameLoaderClient.h"
#include "JSDOMGlobalObject.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameLoaderClient.h"
#include "Logging.h"
#include "Microtasks.h"
#include "ResourceLoadObserver.h"
#include "RunJavaScriptParameters.h"
#include "SecurityOrigin.h"
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/Microtask.h>
#include <JavaScriptCore/MicrotaskQueueInlines.h>
#include <JavaScriptCore/ScriptProfilingScope.h>
#include <JavaScriptCore/VM.h>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(UserGestureIndicator);

static GestureScope s_currentScope { GestureScope::All };

NODELETE static UserGestureToken* currentToken(JSC::VM& vm)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
    SUPPRESS_MEMORY_UNSAFE_CAST return static_cast<UserGestureToken*>(vm.crossTaskToken());
}

static void setCurrentToken(JSC::VM& vm, RefPtr<UserGestureToken>&& token)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
    vm.setCrossTaskToken(WTF::move(token));
}

UserGestureToken::UserGestureToken(const UserGestureTokenData& data, Frame* documentFrame, Document* document)
    : m_data { data }
{
    if (!processingUserGesture())
        return;

    // User gesture is valid for the document that received the user gesture, all of its ancestors
    // as well as all same-origin documents on the page.
    if (document) {
        m_data.documentID = document->identifier();
        m_documentsImpactedByUserGesture.add(*document);
    }

    if (!documentFrame)
        return;

    m_data.frameID = documentFrame->frameID();

    for (Ref localAncestor : ancestorFrames<LocalFrame>(*documentFrame)) {
        if (RefPtr ancestorDocument = localAncestor->document())
            m_documentsImpactedByUserGesture.add(*ancestorDocument);
    }

    if (!document)
        return;

    Ref documentOrigin = document->securityOrigin();
    for (RefPtr frame = documentFrame->tree().top(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        RefPtr frameDocument = localFrame->document();
        if (!frameDocument)
            continue;
        Ref frameOrigin = frameDocument->securityOrigin();
        if (documentOrigin->isSameOriginDomain(frameOrigin))
            m_documentsImpactedByUserGesture.add(*frameDocument);
    }
}

UserGestureToken::~UserGestureToken()
{
    for (auto& observer : m_destructionObservers)
        observer(*this);

    for (Ref window : m_windowsWithForcedActivation)
        window->revokeForcedActivation(identifier());

    if (RefPtr frame = m_frameWithForcedActivationInOtherProcesses; frame && frame->page())
        frame->loader().client().didRevokeForcedUserActivation(identifier());
}

Ref<UserGestureToken> UserGestureToken::create(IsProcessingUserGesture isProcessingUserGesture, UserGestureType gestureType, Document* document, std::optional<WTF::UUID> authorizationToken, CanRequestDOMPaste canRequestDOMPaste, MonotonicTime startTime, DOMPasteAccessPolicy domPasteAccessPolicy, RemoveTransientActivation removeTransientActivation)
{
    UserGestureTokenData data { authorizationToken, startTime, isProcessingUserGesture, gestureType, canRequestDOMPaste, domPasteAccessPolicy, GestureScope::All, removeTransientActivation == RemoveTransientActivation::Yes, std::nullopt, std::nullopt };
    RefPtr documentFrame = document ? document->frame() : nullptr;
    return adoptRef(*new UserGestureToken(data, documentFrame.get(), document));
}

Ref<UserGestureToken> UserGestureToken::create(const UserGestureTokenData& data, LocalFrame& receivingFrame)
{
    RefPtr frame = [&] -> RefPtr<Frame> {
        if (!data.frameID)
            return nullptr;
        Ref top = receivingFrame.tree().top();
        if (top->frameID() == *data.frameID)
            return top;
        return top->tree().descendantByFrameID(*data.frameID);
    }();

    RefPtr document = [&] -> RefPtr<Document> {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return nullptr;
        RefPtr frameDocument = localFrame->document();
        if (!frameDocument || frameDocument->identifier() != data.documentID)
            return nullptr;
        return frameDocument;
    }();

    return adoptRef(*new UserGestureToken(data, frame.get(), document.get()));
}

void UserGestureToken::didGrantForcedActivation(LocalDOMWindow& window)
{
    m_windowsWithForcedActivation.add(window);
}

void UserGestureToken::didGrantForcedActivationInOtherProcesses(LocalFrame& frame)
{
    m_frameWithForcedActivationInOtherProcesses = frame;
}

static constexpr Seconds defaultMaxIntervalForUserGestureForwardingForFetch { 10_s };
static Seconds maxIntervalForUserGestureForwardingForFetch { defaultMaxIntervalForUserGestureForwardingForFetch };
const Seconds& UserGestureToken::maximumIntervalForUserGestureForwardingForFetch()
{
    return maxIntervalForUserGestureForwardingForFetch;
}

void UserGestureToken::setMaximumIntervalForUserGestureForwardingForFetchForTesting(std::optional<Seconds> value)
{
    maxIntervalForUserGestureForwardingForFetch = value.value_or(defaultMaxIntervalForUserGestureForwardingForFetch);
}

bool UserGestureToken::isValidForDocument(const Document& document) const
{
    return m_documentsImpactedByUserGesture.contains(document);
}

class UserGestureInitiatedMicrotaskDispatcher final : public WebCoreMicrotaskDispatcher {
    WTF_MAKE_COMPACT_TZONE_ALLOCATED(UserGestureInitiatedMicrotaskDispatcher);
public:

    UserGestureInitiatedMicrotaskDispatcher(EventLoopTaskGroup& group, Ref<UserGestureToken>&& userGestureToken, GestureScope scope)
        : WebCoreMicrotaskDispatcher(Type::WebCoreUserGestureIndicator, group)
        , m_userGestureToken(WTF::move(userGestureToken))
        , m_scope(scope)
    {
    }

    ~UserGestureInitiatedMicrotaskDispatcher() final = default;

    JSC::QueuedTask::Result run(JSC::QueuedTask& task) final
    {
        auto runnability = currentRunnability();
        if (runnability == JSC::QueuedTask::Result::Executed) {
            auto* globalObject = task.globalObject();
            UserGestureIndicator gestureIndicator(m_userGestureToken.ptr(), m_scope, UserGestureToken::ShouldPropagateToMicroTask::Yes);
            JSC::runMicrotaskWithDebugger(globalObject, globalObject->vm(), task);
        }
        return runnability;
    }

    NODELETE static Ref<UserGestureInitiatedMicrotaskDispatcher> create(EventLoopTaskGroup& group, Ref<UserGestureToken>&& userGestureToken, GestureScope scope)
    {
        return adoptRef(*new UserGestureInitiatedMicrotaskDispatcher(group, WTF::move(userGestureToken), scope));
    }

private:
    const Ref<UserGestureToken> m_userGestureToken;
    const GestureScope m_scope;
};

WTF_MAKE_COMPACT_TZONE_ALLOCATED_IMPL(UserGestureInitiatedMicrotaskDispatcher);

RefPtr<JSC::MicrotaskDispatcher> UserGestureToken::createMicrotaskDispatcher(JSC::VM&, JSC::JSGlobalObject* globalObject)
{
    auto* domGlobalObject = downcast<JSDOMGlobalObject>(globalObject);
    RefPtr context = domGlobalObject->scriptExecutionContext();
    if (!context) [[unlikely]]
        return nullptr;
    if (!context->settingsValues().userGesturePromisePropagationEnabled)
        return nullptr;
    return UserGestureInitiatedMicrotaskDispatcher::create(context->eventLoop(), Ref { *this }, s_currentScope);
}

UserGestureIndicator::UserGestureIndicator(const UserGestureTokenData& data, LocalFrame& receivingFrame)
    : UserGestureIndicator(UserGestureToken::create(data, receivingFrame), data.scope)
{
}

UserGestureIndicator::UserGestureIndicator(std::optional<IsProcessingUserGesture> isProcessingUserGesture, Document* document, UserGestureType gestureType, ProcessInteractionStyle processInteractionStyle, std::optional<WTF::UUID> authorizationToken, CanRequestDOMPaste canRequestDOMPaste, MonotonicTime startTime, DOMPasteAccessPolicy domPasteAccessPolicy, GestureScope gestureScope)
    : UserGestureIndicator(isProcessingUserGesture, document, gestureType, processInteractionStyle, authorizationToken, canRequestDOMPaste, startTime, domPasteAccessPolicy, gestureScope, RemoveTransientActivation::No)
{
}

UserGestureIndicator::UserGestureIndicator(std::optional<IsProcessingUserGesture> isProcessingUserGesture, Document* document, UserGestureType gestureType, ProcessInteractionStyle processInteractionStyle, RemoveTransientActivation removeTransientActivation)
    : UserGestureIndicator(isProcessingUserGesture, document, gestureType, processInteractionStyle, std::nullopt, CanRequestDOMPaste::Yes, MonotonicTime::now(), DOMPasteAccessPolicy::NotRequestedYet, GestureScope::All, removeTransientActivation)
{
}

UserGestureIndicator::UserGestureIndicator(IsProcessingUserGesture isProcessingUserGesture, Document* document, UserGestureType gestureType, ProcessInteractionStyle processInteractionStyle, std::optional<WTF::UUID> authorizationToken, ActivationNotification activationNotification)
    : UserGestureIndicator(isProcessingUserGesture, document, gestureType, processInteractionStyle, authorizationToken, CanRequestDOMPaste::Yes, MonotonicTime::now(), DOMPasteAccessPolicy::NotRequestedYet, GestureScope::All, RemoveTransientActivation::No, activationNotification)
{
}

UserGestureIndicator::UserGestureIndicator(std::optional<IsProcessingUserGesture> isProcessingUserGesture, Document* document, UserGestureType gestureType, ProcessInteractionStyle processInteractionStyle, std::optional<WTF::UUID> authorizationToken, CanRequestDOMPaste canRequestDOMPaste, MonotonicTime startTime, DOMPasteAccessPolicy domPasteAccessPolicy, GestureScope gestureScope, RemoveTransientActivation removeTransientActivation, ActivationNotification activationNotification)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    auto& vm = commonVM();
    m_previousToken = currentToken(vm);
    m_previousScope = s_currentScope;
    if (m_previousToken)
        m_previousShouldPropagateToMicroTask = m_previousToken->shouldPropagateToMicroTask() ? UserGestureToken::ShouldPropagateToMicroTask::Yes : UserGestureToken::ShouldPropagateToMicroTask::No;

    if (isProcessingUserGesture) {
        setCurrentToken(vm, UserGestureToken::create(isProcessingUserGesture.value(), gestureType, document, authorizationToken, canRequestDOMPaste, startTime, domPasteAccessPolicy, removeTransientActivation));
        s_currentScope = gestureScope;
    }

    if (isProcessingUserGesture && document && processingUserGesture()) {
        document->updateLastHandledUserGestureTimestamp(currentToken(vm)->startTime());
        if (processInteractionStyle == ProcessInteractionStyle::Immediate) {
            ResourceLoadObserver::singleton().logUserInteractionWithReducedTimeResolution(*document);
            if (RefPtr page = document->page())
                page->didObserveFirstPartyUserGesture();
        }

        if (RefPtr page = document->page()) {
            page->setUserDidInteractWithPage(true);
            page->setUserDidInteractWithPageExcludingForcedUserGestures(processInteractionStyle != ProcessInteractionStyle::Never);
        }
        if (RefPtr frame = document->frame(); frame && !frame->hasHadUserInteraction()) {
            bool hasRemoteAncestor = false;
            for (Ref ancestor : inclusiveAncestorFrames(*frame)) {
                if (RefPtr localAncestor = dynamicDowncast<LocalFrame>(ancestor.get())) {
                    localAncestor->setHasHadUserInteraction();
                    if (RefPtr ancestorDocument = localAncestor->document())
                        ancestorDocument->updateLastHandledUserGestureTimestamp(currentToken(vm)->startTime());
                } else
                    hasRemoteAncestor = true;
            }

            if (hasRemoteAncestor)
                frame->loader().client().didHandleFirstUserGesture(currentToken(vm)->startTime());
        }

        if (activationNotification == ActivationNotification::Immediate)
            notifyActivation(*document);
    }
}

// https://html.spec.whatwg.org/multipage/interaction.html#user-activation-processing-model
// When a user interaction causes firing of an activation triggering input event in a Document...
void UserGestureIndicator::notifyActivation(Document& document)
{
    RELEASE_ASSERT(isMainThread());

    // NOTE: Only activate the relevent DOMWindow when the gestureType is an ActivationTriggering one
    RefPtr token = currentToken(commonVM());
    if (!token || !token->processingUserGesture() || s_currentScope != GestureScope::All || token->gestureType() != UserGestureType::ActivationTriggering)
        return;

    if (RefPtr window = document.window())
        window->notifyActivated(*token);
}

UserGestureIndicator::UserGestureIndicator(RefPtr<UserGestureToken> token, UserGestureToken::GestureScope scope, UserGestureToken::ShouldPropagateToMicroTask shouldPropagateToMicroTask)
{
    // Silently ignore UserGestureIndicators on non main threads.
    if (!isMainThread())
        return;

    // It is only safe to use currentToken() on the main thread.
    auto& vm = commonVM();
    m_previousToken = currentToken(vm);
    m_previousScope = s_currentScope;
    if (m_previousToken)
        m_previousShouldPropagateToMicroTask = m_previousToken->shouldPropagateToMicroTask() ? UserGestureToken::ShouldPropagateToMicroTask::Yes : UserGestureToken::ShouldPropagateToMicroTask::No;

    if (token) {
        token->setShouldPropagateToMicroTask(shouldPropagateToMicroTask);
        setCurrentToken(vm, WTF::move(token));
        s_currentScope = scope;
    }
}

UserGestureIndicator::~UserGestureIndicator()
{
    if (!isMainThread())
        return;

    auto& vm = commonVM();
    if (RefPtr token = currentToken(vm); token && token != m_previousToken)
        token->resetDOMPasteAccess();

    if (m_previousToken)
        m_previousToken->setShouldPropagateToMicroTask(m_previousShouldPropagateToMicroTask);

    s_currentScope = m_previousScope;
    setCurrentToken(vm, WTF::move(m_previousToken));
}

RefPtr<UserGestureToken> UserGestureIndicator::currentUserGesture()
{
    if (!isMainThread())
        return nullptr;

    return currentToken(commonVM());
}

GestureScope UserGestureIndicator::currentScope()
{
    if (!isMainThread())
        return GestureScope::All;

    return s_currentScope;
}

bool UserGestureIndicator::processingUserGesture(const Document* document)
{
    if (!isMainThread())
        return false;

    RefPtr token = currentToken(commonVM());
    if (!token || !token->processingUserGesture() || s_currentScope != GestureScope::All)
        return false;

    return !document || token->isValidForDocument(*document);
}

bool UserGestureIndicator::processingUserGestureForMedia()
{
    if (!isMainThread())
        return false;

    RefPtr token = currentToken(commonVM());
    return token && token->processingUserGestureForMedia();
}

std::optional<WTF::UUID> UserGestureIndicator::authorizationToken() const
{
    if (!isMainThread())
        return std::nullopt;

    RefPtr token = currentToken(commonVM());
    return token ? token->authorizationToken() : std::nullopt;
}

}
