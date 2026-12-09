/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#include <WebCore/GCPersistent.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <span>
#include <wtf/Function.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>
#include <wtf/WorkQueue.h>

namespace WebCore {

class BlobLoader;
class DeferredPromise;
class Exception;
class FormData;
class PendingStreamState;
class ScriptExecutionContext;
template<typename> class ExceptionOr;

class FormDataConsumer : public RefCountedAndCanMakeWeakPtr<FormDataConsumer> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(FormDataConsumer, WEBCORE_EXPORT);
public:
    enum class Mode : bool { Greedy, Pull };
    using Callback = Function<bool(ExceptionOr<std::span<const uint8_t>>)>;
    static Ref<FormDataConsumer> create(const FormData& formData, ScriptExecutionContext& context, Callback&& callback, Mode mode = Mode::Greedy) { return adoptRef(*new FormDataConsumer(formData, context, WTF::move(callback), mode)); }
    WEBCORE_EXPORT ~FormDataConsumer();

    void start() { read(); }
    void cancel();

    void resume(RefPtr<DeferredPromise>&&);
    bool hasPendingPull() const { return !!m_pendingPullPromise; }

    bool hasPendingActivity() const { return !!m_blobLoader || m_isReadingFile || !!m_pendingStreamState; }

private:
    FormDataConsumer(const FormData&, ScriptExecutionContext&, Callback&&, Mode);

    void consumeData(const Vector<uint8_t>&);
    void consumeFile(const String&);
    void consumeBlob(const URL&);
    void consumePendingStream(PendingStreamState&);
    void drainPendingStream();

    void consume(std::span<const uint8_t>);
    void read();
    void didFail(Exception&&);
    bool isCancelled() { return !m_context; }

    const Ref<FormData> m_formData;
    GCPersistent<ScriptExecutionContext> m_context;
    Callback m_callback;
    RefPtr<DeferredPromise> m_pendingPullPromise;

    size_t m_currentElementIndex { 0 };
    const Ref<WorkQueue> m_fileQueue;
    RefPtr<BlobLoader> m_blobLoader;
    RefPtr<PendingStreamState> m_pendingStreamState;
    bool m_isReadingFile { false };
    bool m_hasRequestedPendingStream { false };
    const Mode m_mode;
};

} // namespace WebCore
