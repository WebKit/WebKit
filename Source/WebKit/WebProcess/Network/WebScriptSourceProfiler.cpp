/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "WebScriptSourceProfiler.h"

#if ENABLE(SCRIPT_SOURCE_PROFILING)

#include "Logging.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkProcessConnection.h"
#include "ProfiledScriptSource.h"
#include "WebProcess.h"
#include <JavaScriptCore/SourceProfiler.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/Page.h>
#include <WebCore/ScriptExecutionContext.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/SIMDHelpers.h>
#include <wtf/WorkQueue.h>
#include <wtf/unicode/UTF8Conversion.h>

namespace WebKit {

class WebScriptSourceProfiler {
    WTF_MAKE_NONCOPYABLE(WebScriptSourceProfiler);
public:
    static WebScriptSourceProfiler& singleton()
    {
        static NeverDestroyed<WebScriptSourceProfiler> profiler;
        return profiler;
    }

    void profile(JSC::SourceProfiler::Type, JSC::JSGlobalObject*, const JSC::SourceCode&);
#if ENABLE(IPC_TESTING_API)
    void flushForTesting(CompletionHandler<void()>&&);
#endif

private:
    friend class NeverDestroyed<WebScriptSourceProfiler>;
    WebScriptSourceProfiler() = default;

    struct PendingScript {
        ScriptSourceType type;
        RefPtr<JSC::SourceProvider> provider;
        int startOffset { 0 };
        int endOffset { 0 };
        int wholeEndOffset { 0 };
        uint64_t originalSize { 0 };
        String source;
        String sourceURL;
        String pageURL;
        String frameURL;
    };

    void enqueue(PendingScript&&);
    void flush();
    static void send(Vector<PendingScript>&&, IPC::Connection&);

    static constexpr size_t flushBatchSize = 256;
    static constexpr size_t maximumPendingScripts = 4096;
    static constexpr size_t maximumPendingCharacters = 16 * 1024 * 1024;
    static constexpr Seconds flushDelay { 250_ms };

    const Ref<WorkQueue> m_queue { WorkQueue::create("com.apple.WebKit.ScriptSourceProfiler"_s, WorkQueue::QOS::Utility) };

    Lock m_lock;
    Vector<PendingScript> m_pendingScripts WTF_GUARDED_BY_LOCK(m_lock);
    size_t m_pendingCharacters WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    size_t m_droppedScripts WTF_GUARDED_BY_LOCK(m_lock) { 0 };
    bool m_flushScheduled WTF_GUARDED_BY_LOCK(m_lock) { false };
    bool m_immediateFlushScheduled WTF_GUARDED_BY_LOCK(m_lock) { false };
};

static ScriptSourceType scriptSourceType(JSC::SourceProfiler::Type type)
{
    switch (type) {
    case JSC::SourceProfiler::Type::Program:
        return ScriptSourceType::Program;
    case JSC::SourceProfiler::Type::Eval:
        return ScriptSourceType::Eval;
    case JSC::SourceProfiler::Type::Function:
        return ScriptSourceType::Function;
    case JSC::SourceProfiler::Type::Module:
        return ScriptSourceType::Module;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

static uint64_t scriptSourceUTF8Size(StringView text)
{
    if (text.is8Bit()) {
        auto characters = text.span8();
        auto lastASCII = SIMD::splat<uint8_t>(0x7F);
        auto vectorMatch = [&](auto input) ALWAYS_INLINE_LAMBDA {
            return SIMD::lessThan(lastASCII, input);
        };
        auto scalarMatch = [](auto character) ALWAYS_INLINE_LAMBDA {
            return character >= 0x80;
        };
        return characters.size() + SIMD::count(characters, vectorMatch, scalarMatch);
    }
    return WTF::Unicode::lengthUTF8AssumingWellFormed(text.span16());
}

void WebScriptSourceProfiler::profile(JSC::SourceProfiler::Type type, JSC::JSGlobalObject* globalObject, const JSC::SourceCode& sourceCode)
{
    auto* domGlobalObject = dynamicDowncast<WebCore::JSDOMGlobalObject>(globalObject);
    if (!domGlobalObject || !domGlobalObject->world().isNormal())
        return;

    RefPtr context = domGlobalObject->scriptExecutionContext();
    RefPtr provider = sourceCode.provider();
    if (!context || !provider || !sourceCode.length())
        return;

    // Nothing is profiled from private browsing. Ephemeral sessions never install the handler, but a
    // prewarmed process can be launched with it and only later be given an ephemeral session, so check
    // the session of each script.
    auto sessionID = context->sessionID();
    if (!sessionID || sessionID->isEphemeral())
        return;

    auto view = sourceCode.view();
    unsigned length = std::min(view.length(), maximumProfiledSourceLength());
    if (length < view.length() && U16_IS_LEAD(view[length - 1]))
        --length;

    PendingScript script {
        .type = scriptSourceType(type),
        .startOffset = sourceCode.startOffset(),
        .endOffset = sourceCode.startOffset() + static_cast<int>(length),
        .sourceURL = provider->sourceURL().left(maximumProfiledURLLength()).isolatedCopy(),
    };
    if (RefPtr document = dynamicDowncast<WebCore::Document>(context)) {
        if (RefPtr page = document->page()) {
            const URL& mainFrameURL = page->mainFrameURL();
            if (!mainFrameURL.isEmpty())
                script.pageURL = String { mainFrameURL.string() }.left(maximumProfiledURLLength()).isolatedCopy();
            RefPtr frame = document->frame();
            if (frame && !frame->isMainFrame() && !document->url().isEmpty() && document->url() != mainFrameURL)
                script.frameURL = String { document->url().string() }.left(maximumProfiledURLLength()).isolatedCopy();
        }
    }
    if (isMainRunLoop()) {
        script.wholeEndOffset = sourceCode.endOffset();
        script.provider = WTF::move(provider);
    } else {
        script.source = view.left(length).toString();
        script.originalSize = scriptSourceUTF8Size(view);
    }
    enqueue(WTF::move(script));
}

void WebScriptSourceProfiler::enqueue(PendingScript&& script)
{
    bool shouldScheduleFlush = false;
    bool shouldFlushNow = false;
    {
        Locker locker { m_lock };
        size_t characters = (script.endOffset - script.startOffset) + script.sourceURL.length() + script.pageURL.length() + script.frameURL.length();
        if (m_pendingScripts.size() >= maximumPendingScripts || m_pendingCharacters + characters > maximumPendingCharacters)
            ++m_droppedScripts;
        else {
            m_pendingCharacters += characters;
            m_pendingScripts.append(WTF::move(script));
        }

        if (!std::exchange(m_flushScheduled, true))
            shouldScheduleFlush = true;
        else if (m_pendingScripts.size() >= flushBatchSize && !std::exchange(m_immediateFlushScheduled, true))
            shouldFlushNow = true;
    }

    if (shouldScheduleFlush) {
        RunLoop::mainSingleton().dispatchAfter(flushDelay, [] {
            singleton().flush();
        });
    }
    if (shouldFlushNow) {
        callOnMainRunLoop([] {
            singleton().flush();
        });
    }
}

void WebScriptSourceProfiler::flush()
{
    ASSERT(isMainRunLoop());

    Vector<PendingScript> scripts;
    size_t droppedScripts = 0;
    {
        Locker locker { m_lock };
        m_flushScheduled = false;
        m_immediateFlushScheduled = false;
        scripts = std::exchange(m_pendingScripts, { });
        m_pendingCharacters = 0;
        droppedScripts = std::exchange(m_droppedScripts, 0);
    }
    if (droppedScripts)
        RELEASE_LOG(Process, "WebScriptSourceProfiler::flush: dropped %zu scripts because the queue was full", droppedScripts);
    if (scripts.isEmpty())
        return;

    auto sessionID = WebProcess::singleton().sessionIDIfExists();
    if (!sessionID || sessionID->isEphemeral()) {
        RELEASE_LOG_ERROR(Process, "WebScriptSourceProfiler::flush: dropped %zu scripts because the session is ephemeral or unknown", scripts.size());
        return;
    }

    RefPtr networkProcessConnection = WebProcess::singleton().existingNetworkProcessConnection();
    if (!networkProcessConnection)
        return;

    m_queue->dispatch([scripts = WTF::move(scripts), connection = Ref { networkProcessConnection->connection() }] mutable {
        send(WTF::move(scripts), connection);
    });
}

#if ENABLE(IPC_TESTING_API)
void WebScriptSourceProfiler::flushForTesting(CompletionHandler<void()>&& completionHandler)
{
    ASSERT(isMainRunLoop());

    flush();

    // Rely on m_queue being serial to run the below once everything has been flushed.
    m_queue->dispatch([completionHandler = WTF::move(completionHandler)] mutable {
        callOnMainRunLoop(WTF::move(completionHandler));
    });
}
#endif

void WebScriptSourceProfiler::send(Vector<PendingScript>&& scripts, IPC::Connection& connection)
{
    ASSERT(!isMainRunLoop());

    Vector<ProfiledScriptSource> sources;
    sources.reserveInitialCapacity(scripts.size());
    Vector<Ref<JSC::SourceProvider>> providersToRelease;
    for (auto& script : scripts) {
        String source = WTF::move(script.source);
        uint64_t originalSize = script.originalSize;
        if (RefPtr provider = WTF::move(script.provider)) {
            provider->withSourceConcurrently([&](StringView text) {
                if (script.startOffset >= 0 && script.startOffset <= script.endOffset && script.endOffset <= script.wholeEndOffset && static_cast<unsigned>(script.wholeEndOffset) <= text.length()) {
                    source = text.substring(script.startOffset, script.endOffset - script.startOffset).toString();
                    originalSize = scriptSourceUTF8Size(text.substring(script.startOffset, script.wholeEndOffset - script.startOffset));
                }
            });
            providersToRelease.append(provider.releaseNonNull());
        }
        if (source.isEmpty())
            continue;
        originalSize = std::max<uint64_t>(originalSize, source.length());
        sources.append({ script.type, WTF::move(script.sourceURL), WTF::move(source), originalSize, WTF::move(script.pageURL), WTF::move(script.frameURL) });
    }

    // Source providers made on the main thread can only be released there.
    if (!providersToRelease.isEmpty())
        callOnMainRunLoop([providersToRelease = WTF::move(providersToRelease)] { });

    if (sources.isEmpty() || !connection.isValid())
        return;

    Vector<ProfiledScriptSource> batch;
    size_t batchCharacters = 0;
    for (auto& source : sources) {
        size_t characters = source.sourceURL.length() + source.source.length() + source.pageURL.length() + source.frameURL.length();
        if (!batch.isEmpty() && (batch.size() == maximumProfiledScriptSourcesPerMessage || batchCharacters + characters > maximumProfiledScriptSourceCharactersPerMessage())) {
            connection.send(Messages::NetworkConnectionToWebProcess::ProfileScriptSources(std::exchange(batch, { })), 0);
            batchCharacters = 0;
        }
        batchCharacters += characters;
        batch.append(WTF::move(source));
    }
    connection.send(Messages::NetworkConnectionToWebProcess::ProfileScriptSources(WTF::move(batch)), 0);
}

static void profileScriptSource(JSC::SourceProfiler::Type type, const JSC::SourceProfiler::Payload* payload)
{
    WebScriptSourceProfiler::singleton().profile(type, payload->globalObject, *payload->sourceCode);
}

void installWebScriptSourceProfiler()
{
    JSC::SourceProfiler::setHandler(profileScriptSource);
}

#if ENABLE(IPC_TESTING_API)
void flushWebScriptSourceProfilerForTesting(CompletionHandler<void()>&& completionHandler)
{
    WebScriptSourceProfiler::singleton().flushForTesting(WTF::move(completionHandler));
}
#endif

} // namespace WebKit

#endif // ENABLE(SCRIPT_SOURCE_PROFILING)
