/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#if ENABLE(WEB_AUDIO)
#include "AudioWorkletMessagingProxy.h"

#include "AudioWorklet.h"
#include "AudioWorkletGlobalScope.h"
#include "AudioWorkletThread.h"
#include "BaseAudioContext.h"
#include "CacheStorageConnection.h"
#include "ContentSecurityPolicy.h"
#include "DocumentPage.h"
#include "DocumentSettingsValues.h"
#include "FileSystemStorageConnection.h"
#include "IDBConnectionProxy.h"
#include "LocalFrame.h"
#include "WebRTCProvider.h"
#include "WorkletParameters.h"
#include "WorkletPendingTasks.h"

namespace WebCore {

static WorkletParameters generateWorkletParameters(AudioWorklet& worklet, TransferredMessagePort&& globalScopePort)
{
    RefPtr document = worklet.document();
    auto jsRuntimeFlags = document->settings().javaScriptRuntimeFlags();
    RELEASE_ASSERT(document->sessionID());

    RefPtr audioContext = worklet.audioContext();

    return {
        document->url(),
        jsRuntimeFlags,
        audioContext ? audioContext->sampleRate() : 0.0f,
        audioContext ? audioContext->currentSampleFrame() : 0,
        worklet.identifier(),
        *document->sessionID(),
        document->settingsValues(),
        document->referrerPolicy(),
        audioContext ? !audioContext->isOfflineContext() : false,
        document->advancedPrivacyProtections(),
        document->noiseInjectionHashSalt(),
        document->agentClusterID(),
        document->crossOriginIsolated() ? CanBeCrossOriginIsolated::Yes : CanBeCrossOriginIsolated::No,
        protect(document->contentSecurityPolicy())->responseHeaders(),
        document->networkLoadPolicy(),
        WTF::move(globalScopePort),
        document->identifier()
    };
}

AudioWorkletMessagingProxy::AudioWorkletMessagingProxy(AudioWorklet& worklet)
    : m_worklet(worklet)
    , m_documentIdentifier(worklet.document()->identifier())
    , m_workletThread(AudioWorkletThread::create(*this, generateWorkletParameters(worklet, worklet.takeGlobalScopePort())))
{
    ASSERT(isMainThread());

    m_workletThread->start();
}

void AudioWorkletMessagingProxy::stopThread(StopThread option)
{
    ASSERT(isMainThread());
    if (m_wasAskedToTerminate)
        return;
    m_wasAskedToTerminate = true;
    // ~Worklet destroys this proxy while tearing down m_proxies. proxy() would
    // then call Ref::ptr() on that slot, and m_nodes is already gone.
    if (option == StopThread::ReleaseProcessors) {
        if (RefPtr worklet = m_worklet)
            worklet->releaseProcessors(*this);
    }
    m_workletThread->stop([protectedThis = Ref { *this }] {
        protectedThis->m_workletThread->clearProxies();
    });
}

AudioWorkletMessagingProxy::~AudioWorkletMessagingProxy()
{
    ASSERT(isMainThread());

    ASSERT(m_wasAskedToTerminate);
    stopThread(StopThread::ThreadOnly);
}

void AudioWorkletMessagingProxy::detachFromThread()
{
    ASSERT(isMainThread());
    m_workletThread->clearProxies();
}

bool AudioWorkletMessagingProxy::postTaskForModeToWorkletGlobalScope(ScriptExecutionContext::Task&& task, const String& mode)
{
    m_workletThread->runLoop().postTaskForMode(WTF::move(task), mode);
    return true;
}

RefPtr<CacheStorageConnection> AudioWorkletMessagingProxy::createCacheStorageConnection()
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

RefPtr<IDBClient::IDBConnectionProxy> AudioWorkletMessagingProxy::createIDBConnectionProxy()
{
    ASSERT_NOT_REACHED();
    return nullptr;
}

RefPtr<RTCDataChannelRemoteHandlerConnection> AudioWorkletMessagingProxy::createRTCDataChannelRemoteHandlerConnection()
{
    RELEASE_ASSERT(isMainThread());
    RefPtr worklet = m_worklet.get();
    if (!worklet)
        return nullptr;
    RefPtr document = worklet->document();
    if (!document || !document->page())
        return nullptr;
    return document->page()->webRTCProvider().createRTCDataChannelRemoteHandlerConnection();
}

ScriptExecutionContextIdentifier AudioWorkletMessagingProxy::loaderContextIdentifier() const
{
    return m_documentIdentifier;
}

void AudioWorkletMessagingProxy::postTaskToLoader(ScriptExecutionContext::Task&& task)
{
    ScriptExecutionContext::postTaskTo(m_documentIdentifier, WTF::move(task));
}

void AudioWorkletMessagingProxy::postTaskToAudioWorklet(Function<void(AudioWorklet&)>&& task)
{
    ScriptExecutionContext::postTaskTo(m_documentIdentifier, [protectedThis = Ref { *this }, task = WTF::move(task)](ScriptExecutionContext&) {
        if (RefPtr worklet = protectedThis->m_worklet)
            task(*worklet);
    });
}

RefPtr<FileSystemStorageConnection> AudioWorkletMessagingProxy::createFileSystemStorageConnection()
{
    return nullptr;
}

} // namespace WebCore

#endif // ENABLE(WEB_AUDIO)
