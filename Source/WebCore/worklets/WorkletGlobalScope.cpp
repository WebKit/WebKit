/*
 * Copyright (C) 2018-2020 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include "config.h"
#include "WorkletGlobalScope.h"

#include "ContentSecurityPolicy.h"
#include "DocumentPage.h"
#include "DocumentSettingsValues.h"
#include "FrameConsoleClient.h"
#include "InspectorInstrumentation.h"
#include "JSWorkletGlobalScope.h"
#include "LocalFrame.h"
#include "SecurityOriginPolicy.h"
#include "WorkerMessagePortChannelProvider.h"
#include "WorkerOrWorkletThread.h"
#include "WorkerScriptLoader.h"
#include "WorkletParameters.h"
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/StructureInlines.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {
using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WorkletGlobalScope);

static std::atomic<unsigned> gNumberOfWorkletGlobalScopes { 0 };

WorkletGlobalScope::WorkletGlobalScope(WorkerOrWorkletThread& thread, Ref<JSC::VM>&& vm, const WorkletParameters& parameters)
    : WorkerOrWorkletGlobalScope(WorkerThreadType::Worklet, parameters.sessionID, WTF::move(vm), parameters.referrerPolicy, &thread, parameters.noiseInjectionHashSalt, parameters.advancedPrivacyProtections)
    , m_topOrigin(SecurityOrigin::createOpaque())
    , m_url(parameters.windowURL)
    , m_jsRuntimeFlags(parameters.jsRuntimeFlags)
    , m_settingsValues(parameters.settingsValues.isolatedCopy())
    , m_agentClusterID(parameters.agentClusterID.isolatedCopy())
    , m_canBeCrossOriginIsolated(parameters.canBeCrossOriginIsolated)
    , m_networkLoadPolicy(parameters.networkLoadPolicy.isolatedCopy())
{
    ++gNumberOfWorkletGlobalScopes;

    setStorageBlockingPolicy(parameters.settingsValues.storageBlockingPolicy);
    setSecurityOriginPolicy(SecurityOriginPolicy::create(SecurityOrigin::create(this->url())));
    setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { this->url() }, *this));
}

WorkletGlobalScope::WorkletGlobalScope(Document& document, Ref<JSC::VM>&& vm, ScriptSourceCode&& code)
    : WorkerOrWorkletGlobalScope(WorkerThreadType::Worklet, *document.sessionID(), WTF::move(vm), document.referrerPolicy(), nullptr, document.noiseInjectionHashSalt(), document.advancedPrivacyProtections())
    , m_document(document)
    , m_topOrigin(SecurityOrigin::createOpaque())
    , m_url(code.url())
    , m_jsRuntimeFlags(document.settings().javaScriptRuntimeFlags())
    , m_code(WTF::move(code))
    , m_settingsValues(document.settingsValues().isolatedCopy())
    , m_agentClusterID(document.agentClusterID())
    , m_canBeCrossOriginIsolated(document.crossOriginIsolated() ? CanBeCrossOriginIsolated::Yes : CanBeCrossOriginIsolated::No)
    , m_networkLoadPolicy(document.networkLoadPolicy().isolatedCopy())
{
    ++gNumberOfWorkletGlobalScopes;

    ASSERT(document.page());

    setStorageBlockingPolicy(m_document->settings().storageBlockingPolicy());
    setSecurityOriginPolicy(SecurityOriginPolicy::create(SecurityOrigin::create(this->url())));
    setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { this->url() }, *this));
}

WorkletGlobalScope::~WorkletGlobalScope()
{
    ASSERT(!script());
    removeFromContextsMap();
    ASSERT(gNumberOfWorkletGlobalScopes);
    --gNumberOfWorkletGlobalScopes;
}

unsigned WorkletGlobalScope::numberOfWorkletGlobalScopes()
{
    return gNumberOfWorkletGlobalScopes;
}

void WorkletGlobalScope::prepareForDestruction()
{
    WorkerOrWorkletGlobalScope::prepareForDestruction();

    if (script()) {
        script()->vm().notifyNeedTermination();
        clearScript();
    }
}

String WorkletGlobalScope::userAgent(const URL& url) const
{
    if (!m_document)
        return emptyString();
    return protect(m_document)->userAgent(url);
}

void WorkletGlobalScope::evaluate()
{
    if (m_code)
        protect(script())->evaluate(*m_code);
}

// https://html.spec.whatwg.org/multipage/webappapis.html#parse-a-url
URL WorkletGlobalScope::parseURL(const String& url) const
{
    if (url.isNull())
        return URL();
    return URL(this->url(), url.impl());
}

void WorkletGlobalScope::logExceptionToConsole(const String& errorMessage, const String& sourceURL, int lineNumber, int columnNumber, RefPtr<ScriptCallStack>&& stack)
{
    if (settingsValues().logsPageMessagesToSystemConsoleEnabled) [[unlikely]] {
        if (stack) {
            Inspector::ConsoleMessage message { MessageSource::JS, MessageType::Log, MessageLevel::Error, errorMessage.impl(), *stack };
            FrameConsoleClient::logMessageToSystemConsole(message);
        } else {
            Inspector::ConsoleMessage message { MessageSource::JS, MessageType::Log, MessageLevel::Error, errorMessage.impl(), sourceURL.impl(), static_cast<unsigned>(lineNumber), static_cast<unsigned>(columnNumber) };
            FrameConsoleClient::logMessageToSystemConsole(message);
        }
    }

    if (!m_document || isJSExecutionForbidden())
        return;
    protect(m_document)->logExceptionToConsole(errorMessage, sourceURL, lineNumber, columnNumber, WTF::move(stack));
}

void WorkletGlobalScope::addConsoleMessage(std::unique_ptr<Inspector::ConsoleMessage>&& message)
{
    if (settingsValues().logsPageMessagesToSystemConsoleEnabled && message) [[unlikely]]
        FrameConsoleClient::logMessageToSystemConsole(*message);

    if (!m_document || isJSExecutionForbidden() || !message)
        return;
    protect(m_document)->addConsoleMessage(makeUnique<Inspector::ConsoleMessage>(message->source(), message->type(), message->level(), message->message(), 0));
}

void WorkletGlobalScope::addConsoleMessage(MessageSource source, MessageLevel level, const String& message, unsigned long requestIdentifier)
{
    if (!m_document || isJSExecutionForbidden())
        return;
    protect(m_document)->addConsoleMessage(source, level, message, requestIdentifier);
}

void WorkletGlobalScope::addMessage(MessageSource source, MessageLevel level, const String& messageText, const String& sourceURL, unsigned lineNumber, unsigned columnNumber, RefPtr<ScriptCallStack>&& callStack, JSC::JSGlobalObject*, unsigned long requestIdentifier)
{
    if (!m_document || isJSExecutionForbidden())
        return;
    protect(m_document)->addMessage(source, level, messageText, sourceURL, lineNumber, columnNumber, WTF::move(callStack), nullptr, requestIdentifier);
}

void WorkletGlobalScope::fetchAndInvokeScript(const URL& moduleURL, FetchRequestCredentials credentials, CompletionHandler<void(std::optional<Exception>&&)>&& completionHandler)
{
    ASSERT(isContextThread());
    protect(script())->loadAndEvaluateModule(moduleURL, credentials, WTF::move(completionHandler));
}

MessagePortChannelProvider& WorkletGlobalScope::messagePortChannelProvider()
{
    if (!m_messagePortChannelProvider)
        lazyInitialize(m_messagePortChannelProvider, WorkerMessagePortChannelProvider::create(*this));
    return *m_messagePortChannelProvider;
}

} // namespace WebCore
