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
#include "WebTransportReceiveStream.h"

#include "JSDOMConvertDictionary.h"
#include "JSDOMPromiseDeferred.h"
#include "JSWebTransportReceiveStreamStats.h"
#include "ReadableByteStreamController.h"
#include "ScriptExecutionContextInlines.h"
#include "TaskSource.h"
#include "WebTransportReceiveStreamByteSource.h"
#include "WebTransportReceiveStreamSource.h"
#include "WebTransportReceiveStreamStats.h"
#include "WebTransportSession.h"
#include <JavaScriptCore/JSPromise.h>
#include <wtf/CompletionHandler.h>

namespace WebCore {

ExceptionOr<Ref<WebTransportReceiveStream>> WebTransportReceiveStream::create(WebTransportStreamIdentifier identifier, WebTransportSession& session, JSDOMGlobalObject& globalObject, Ref<WebTransportReceiveStreamByteSource>&& sourceMoveIn)
{
    const Ref source = WTF::move(sourceMoveIn);
    Ref stream = adoptRef(*new WebTransportReceiveStream(protect(globalObject.scriptExecutionContext()).get(), identifier, session));
    stream->suspendIfNeeded();

    ReadableByteStreamController::PullAlgorithm pullAlgorithm = [source](auto& globalObject, auto& controller) {
        auto [promise, deferred] = createPromiseAndWrapper(globalObject);
        source->pull(globalObject, controller, WTF::move(deferred));
        return promise;
    };

    ReadableByteStreamController::CancelAlgorithm cancelAlgorithm = [source](auto& globalObject, auto&, auto&& reason) {
        auto [promise, deferred] = createPromiseAndWrapper(globalObject);
        source->cancel(reason ? *reason : JSC::jsUndefined(), WTF::move(deferred));
        return promise;
    };

    stream->setupReadableByteStreamController(globalObject, WTF::move(pullAlgorithm), WTF::move(cancelAlgorithm), 0, ReadableStream::StartSynchronously::No);

    return stream;
}

WebTransportReceiveStream::WebTransportReceiveStream(ScriptExecutionContext* context, WebTransportStreamIdentifier identifier, WebTransportSession& session)
    : ReadableStream(context, { }, { }, ReadableStream::IsSourceReachableFromOpaqueRoot::Yes)
    , m_identifier(identifier)
    , m_session(session) { }

WebTransportReceiveStream::~WebTransportReceiveStream() = default;

void WebTransportReceiveStream::getStats(ScriptExecutionContext& context, Ref<DeferredPromise>&& promiseMoveIn)
{
    Ref promise = WTF::move(promiseMoveIn);
    RefPtr session = m_session.get();
    if (!session)
        return promise->reject(ExceptionCode::InvalidStateError);
    context.enqueueTaskWhenSettled(session->getReceiveStreamStats(m_identifier), WebCore::TaskSource::Networking, [promise = WTF::move(promise)] (auto&& stats) mutable {
        if (!stats)
            return promise->reject(ExceptionCode::InvalidStateError);
        promise->resolve<IDLDictionary<WebTransportReceiveStreamStats>>(*stats);
    });
}

}
