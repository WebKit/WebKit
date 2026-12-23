/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if ENABLE(MEDIA_STREAM)

#include "CanvasBase.h"
#include "CanvasObserver.h"
#include "FrameRateMonitor.h"
#include "GCPersistent.h"
#include "GCWeak.h"
#include "MediaStreamTrack.h"
#include "Timer.h"
#include <wtf/CheckedRef.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/TypeCasts.h>
#include <wtf/WeakPtr.h>

#if USE(GSTREAMER)
#include "GRefPtrGStreamer.h"
#endif

namespace WebCore {

class Document;
class HTMLCanvasElement;

class CanvasCaptureMediaStreamTrack final : public MediaStreamTrack {
    WTF_MAKE_TZONE_ALLOCATED(CanvasCaptureMediaStreamTrack);
public:
    static Ref<CanvasCaptureMediaStreamTrack> create(Document&, HTMLCanvasElement&, std::optional<double>&& frameRequestRate);

    HTMLCanvasElement* canvas() const;
    NODELETE void requestFrame();

    RefPtr<VideoFrame> grabFrame();

    RefPtr<MediaStreamTrack> clone() final;

    template<typename Visitor> void visitAdditionalChildrenInGCThread(Visitor&);

private:
    class Source final : public RealtimeMediaSource, private CanvasObserver, private CanvasDisplayBufferObserver, public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<Source, WTF::DestructionThread::MainRunLoop>, public CanMakeThreadSafeCheckedPtr<Source> {
        WTF_MAKE_TZONE_ALLOCATED(Source);
        WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(Source);
    public:
        static Ref<Source> create(HTMLCanvasElement&, std::optional<double>&& frameRequestRate);
        
        void requestFrame() { m_shouldEmitFrame = true; }
        std::optional<double> frameRequestRate() const { return m_frameRequestRate; }
        RefPtr<VideoFrame> grabFrame();

        WTF_ABSTRACT_THREAD_SAFE_REF_COUNTED_AND_CAN_MAKE_WEAK_PTR_IMPL;

        // CanvasObserver.
        OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeThreadSafeCheckedPtr);

    private:
        Source(HTMLCanvasElement&, std::optional<double>&&);

        // CanvasObserver overrides.
        void canvasContentsWillChange(CanvasBase&, const FloatRect&) final;
        void canvasResized(CanvasBase&) final;
        void canvasDestroyed(CanvasBase&) final;
        void canvasDidDie();

        // CanvasDisplayBufferObserver overrides.
        void canvasDisplayBufferPrepared(CanvasBase&) final;

        // RealtimeMediaSource overrides.
        void startProducingData() final;
        void stopProducingData()  final;
        const RealtimeMediaSourceCapabilities& capabilities() final { return RealtimeMediaSourceCapabilities::emptyCapabilities(); }
        const RealtimeMediaSourceSettings& settings() final;
        void settingsDidChange(OptionSet<RealtimeMediaSourceSettings::Flag>) final;
        void scheduleCaptureCanvas();
        void captureCanvas();
        NODELETE void requestFrameTimerFired();
        CaptureDevice::DeviceType deviceType() const final { return CaptureDevice::DeviceType::Canvas; }
        double observedFrameRate() const final { return m_frameRateMonitor.observedFrameRate(); }

        bool m_shouldEmitFrame { true };
        std::optional<double> m_frameRequestRate;
        Timer m_requestFrameTimer;
        Timer m_captureCanvasTimer;
        FrameRateMonitor m_frameRateMonitor { [](auto) { } };
        std::optional<RealtimeMediaSourceSettings> m_currentSettings;
        GCWeak<HTMLCanvasElement, WeakPtrImplWithEventTargetData> m_canvas;
#if USE(GSTREAMER)
        GRefPtr<GstClock> m_clock;
#endif
    };

    CanvasCaptureMediaStreamTrack(Document&, HTMLCanvasElement&, Ref<Source>&&);
    CanvasCaptureMediaStreamTrack(Document&, HTMLCanvasElement&, Ref<MediaStreamTrackPrivate>&&);

    bool isCanvas() const final { return true; }

    void stop() final;

    void releaseCanvas();

    GCWeak<HTMLCanvasElement, WeakPtrImplWithEventTargetData> m_canvas;
    GCPersistent<HTMLCanvasElement> m_canvasUntilStopped;
    mutable Lock m_canvasLockForGC;
    GCWeak<HTMLCanvasElement, WeakPtrImplWithEventTargetData> m_canvasForGC WTF_GUARDED_BY_LOCK(m_canvasLockForGC);
};

}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::CanvasCaptureMediaStreamTrack)
static bool isType(const WebCore::MediaStreamTrack& track) { return track.isCanvas(); }
SPECIALIZE_TYPE_TRAITS_END()

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::CanvasCaptureMediaStreamTrack::Source)
static bool isType(const WebCore::RealtimeMediaSource& source) { return source.deviceType() == WebCore::CaptureDevice::DeviceType::Canvas; }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(MEDIA_STREAM)
