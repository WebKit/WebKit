/*
 * Copyright (C) 2014, 2025 Igalia S.L.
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

#if USE(COORDINATED_GRAPHICS)
#include <WebCore/CoordinatedCompositionReason.h>
#include <WebCore/Damage.h>
#include <WebCore/DisplayUpdate.h>
#include <WebCore/FloatRect.h>
#include <WebCore/GLContext.h>
#include <WebCore/IntRect.h>
#include <WebCore/IntSize.h>
#include <WebCore/RunLoopObserver.h>
#include <atomic>
#include <optional>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/gpu/ganesh/GrContextThreadSafeProxy.h>
#include <skia/gpu/ganesh/GrDirectContext.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/Atomics.h>
#include <wtf/CheckedPtr.h>
#include <wtf/Noncopyable.h>
#include <wtf/OptionSet.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/CString.h>

class SkCanvas;

namespace WebCore {
class Page;
class TransformationMatrix;
}

namespace WTF {
enum class Critical : bool;
class PerformanceHintSession;
}

namespace WebKit {
class AcceleratedSurface;
enum class TargetContents : bool;
class CoordinatedSceneState;
class LayerTreeHost;
class WebPage;
struct RenderProcessInfo;

class ThreadedCompositor : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<ThreadedCompositor> {
    WTF_MAKE_TZONE_ALLOCATED(ThreadedCompositor);
    WTF_MAKE_NONCOPYABLE(ThreadedCompositor);
public:
    static Ref<ThreadedCompositor> create(WebPage&, LayerTreeHost&, CoordinatedSceneState&);
    virtual ~ThreadedCompositor();

    uint64_t surfaceID() const;
    int maxTextureSize() const { return m_maxTextureSize; }

    void backgroundColorDidChange();
    void frameRatesDidChange(const WebCore::Page&);
#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM) && (USE(GBM) || OS(ANDROID))
    void preferredBufferFormatsDidChange();
#endif
    void pendingTilesDidChange();
    void preRenderedTilesDidChange();

    void requestCompositionForRenderingUpdate(uint64_t);
    void requestComposition(WebCore::CompositionReason);
    RunLoop* runLoop();

    void invalidate();
    void suspend();
    void resume();

    bool isActive() const;

    std::optional<float> fps() const { return m_fpsCounter.fps.load(); };

    enum class DamagePropagationFlags : uint8_t {
        Unified = 1 << 0,
        UseForCompositing = 1 << 1
    };
    void setDamagePropagationSettings(std::optional<OptionSet<DamagePropagationFlags>>, unsigned rectangleThreshold);
#if ENABLE(DAMAGE_TESTING)
    void enableFrameDamageNotificationForTesting();
#endif

    void fillGLInformation(RenderProcessInfo&&, CompletionHandler<void(RenderProcessInfo&&)>&&);

    void releaseMemory(WTF::Critical);

    sk_sp<GrContextThreadSafeProxy> threadSafeGrContext() const { return m_threadSafeGrContext; }

private:
    ThreadedCompositor(WebPage&, LayerTreeHost&, CoordinatedSceneState&);

    void startRenderTimer();
    void stopRenderTimer();
    void updateRenderTimer();
    bool isOnlyRenderingUpdatePendingAndWaitingForTiles() const;

    void scheduleUpdateLocked();
    void renderLayerTree();
    TargetContents paintToCurrentGLContext(const OptionSet<WebCore::CompositionReason>&);
    void frameComplete();

    void didCompositeRunLoopObserverFired();

    void initializeFPSCounter();
    void updateFPSCounter();
    void updateFPSCounterGeometry();
    WebCore::FloatRect fpsCounterRect() const;
    void drawFPSCounter(SkCanvas&);
    bool drawsOverlay() const;
    WebCore::IntRect takeFPSCounterDamage();
    void recordFrameDamage(WebCore::Damage&&);
    bool damageUsedForCompositing() const;
    struct FrameIntervals {
        Seconds displayRefresh;
        Seconds renderingUpdate;

        friend bool operator==(const FrameIntervals&, const FrameIntervals&) = default;
    };
    static FrameIntervals frameIntervalsForPage(const WebCore::Page&);

    void reportFrameWork(MonotonicTime start, MonotonicTime end, Seconds heldBackByPreRenderedTiles, OptionSet<WebCore::CompositionReason>);

    const Ref<WorkQueue> m_workQueue;
    CheckedPtr<LayerTreeHost> m_layerTreeHost;
    RefPtr<AcceleratedSurface> m_surface;
    RefPtr<CoordinatedSceneState> m_sceneState;
    sk_sp<GrContextThreadSafeProxy> m_threadSafeGrContext;

    int m_maxTextureSize { 0 };
    std::atomic<unsigned> m_suspendedCount { 0 };
    std::atomic<uint64_t> m_lastCompositedRenderingUpdateID { 0 };
    WebCore::IntSize m_viewportSize;
    float m_deviceScaleFactor { 1 };
    FrameIntervals m_frameIntervals;

    enum class State {
        Idle,
        Scheduled,
        InProgress,
        ScheduledWhileInProgress,
        Invalidated
    };
    static ASCIILiteral stateToString(State);

    struct {
        mutable Lock lock;
        State state WTF_GUARDED_BY_LOCK(lock) { State::Idle };
        bool isRenderTimerActive WTF_GUARDED_BY_LOCK(lock) { false };
        MonotonicTime renderTimerActivationTime WTF_GUARDED_BY_LOCK(lock);
        bool isWaitingForTiles WTF_GUARDED_BY_LOCK(lock) { false };
        OptionSet<WebCore::CompositionReason> reasons WTF_GUARDED_BY_LOCK(lock);
        Vector<uint64_t, 2> renderingUpdates WTF_GUARDED_BY_LOCK(lock);
    } m_state;

    RunLoop::Timer m_renderTimer;

    struct {
        bool exposesFPS { false };
        bool drawsFPS { false };
        Seconds calculationInterval { 1_s };
        MonotonicTime lastCalculationTimestamp;
        unsigned frameCountSinceLastCalculation { 0 };
        int lastFPS { 0 };
        std::atomic<std::optional<float>> fps;

        // On-screen overlay state, only used when drawsFPS is set.
        int displayedFPS { -1 };
        ASCIICString fpsString;
        float backgroundWidth { 0 };
        float backgroundHeight { 0 };
        float textBaseline { 0 };
        WebCore::IntRect lastDrawnRect;
    } m_fpsCounter;

    struct {
        std::optional<OptionSet<DamagePropagationFlags>> flags;
        bool showAccumulatedDamageOverlay { false };
#if ENABLE(DAMAGE_TESTING)
        std::atomic<bool> shouldNotifyFrameDamageForTesting { false };
#endif
    } m_damage;

    const std::unique_ptr<WebCore::RunLoopObserver> m_didCompositeRunLoopObserver;

    // Only used in the compositor thread.
    struct {
        std::unique_ptr<WTF::PerformanceHintSession> session;
        Seconds displayRefreshInterval;
        Seconds renderingUpdateInterval;
        Seconds targetWorkDuration;
        MonotonicTime lastCompositorDrivenFrame;
        Seconds heldBackByPreRenderedTiles;
    } m_performanceHint;
};

} // namespace WebKit

#endif // USE(COORDINATED_GRAPHICS)

