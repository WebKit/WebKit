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

#import "config.h"
#import "AudioVideoRendererAVFObjC.h"

#import "AudioMediaStreamTrackRenderer.h"
#import "CDMFairPlayStreaming.h"
#import "CDMInstanceFairPlayStreamingAVFObjC.h"
#import "CDMLogging.h"
#import "CDMSessionAVContentKeySession.h"
#import "EffectiveRateChangedListener.h"
#import "FormatDescriptionUtilities.h"
#import "GraphicsContext.h"
#import "LayoutRect.h"
#import "Logging.h"
#import "MediaPlayerPrivate.h"
#import "MediaSampleAVFObjC.h"
#import "MediaSessionManagerCocoa.h"
#import "NativeImage.h"
#import "PeriodicSharedTimer.h"
#import "PixelBufferConformerCV.h"
#import "PlatformDynamicRangeLimitCocoa.h"
#import "SharedTimebase.h"
#import "SpatialAudioExperienceHelper.h"
#import "TextTrackRepresentation.h"
#import "Timer.h"
#import "VideoFrameCV.h"
#import "VideoLayerManagerObjC.h"
#import "VideoMediaSampleRenderer.h"
#import "WebSampleBufferVideoRendering.h"
#import <wtf/Borrow.h>

#import <AVFoundation/AVFoundation.h>
#import <pal/avfoundation/MediaTimeAVFoundation.h>
#import <pal/spi/cocoa/AVFoundationSPI.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/BlockPtr.h>
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/SoftLinking.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/WorkQueue.h>
#import <wtf/cocoa/Entitlements.h>
#import <wtf/darwin/DispatchExtras.h>

#pragma mark - Soft Linking
#import "CoreVideoSoftLink.h"
#import "VideoToolboxSoftLink.h"
#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/cocoa/AVFoundationSoftLink.h>

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/AVSampleBufferRenderSynchronizerAdditions.mm>)
#import <WebKitAdditions/AVSampleBufferRenderSynchronizerAdditions.mm>
#else
NODELETE static void setSynchronizerScreenReserved(AVSampleBufferRenderSynchronizer *, bool) { }
#endif

@interface AVSampleBufferDisplayLayer (Staging_100128644)
@property (assign, nonatomic) BOOL preventsAutomaticBackgroundingDuringVideoPlayback;
@end

@interface AVSampleBufferDisplayLayer (WebCoreSampleBufferKeySession) <AVContentKeyRecipient>
@end

@interface AVSampleBufferAudioRenderer (WebCoreSampleBufferKeySession) <AVContentKeyRecipient>
@end

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AudioVideoRendererAVFObjC);

static PeriodicSharedTimer& sharedTimebaseTimer()
{
    static NeverDestroyed<PeriodicSharedTimer> timer { 100_ms };
    return timer.get();
}

Ref<AudioVideoRendererAVFObjC> AudioVideoRendererAVFObjC::create(const Logger& logger, uint64_t logIdentifier)
{
    return adoptRef(*new AudioVideoRendererAVFObjC(logger, logIdentifier, nullptr));
}

Ref<AudioVideoRendererAVFObjC> AudioVideoRendererAVFObjC::create(const Logger& logger, uint64_t logIdentifier, UniqueRef<SharedTimebase>&& sharedTimebase)
{
    return adoptRef(*new AudioVideoRendererAVFObjC(logger, logIdentifier, sharedTimebase.moveToUniquePtr()));
}

AudioVideoRendererAVFObjC::AudioVideoRendererAVFObjC(const Logger& originalLogger, uint64_t logSiteIdentifier, std::unique_ptr<SharedTimebase>&& sharedTimebase)
    : m_logger(originalLogger)
    , m_logIdentifier(logSiteIdentifier)
    , m_videoLayerManager(makeUniqueRef<VideoLayerManagerObjC>(originalLogger, logSiteIdentifier))
    , m_synchronizer(adoptNS([PAL::allocAVSampleBufferRenderSynchronizerInstance() init]))
    , m_listener(WebAVSampleBufferListener::create(*this))
    , m_startupTime(MonotonicTime::now())
    , m_sharedTimebase(WTF::move(sharedTimebase))
#if ENABLE(ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)
    , m_keyStatusesChangedObserver(Observer<void()>::create([weakThis = ThreadSafeWeakPtr { *this }] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        protectedThis->m_currentTrackIds.clear();
        protectedThis->tryToEnqueueBlockedSamples();
    }))
#endif
{
    // addPeriodicTimeObserverForInterval: throws an exception if you pass a non-numeric CMTime, so just use
    // an arbitrarily large time value of once an hour:
    __block ThreadSafeWeakPtr weakThis { *this };
    lazyInitialize(m_timeJumpedObserver, retainPtr([m_synchronizer addPeriodicTimeObserverForInterval:PAL::toCMTime(MediaTime::createWithDouble(3600)) queue:mainDispatchQueueSingleton() usingBlock:^(CMTime time) {
#if LOG_DISABLED
        UNUSED_PARAM(time);
#endif
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        auto clampedTime = CMTIME_IS_NUMERIC(time) ? clampTimeToLastSeekTime(PAL::toMediaTime(time)) : MediaTime::zeroTime();
        ALWAYS_LOG(LOGIDENTIFIER, "synchronizer fired: time clamped = ", clampedTime, ", seeking = ", m_isSynchronizerSeeking);

        m_isSynchronizerSeeking = false;
        maybeCompleteSeek();
    }]));
    stall();
}

AudioVideoRendererAVFObjC::~AudioVideoRendererAVFObjC()
{
    if (std::exchange(m_registeredWithSharedTimer, false))
        sharedTimebaseTimer().removeClient(*this);
    if (RefPtr rateChangeListener = std::exchange(m_effectiveRateChangedListener, { }))
        rateChangeListener->stop();
    cancelStartupGateObserver();
    cancelSeekingPromiseIfNeeded();
    cancelTimeReachedAction();
    cancelTimeObserver();
    cancelPerformTaskAtTimeObserverIfNeeded();
    if (m_timeJumpedObserver)
        [m_synchronizer removeTimeObserver:m_timeJumpedObserver.get()];
    if (m_videoFrameMetadataGatheringObserver)
        [m_synchronizer removeTimeObserver:m_videoFrameMetadataGatheringObserver.get()];

    destroyVideoTrack();
    destroyAudioRenderers();
    m_listener->invalidate();

#if ENABLE(LEGACY_ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)
    if (RefPtr session = m_session.get())
        session->removeRenderer(*this);
#endif
}

void AudioVideoRendererAVFObjC::shutdown()
{
    if (std::exchange(m_isShutdown, true))
        return;
    ALWAYS_LOG(LOGIDENTIFIER);

    cancelSeekingPromiseIfNeeded();
    cancelTimeReachedAction();

    for (auto& renderer : borrow(m_audioRenderers).values()) {
        removeRendererFromSynchronizerIfNeeded(renderer.get());
        m_listener->stopObservingAudioRenderer(renderer.get());
        [renderer stopRequestingMediaData];
    }
    m_audioRenderers.clear();
    m_audioTracksMap.clear();

    destroyVideoTrack();
}

void AudioVideoRendererAVFObjC::setPreferences(VideoRendererPreferences preferences)
{
    if (m_isShutdown)
        return;
    m_preferences = preferences;
    if (auto* videoRenderer = m_videoRenderer.get())
        videoRenderer->setPreferences(preferences);
}

void AudioVideoRendererAVFObjC::setHasProtectedVideoContent(bool protectedContent)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, "protectedContent: ", protectedContent);

    if (std::exchange(m_hasProtectedVideoContent, protectedContent) != protectedContent)
        updateDisplayLayerIfNeeded();
}

std::optional<TracksRendererManager::TrackIdentifier> AudioVideoRendererAVFObjC::addTrack(TrackType type)
{
    if (m_isShutdown)
        return { };
    auto identifier = TrackIdentifier::generate();
    m_trackTypes.add(identifier, type);
    ALWAYS_LOG(LOGIDENTIFIER, toString(identifier));

    switch (type) {
    case TrackType::Video:
        cancelVideoDataRequest();
        m_requestVideoPromise.reset();
        if (RefPtr videoRenderer = m_videoRenderer)
            videoRenderer->flush();
        m_enabledVideoTrackId = identifier;
        updateDisplayLayerIfNeeded();
        break;
    case TrackType::Audio:
        addAudioRenderer(identifier);
        break;
    default:
        return std::nullopt;
    }
    return identifier;
}

void AudioVideoRendererAVFObjC::removeTrack(TrackIdentifier trackId)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, toString(trackId));
    auto type = typeOf(trackId);
    if (!type)
        return;

    switch (*type) {
    case TrackType::Video:
        if (isEnabledVideoTrackId(trackId))
            destroyVideoTrack();
        break;
    case TrackType::Audio:
        removeAudioRenderer(trackId);
        break;
    default:
        ASSERT_NOT_REACHED();
        break;
    }

    m_trackTypes.remove(trackId);
}

void AudioVideoRendererAVFObjC::enqueueSample(TrackIdentifier trackId, Ref<MediaSample>&& sampleMoveIn, std::optional<MediaTime> minimumUpcomingTime)
{
    const Ref sample = WTF::move(sampleMoveIn);
    if (m_isShutdown)
        return;
    auto type = typeOf(trackId);
    if (!type)
        return;

#if ENABLE(ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)
    if (!canEnqueueSample(trackId, sample)) {
        DEBUG_LOG(LOGIDENTIFIER, "Can't enqueue sample: ", sample.get(), " for track: ", toString(trackId));
        m_blockedSamples.append({ trackId, sample });
        return;
    }
    attachContentKeyToSampleIfNeeded(sample);
#endif

    RetainPtr cmSampleBuffer = sample->platformSample().cmSampleBuffer();
    RetainPtr formatDescription = PAL::CMSampleBufferGetFormatDescription(cmSampleBuffer.get());
    ASSERT(formatDescription);
    if (!formatDescription) {
        ERROR_LOG(LOGIDENTIFIER, "Received sample with a null formatDescription. Bailing.");
        return;
    }
    auto mediaType = typeFromFormatDescription(formatDescription.get());

    switch (*type) {
    case TrackType::Video:
        ASSERT(mediaType == TrackType::Video);
        if (mediaType != TrackType::Video) {
            ERROR_LOG(LOGIDENTIFIER, "Expected sample of type: video got: '", mediaType, "'. Bailing.");
            return;
        }

        if (m_sizeChangedCallback) {
            FloatSize formatSize = presentationSizeFromFormatDescription(formatDescription.get());
            if (m_cachedSize != formatSize) {
                DEBUG_LOG(LOGIDENTIFIER, "size changed from: ", m_cachedSize.value_or(FloatSize()), " to: ", formatSize);
                if (!std::exchange(m_cachedSize, formatSize))
                    m_sizeChangedCallback(sample->presentationTime(), formatSize);
                else
                    sizeWillChangeAtTime(sample->presentationTime(), formatSize);
            }
        }

        ASSERT(m_videoRenderer);
        if (m_keyframeNeeded && !sample->isSync()) {
            ALWAYS_LOG(LOGIDENTIFIER, "Keyframe needed: but frame not keyframe");
            ASSERT_NOT_REACHED();
            return;
        }
        m_keyframeNeeded = false;
        if (RefPtr videoRenderer = m_videoRenderer; videoRenderer && isEnabledVideoTrackId(trackId)) {
            videoRenderer->enqueueSample(sample, minimumUpcomingTime);
            if (!m_hasEverSubmittedVideoSample) {
                m_hasEverSubmittedVideoSample = true;
                m_previousRendererConfiguration.isRenderingCompressedVideo = !isUsingDecompressionSession() && !isReceivingDecodedSamples();
            }
        }
        break;

    case TrackType::Audio:
        ASSERT(mediaType == TrackType::Audio);
        if (mediaType != TrackType::Audio) {
            ERROR_LOG(LOGIDENTIFIER, "Expected sample of type: audio got: '", mediaType, "'. Bailing.");
            return;
        }
        if (RetainPtr audioRenderer = audioRendererFor(trackId)) {
            [audioRenderer enqueueSampleBuffer:cmSampleBuffer.get()];
            if (!allRenderersHaveAvailableSamples() && !sample->isNonDisplaying())
                setHasAvailableAudioSample(trackId, true);
        }
        break;
    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

bool AudioVideoRendererAVFObjC::isReadyForMoreSamples(TrackIdentifier trackId)
{
    auto type = typeOf(trackId);
    if (!type)
        return false;

    switch (*type) {
    case TrackType::Video:
        return m_readyToRequestVideoData && isEnabledVideoTrackId(trackId) && protect(m_videoRenderer)->isReadyForMoreMediaData();
    case TrackType::Audio:
        if (RetainPtr audioRenderer = audioRendererFor(trackId))
            return audioTrackPropertiesFor(trackId).readyToRequestAudioData && [audioRenderer isReadyForMoreMediaData];
        return false;
    default:
        ASSERT_NOT_REACHED();
        return false;
    }
}

Ref<AudioVideoRenderer::RequestPromise> AudioVideoRendererAVFObjC::requestMediaDataWhenReady(TrackIdentifier trackId)
{
    if (m_isShutdown)
        return RequestPromise::createAndReject(PlatformMediaError::Shutdown);
    auto type = typeOf(trackId);
    if (!type)
        return RequestPromise::createAndReject(PlatformMediaError::LogicError);

    DEBUG_LOG(LOGIDENTIFIER, "trackId: ", toString(trackId), " isEnabledVideoTrackId: ", isEnabledVideoTrackId(trackId));

    switch (*type) {
    case TrackType::Video: {
        ASSERT(m_videoRenderer);
        if (!m_videoRenderer)
            break;
        cancelVideoDataRequest();
        m_requestVideoPromise.reset();
        if (isReadyForMoreSamples(trackId))
            return RequestPromise::createAndResolve(trackId);
        m_requestVideoPromise.emplace(PlatformMediaError::Cancelled);
        Ref promise = m_requestVideoPromise->promise();
        if (m_readyToRequestVideoData)
            requestVideoDataWhenReady(trackId);
        return promise;
    }
    case TrackType::Audio: {
        if (!audioRendererFor(trackId))
            break;
        auto& property = audioTrackPropertiesFor(trackId);
        property.requestPromise = nullptr;
        if (isReadyForMoreSamples(trackId))
            return RequestPromise::createAndResolve(trackId);
        property.requestPromise = makeUnique<RequestPromise::AutoRejectProducer>(PlatformMediaError::Cancelled);
        Ref promise = property.requestPromise->promise();
        if (property.readyToRequestAudioData)
            requestAudioDataWhenReady(trackId);
        return promise;
    }
    default:
        ASSERT_NOT_REACHED();
        break;
    }
    return RequestPromise::createAndReject(PlatformMediaError::LogicError);
}

void AudioVideoRendererAVFObjC::requestVideoDataWhenReady(TrackIdentifier trackId)
{
    ASSERT(m_requestVideoPromise);
    ASSERT(m_readyToRequestVideoData);
    ASSERT(!m_videoDataRequest->hasCallback());

    RefPtr videoRenderer = m_videoRenderer;
    if (!videoRenderer)
        return;

    videoRenderer->requestMediaDataWhenReady()->whenSettled(RunLoop::mainSingleton(), [trackId, weakThis = ThreadSafeWeakPtr { *this }](auto&& result) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        protectedThis->m_videoDataRequest->complete();
        if (!result)
            return;
        ASSERT(protectedThis->m_readyToRequestVideoData);
        ASSERT(protectedThis->m_requestVideoPromise);
        std::exchange(protectedThis->m_requestVideoPromise, std::nullopt)->resolve(trackId);
    })->track(m_videoDataRequest);
}

void AudioVideoRendererAVFObjC::cancelVideoDataRequest()
{
    if (m_videoDataRequest->hasCallback())
        m_videoDataRequest->disconnect();
    if (RefPtr videoRenderer = m_videoRenderer)
        videoRenderer->stopRequestingMediaData();
}

void AudioVideoRendererAVFObjC::clearReadyToRequestVideoData()
{
    m_readyToRequestVideoData = false;
    cancelVideoDataRequest();
}

void AudioVideoRendererAVFObjC::requestAudioDataWhenReady(TrackIdentifier trackId)
{
    RetainPtr audioRenderer = audioRendererFor(trackId);
    if (!audioRenderer)
        return;

    auto handler = makeBlockPtr([trackId, weakThis = ThreadSafeWeakPtr { *this }, weakAudioRenderer = WeakObjCPtr { audioRenderer.get() }] {
        [protect(weakAudioRenderer) stopRequestingMediaData];

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !protectedThis->audioRendererFor(trackId))
            return;

        auto& property = protectedThis->audioTrackPropertiesFor(trackId);
        if (!property.readyToRequestAudioData) {
            DEBUG_LOG_WITH_THIS(protectedThis, LOGIDENTIFIER_WITH_THIS(protectedThis), "Not ready to request audio data, deferring");
            return;
        }
        if (auto existingPromise = std::exchange(property.requestPromise, nullptr))
            existingPromise->resolve(trackId);
    });
    [audioRenderer requestMediaDataWhenReadyOnQueue:mainDispatchQueueSingleton() usingBlock:handler.get()];
}

void AudioVideoRendererAVFObjC::setReadyToRequestVideoData()
{
    if (m_videoSuspendedForVisibility)
        return;

    m_readyToRequestVideoData = true;
    if (!m_requestVideoPromise || m_videoDataRequest->hasCallback() || !m_enabledVideoTrackId)
        return;
    auto trackId = *m_enabledVideoTrackId;
    if (isReadyForMoreSamples(trackId))
        std::exchange(m_requestVideoPromise, std::nullopt)->resolve(trackId);
    else
        requestVideoDataWhenReady(trackId);
}

void AudioVideoRendererAVFObjC::setReadyToRequestAudioData(TrackIdentifier trackId)
{
    auto& property = audioTrackPropertiesFor(trackId);
    property.readyToRequestAudioData = true;
    if (!property.requestPromise)
        return;
    if (isReadyForMoreSamples(trackId))
        std::exchange(property.requestPromise, nullptr)->resolve(trackId);
    else
        requestAudioDataWhenReady(trackId);
}

void AudioVideoRendererAVFObjC::notifyTrackNeedsReenqueuing(TrackIdentifier trackId, Function<void(TrackIdentifier, const MediaTime&)>&& callback)
{
    if (m_isShutdown)
        return;
    auto type = typeOf(trackId);
    if (!type)
        return;

    switch (*type) {
    case TrackType::Video:
        break;
    case TrackType::Audio: {
        ASSERT(m_audioTracksMap.contains(trackId));
        Borrow audioTracksMap { m_audioTracksMap };
        if (auto it = audioTracksMap->find(trackId); it != audioTracksMap->end())
            it->value.callbackForReenqueuing = WTF::move(callback);
        break;
    }
    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

void AudioVideoRendererAVFObjC::flush()
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER);

    cancelSeekingPromiseIfNeeded();
    m_seekState = SeekCompleted;
    m_isSynchronizerSeeking = false;

    flushVideo();
    flushAudio();
    updateVideoSuspension();
}

void AudioVideoRendererAVFObjC::flushTrack(TrackIdentifier trackId)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, toString(trackId));

    auto type = typeOf(trackId);
    if (!type)
        return;

    switch (*type) {
    case TrackType::Video:
        if (isEnabledVideoTrackId(trackId))
            flushVideo();
        break;
    case TrackType::Audio:
        flushAudioTrack(trackId);
        break;
    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

void AudioVideoRendererAVFObjC::applicationWillResignActive()
{
    if (m_isShutdown)
        return;
    RefPtr videoRenderer = m_videoRenderer;
    if (!videoRenderer || !videoRenderer->isUsingDecompressionSession())
        return;

    if (!paused()) {
        ALWAYS_LOG(LOGIDENTIFIER, "Playing; not invalidating VideoMediaSampleRenderer Decompression Session");
        return;
    }

    videoRenderer->invalidateDecompressionSession();
    ALWAYS_LOG(LOGIDENTIFIER, "Paused; invalidating VideoMediaSampleRenderer Decompression Session");
}

void AudioVideoRendererAVFObjC::notifyWhenErrorOccurs(Function<void(PlatformMediaError)>&& callback)
{
    if (m_isShutdown) {
        callback(PlatformMediaError::Shutdown);
        return;
    }
    m_errorCallback = WTF::move(callback);
}

// Synchronizer interface
void AudioVideoRendererAVFObjC::play(std::optional<MonotonicTime> hostTime)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, "m_rate: ", m_rate, " seeking: ", seeking());
    setIsPlaying(true);
    if (!seeking())
        setSynchronizerRate(m_rate, hostTime);
}

void AudioVideoRendererAVFObjC::pause(std::optional<MonotonicTime> hostTime)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, "m_rate: ", m_rate);
    setIsPlaying(false);
    // Capture current time to prevent time going backwards after resume.
    // The AVSampleBufferRenderSynchronizer can briefly report earlier times
    // during playback resumption due to timing jitter.
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG MediaTime pauseTime = PAL::toMediaTime(PAL::CMTimebaseGetTime([m_synchronizer timebase]));
    if (pauseTime.isFinite() && pauseTime > m_lastSeekTime)
        setTimeFloor(pauseTime);
    setSynchronizerRate(0, hostTime);
}

bool AudioVideoRendererAVFObjC::paused() const
{
    return !m_isPlaying;
}

bool AudioVideoRendererAVFObjC::timeIsProgressing() const
{
    return m_isPlaying && synchronizerRate();
}

MediaTime AudioVideoRendererAVFObjC::currentTime() const
{
    ASSERT(isMainThread());
    if (seeking())
        return m_lastSeekTime;
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG MediaTime synchronizerTime = clampTimeToLastSeekTime(PAL::toMediaTime(PAL::CMTimebaseGetTime([m_synchronizer timebase])));
    if (synchronizerTime < MediaTime::zeroTime())
        return MediaTime::zeroTime();

    // Clamp to the stall cap. The synchronizer can overshoot the registered boundary during the
    // observer's dispatch latency; without the clamp the overshoot leaks into snapshots and the
    // observer's eventual setRate:0 time:cap visibly walks ct backward.
    Locker locker { m_publishLock };
    if (m_stallCap && synchronizerTime > *m_stallCap)
        return *m_stallCap;
    return synchronizerTime;
}

void AudioVideoRendererAVFObjC::setRate(double rate)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, "m_rate: ", rate);

    if (m_rate == rate)
        return;
    m_rate = rate;
    RetainPtr algorithm = MediaSessionManagerCocoa::audioTimePitchAlgorithmForMediaPlayerPitchCorrectionAlgorithm(m_pitchCorrectionAlgorithm.value_or(PitchCorrectionAlgorithm::BestAllAround), m_preservesPitch, m_rate).createNSString();
    applyOnAudioRenderers([&](auto* renderer) {
        setAudioTimePitchAlgorithm(renderer, algorithm.get());
    });

    if (shouldBePlaying()) {
        [m_synchronizer setRate:m_rate];
        m_lastSetSyncRate = m_rate;
    }
}

double AudioVideoRendererAVFObjC::effectiveRate() const
{
    if (m_startupGateObserver)
        return 0;
    // currentTime() floors the reported time to m_lastSeekTime while the timebase is in pre-roll
    // (negative at startup, below the seek target right after a seek). While floored the published
    // time isn't advancing, so report 0 to keep the snapshot self-consistent — otherwise the reader
    // would extrapolate ahead of a frozen currentTime and the next honest snapshot would land below
    // its high-water-mark.
    SUPPRESS_UNRETAINED_ARG MediaTime rawTime = PAL::toMediaTime(PAL::CMTimebaseGetTime([m_synchronizer timebase]));
    if (clampTimeToLastSeekTime(rawTime) != rawTime || rawTime < MediaTime::zeroTime())
        return 0;
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG return PAL::CMTimebaseGetEffectiveRate([m_synchronizer timebase]);
}

void AudioVideoRendererAVFObjC::updateSharedTimebase()
{
    ASSERT(isMainThread());
    if (!m_sharedTimebase)
        return;
    publishSnapshot(currentTime(), effectiveRate());
}

void AudioVideoRendererAVFObjC::publishSnapshot(MediaTime currentTime, double playbackRate)
{
    if (!m_sharedTimebase)
        return;
    Locker locker { m_publishLock };
    // Floor: never publish below the high-water-mark. Catches AVF retroactive anchor changes
    // that lower CMTimebaseGetTime after rate changes, and is reset downward at seek sites.
    if (m_publishedTimeFloor.isFinite() && currentTime < m_publishedTimeFloor)
        currentTime = m_publishedTimeFloor;
    // Ceiling: stall cap from the boundary observer, masking the synchronizer's overshoot
    // during dispatch latency until the observer parks the timebase.
    if (m_stallCap && currentTime > *m_stallCap) {
        currentTime = *m_stallCap;
        playbackRate = 0;
    }
    m_publishedTimeFloor = currentTime;
    m_sharedTimebase->storeSnapshot({
        .currentTime = currentTime,
        .playbackRate = playbackRate,
        .hostTime = MonotonicTime::now()
    });
}

void AudioVideoRendererAVFObjC::stall()
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, "playing: ", m_isPlaying, " rate: ", m_rate);
    setSynchronizerRate(0, { });
}

Ref<MediaTimePromise> AudioVideoRendererAVFObjC::notifyTimeReachedAndStall(const MediaTime& timeBoundary)
{
    if (m_isShutdown)
        return MediaTimePromise::createAndReject(PlatformMediaError::Shutdown);
    cancelTimeReachedAction();

    if (timeBoundary <= currentTime()) {
        ALWAYS_LOG(LOGIDENTIFIER, "boundary ", timeBoundary, " is behind currentTime ", currentTime(), "; stalling and resolving immediately");
        stall();
        return MediaTimePromise::createAndResolve(timeBoundary);
    }

    ASSERT(!m_stallProducer);
    m_stallProducer.emplace();
    Ref promise = m_stallProducer->promise();

    // Register the observer at a 1ms-aligned tick at-or-before the boundary so it fires reliably;
    // sample-unit values land between ticks and the observer never fires. The synchronizer is
    // still parked at, and the producer resolves with, the original boundary.
    auto roundedBoundary = timeBoundary.toTimeScale(1000, MediaTime::RoundingFlags::TowardNegativeInfinity);
    {
        Locker locker { m_publishLock };
        m_stallCap = timeBoundary;
    }
    RetainPtr<NSArray> times = @[[NSValue valueWithCMTime:PAL::toCMTime(roundedBoundary)]];

    auto logSiteIdentifier = LOGIDENTIFIER;
    DEBUG_LOG(logSiteIdentifier, timeBoundary);
    UNUSED_PARAM(logSiteIdentifier);

    m_currentTimeObserver = [m_synchronizer addBoundaryTimeObserverForTimes:times.get() queue:mainDispatchQueueSingleton() usingBlock:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, timeBoundary, logSiteIdentifier]() mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        MediaTime now = protectedThis->currentTime();
        ALWAYS_LOG_WITH_THIS(protectedThis, logSiteIdentifier, "boundary time observer called, now: ", now);

        // Experimentation shows that between the time the boundary time observer is called, the time have progressed by a few milliseconds. Re-adjust time. This seek doesn't require re-enqueuing/flushing.
        [protectedThis->m_synchronizer setRate:0 time:PAL::toCMTime(timeBoundary)];
        protectedThis->m_lastSetSyncRate = 0;

        protectedThis->updateSharedTimebase();
        if (auto producer = std::exchange(protectedThis->m_stallProducer, std::nullopt))
            producer->resolve(timeBoundary);
    }).get()];
    return promise;
}

void AudioVideoRendererAVFObjC::cancelTimeReachedAction()
{
    {
        Locker locker { m_publishLock };
        m_stallCap.reset();
    }
    if (auto producer = std::exchange(m_stallProducer, std::nullopt))
        producer->reject(PlatformMediaError::Cancelled);
    if (RetainPtr observer = std::exchange(m_currentTimeObserver, nullptr))
        [m_synchronizer removeTimeObserver:observer.get()];
}

void AudioVideoRendererAVFObjC::performTaskAtTime(const MediaTime& time, Function<void(const MediaTime&)>&& task)
{
    if (m_isShutdown)
        return;
    cancelPerformTaskAtTimeObserverIfNeeded();

    RetainPtr<NSArray> times = @[[NSValue valueWithCMTime:PAL::toCMTime(time)]];

    auto logSiteIdentifier = LOGIDENTIFIER;
    DEBUG_LOG(logSiteIdentifier, time);
    UNUSED_PARAM(logSiteIdentifier);

    m_performTaskObserver = [m_synchronizer addBoundaryTimeObserverForTimes:times.get() queue:mainDispatchQueueSingleton() usingBlock:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, task = WTF::move(task), logSiteIdentifier]() mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        MediaTime now = protectedThis->currentTime();
        ALWAYS_LOG_WITH_THIS(protectedThis, logSiteIdentifier, "boundary time observer called, now: ", now);

        protectedThis->updateSharedTimebase();
        task(now);

        protectedThis->cancelPerformTaskAtTimeObserverIfNeeded();
    }).get()];
}

void AudioVideoRendererAVFObjC::setTimeObserver(Seconds interval, Function<void(const MediaTime&)>&& callback)
{
    if (m_isShutdown)
        return;
    cancelTimeObserver();

    if (!callback)
        return;

    m_timeChangedObserver = [m_synchronizer addPeriodicTimeObserverForInterval:PAL::toCMTime(MediaTime::createWithSeconds(interval)) queue:mainDispatchQueueSingleton() usingBlock:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, callback = WTF::move(callback)](CMTime time) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;
        auto clampedTime = CMTIME_IS_NUMERIC(time) ? protectedThis->clampTimeToLastSeekTime(PAL::toMediaTime(time)) : MediaTime::zeroTime();
        protectedThis->updateSharedTimebase();
        callback(clampedTime);
    }).get()];
}

void AudioVideoRendererAVFObjC::cancelTimeObserver()
{
    if (RetainPtr observer = std::exchange(m_timeChangedObserver, { }))
        [m_synchronizer removeTimeObserver:observer.get()];
}

void AudioVideoRendererAVFObjC::cancelPerformTaskAtTimeObserverIfNeeded()
{
    if (RetainPtr taskObserver = std::exchange(m_performTaskObserver, { }))
        [m_synchronizer removeTimeObserver:taskObserver.get()];
}

Ref<MediaTimePromise> AudioVideoRendererAVFObjC::prepareToSeek(const MediaTime& seekTime)
{
    if (m_isShutdown)
        return MediaTimePromise::createAndReject(PlatformMediaError::Shutdown);
    ALWAYS_LOG(LOGIDENTIFIER, "state: ", toString(m_seekState));

    cancelSeekingPromiseIfNeeded();
    m_seekState = Seeking;

    MediaTime synchronizerTime = PAL::toMediaTime([m_synchronizer currentTime]);

    bool isSynchronizerSeeking = m_isSynchronizerSeeking || std::abs((synchronizerTime - seekTime).toMicroseconds()) > 1000;

    if (!isSynchronizerSeeking && allRenderersHaveAvailableSamples()) {
        // In cases where the destination seek time matches too closely the synchronizer's existing time
        // no time jumped notification will be issued. In this case, just notify the MediaPlayer that
        // the seek completed successfully.
        setTimeFloor(seekTime);
        m_seekState = SeekCompleted;

        auto shouldBePlaying = this->shouldBePlaying();
        ALWAYS_LOG(LOGIDENTIFIER, "Synchroniser doesn't require seeking current: ", synchronizerTime, " seeking: ", seekTime, ", shouldBePlaying: ", shouldBePlaying);

        if (shouldBePlaying)
            setSynchronizerRate(m_rate, { });
        else
            updateSharedTimebase();

        return MediaTimePromise::createAndResolve(seekTime);
    }

    setHasAvailableVideoFrame(false);
    clearReadyToRequestVideoData();
    for (auto& properties : m_audioTracksMap.values()) {
        properties.hasAudibleSample = false;
        properties.readyToRequestAudioData = false;
    }
    removeBlockedSamples();

    setTimeFloor(seekTime);
    m_isSynchronizerSeeking = isSynchronizerSeeking;
    [m_synchronizer setRate:0 time:PAL::toCMTime(seekTime)];
    m_lastSetSyncRate = 0;
    updateSharedTimebase();
    return MediaTimePromise::createAndResolve(MediaTime::indefiniteTime());
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::finishSeek(const MediaTime& seekTime)
{
    if (m_isShutdown)
        return GenericPromise::createAndReject();
    ALWAYS_LOG(LOGIDENTIFIER, seekTime, "state: ", toString(m_seekState), " m_isSynchronizerSeeking: ", m_isSynchronizerSeeking, " hasAvailableVideoFrame: ", m_videoRenderer && allRenderersHaveAvailableSamples());

    if (m_seekState != Seeking)
        return GenericPromise::createAndReject();

    m_seekPromise.emplace();
    Ref promise = m_seekPromise->promise();
    maybeCompleteSeek();
    return promise;
}

void AudioVideoRendererAVFObjC::notifyEffectiveRateChanged(Function<void(double)>&& callback)
{
    if (m_isShutdown)
        return;
    m_effectiveRateChangedCallback = WTF::move(callback);
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG m_effectiveRateChangedListener = EffectiveRateChangedListener::create([weakThis = ThreadSafeWeakPtr { *this }](double rate) mutable {
        // On rate->0, publish synchronously on the listener thread before the main-thread hop.
        // The main-thread updateSharedTimebase that handleEffectiveRateChanged would do is too
        // late: the reader keeps extrapolating off the prior (rate=1) snapshot in the interim.
        // Rate->non-zero is left to the main-thread path, which applies clampTimeToLastSeekTime
        // and the startup gate.
        if (RefPtr protectedThis = weakThis.get(); !rate && protectedThis && protectedThis->m_sharedTimebase) {
            SUPPRESS_UNRETAINED_ARG MediaTime time = std::max(MediaTime::zeroTime(), PAL::toMediaTime(PAL::CMTimebaseGetTime([protectedThis->m_synchronizer timebase])));
            protectedThis->publishSnapshot(time, 0);
        }
        callOnMainThread([weakThis, rate] {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->handleEffectiveRateChanged(rate);
        });
    }, [m_synchronizer timebase]);
}

void AudioVideoRendererAVFObjC::handleEffectiveRateChanged(double rate)
{
    ASSERT(isMainThread());

    // -> 0, or non-zero -> non-zero (already moving): forward immediately.
    // The 0 -> non-zero edge is the only one that lies, so it's gated below.
    if (!rate || m_lastForwardedEffectiveRate) {
        cancelStartupGateObserver();
        m_lastForwardedEffectiveRate = rate;
        updateSharedTimebase();
        if (m_effectiveRateChangedCallback)
            m_effectiveRateChangedCallback(rate);
        return;
    }

    // 0 -> non-zero with a gate already pending: leave it.
    if (m_startupGateObserver)
        return;

    // 0 -> non-zero. Hold the rate change until the timebase is actually live — i.e. until the
    // synchronizer time is valid (>= 0 and not below the last seek target), matching effectiveRate()'s
    // guard. Releasing merely because the timebase value changed forwards while the time is still in
    // pre-roll, publishing a rate-0 (frozen) snapshot that nothing subsequently advances past.
    m_startupGateObserver = [m_synchronizer addPeriodicTimeObserverForInterval:PAL::CMTimeMake(1, 100) queue:mainDispatchQueueSingleton() usingBlock:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }](CMTime) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !protectedThis->m_startupGateObserver)
            return;
        SUPPRESS_UNRETAINED_ARG MediaTime now = PAL::toMediaTime(PAL::CMTimebaseGetTime([protectedThis->m_synchronizer timebase]));
        if (now >= MediaTime::zeroTime() && protectedThis->clampTimeToLastSeekTime(now) == now)
            protectedThis->releaseStartupGateAndForwardRate();
    }).get()];
}

void AudioVideoRendererAVFObjC::releaseStartupGateAndForwardRate()
{
    ASSERT(isMainThread());
    cancelStartupGateObserver();
    SUPPRESS_UNRETAINED_ARG double liveRate = PAL::CMTimebaseGetEffectiveRate([m_synchronizer timebase]);
    m_lastForwardedEffectiveRate = liveRate;
    // The gate just lifted: effectiveRate() now returns the live rate; publish before notifying.
    updateSharedTimebase();
    if (m_effectiveRateChangedCallback)
        m_effectiveRateChangedCallback(liveRate);
}

void AudioVideoRendererAVFObjC::cancelStartupGateObserver()
{
    if (RetainPtr observer = std::exchange(m_startupGateObserver, nullptr))
        [m_synchronizer removeTimeObserver:observer.get()];
}

void AudioVideoRendererAVFObjC::setVolume(float volume)
{
    if (m_isShutdown)
        return;
    m_volume = volume;
    applyOnAudioRenderers([&](auto* renderer) {
        [renderer setVolume:volume];
    });
}

void AudioVideoRendererAVFObjC::setMuted(bool muted)
{
    if (m_isShutdown)
        return;
    m_muted = muted;
    applyOnAudioRenderers([&](auto* renderer) {
        [renderer setMuted:muted];
    });
}

void AudioVideoRendererAVFObjC::setPreservesPitchAndCorrectionAlgorithm(bool preservesPitch, std::optional<PitchCorrectionAlgorithm> pitchCorrectionAlgorithm)
{
    if (m_isShutdown)
        return;
    m_preservesPitch = preservesPitch;
    m_pitchCorrectionAlgorithm = pitchCorrectionAlgorithm;
    RetainPtr algorithm = MediaSessionManagerCocoa::audioTimePitchAlgorithmForMediaPlayerPitchCorrectionAlgorithm(pitchCorrectionAlgorithm.value_or(PitchCorrectionAlgorithm::BestAllAround), preservesPitch, m_rate).createNSString();
    applyOnAudioRenderers([&](auto* renderer) {
        setAudioTimePitchAlgorithm(renderer, algorithm.get());
    });
}

void AudioVideoRendererAVFObjC::setAudioTimePitchAlgorithm(AVSampleBufferAudioRenderer *audioRenderer, NSString *algorithm) const
{
    [audioRenderer setAudioTimePitchAlgorithm:algorithm];
}

#if HAVE(AUDIO_OUTPUT_DEVICE_UNIQUE_ID)
void AudioVideoRendererAVFObjC::setOutputDeviceId(const String& outputDeviceId)
{
    if (m_isShutdown)
        return;
    m_audioOutputDeviceId = outputDeviceId;
    if (!outputDeviceId)
        return;
    applyOnAudioRenderers([&](auto* renderer) {
        setOutputDeviceIdOnRenderer(renderer);
    });
}

void AudioVideoRendererAVFObjC::setOutputDeviceIdOnRenderer(AVSampleBufferAudioRenderer *renderer)
{
    if (m_audioOutputDeviceId.isEmpty() || m_audioOutputDeviceId == AudioMediaStreamTrackRenderer::defaultDeviceID()) {
        // FIXME(rdar://155986053): Remove the @try/@catch when this exception is resolved.
        @try {
            [renderer setAudioOutputDeviceUniqueID:nil];
        } @catch(NSException *exception) {
            ERROR_LOG(LOGIDENTIFIER, "-[AVSampleBufferAudioRenderer setAudioOutputDeviceUniqueID:] threw an exception: ", exception.name, ", reason : ", exception.reason);
        }
    } else
        [renderer setAudioOutputDeviceUniqueID:m_audioOutputDeviceId.createNSString().get()];
}
#endif

void AudioVideoRendererAVFObjC::setIsVisible(bool visible)
{
    if (m_isShutdown)
        return;
    if (m_visible == visible)
        return;
    m_visible = visible;
#if HAVE(SPATIAL_TRACKING_LABEL)
    updateSpatialTrackingLabel();
#endif
    updateVideoSuspension();
}

void AudioVideoRendererAVFObjC::setIsPlaying(bool isPlaying)
{
    if (m_isPlaying == isPlaying)
        return;

    m_isPlaying = isPlaying;
    updateVideoSuspension();
}

bool AudioVideoRendererAVFObjC::shouldSuspendVideo() const
{
    if (m_visible || m_isPlaying)
        return false;

    // A seek can't complete until the frame at its destination is decoded, and a paused element
    // must still be able to provide an image of its current frame, so wait for that frame first.
    return !seeking() && m_hasAvailableVideoFrame;
}

void AudioVideoRendererAVFObjC::updateVideoSuspension()
{
    if (!shouldSuspendVideo()) {
        resumeVideoForVisibility();
        return;
    }

    if (m_videoSuspendedForVisibility || m_videoSuspensionPending)
        return;

    m_videoSuspensionPending = true;
    callOnMainThread([weakThis = ThreadSafeWeakPtr { *this }] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;
        if (!protectedThis->m_videoSuspensionPending)
            return;
        protectedThis->suspendVideoForVisibility();
    });
}

void AudioVideoRendererAVFObjC::suspendVideoForVisibility()
{
    if (m_isShutdown)
        return;

    if (m_videoSuspendedForVisibility)
        return;
    m_videoSuspendedForVisibility = true;
    m_videoSuspensionPending = false;

    ALWAYS_LOG(LOGIDENTIFIER);
    setDisplayLayerHidden(true);

    // Flushing the video renderer discards the current frame along with the queued ones, so keep it.
    m_videoFrameWhileSuspended = currentVideoFrame();

    clearReadyToRequestVideoData();
    if (m_hasEverSubmittedVideoSample)
        m_videoSamplesDroppedWhileSuspended = true;
    if (RefPtr videoRenderer = m_videoRenderer)
        videoRenderer->flush();
}

void AudioVideoRendererAVFObjC::resumeVideoForVisibility()
{
    if (m_isShutdown)
        return;

    if (!m_videoSuspendedForVisibility)
        return;
    m_videoSuspendedForVisibility = false;
    m_videoSuspensionPending = false;

    ALWAYS_LOG(LOGIDENTIFIER);
    setDisplayLayerHidden(false);
    m_videoFrameWhileSuspended = nullptr;

    // A seek re-enqueues from its destination, and requests video data when it does.
    if (seeking())
        return;

    if (!m_videoSamplesDroppedWhileSuspended) {
        setReadyToRequestVideoData();
        return;
    }
    m_videoSamplesDroppedWhileSuspended = false;

    notifyRequiresFlushToResume();
}

void AudioVideoRendererAVFObjC::setDisplayLayerHidden(bool hidden)
{
    if (!m_sampleBufferDisplayLayer)
        return;

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [m_sampleBufferDisplayLayer setHidden:hidden];
    [CATransaction commit];
}

void AudioVideoRendererAVFObjC::setPresentationSize(const IntSize& newSize)
{
    if (m_isShutdown)
        return;
    m_presentationSize = newSize;
}

void AudioVideoRendererAVFObjC::setShouldMaintainAspectRatio(bool shouldMaintainAspectRatio)
{
    if (m_isShutdown)
        return;
    if (m_shouldMaintainAspectRatio == shouldMaintainAspectRatio)
        return;

    m_shouldMaintainAspectRatio = shouldMaintainAspectRatio;
    if (!m_sampleBufferDisplayLayer)
        return;

    [CATransaction begin];
    [CATransaction setAnimationDuration:0];
    [CATransaction setDisableActions:YES];

    // False positive see webkit.org/b/298035
    SUPPRESS_UNRETAINED_ARG [m_sampleBufferDisplayLayer setVideoGravity: (m_shouldMaintainAspectRatio ? AVLayerVideoGravityResizeAspect : AVLayerVideoGravityResize)];

    [CATransaction commit];
}

void AudioVideoRendererAVFObjC::renderingCanBeAcceleratedChanged(bool isAccelerated)
{
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, isAccelerated);
    m_renderingCanBeAccelerated = isAccelerated;
    updateDisplayLayerIfNeeded();
}

void AudioVideoRendererAVFObjC::contentBoxRectChanged(const LayoutRect& newRect)
{
    if (m_isShutdown)
        return;
    if (!layerOrVideoRenderer() && !newRect.isEmpty())
        updateDisplayLayerIfNeeded();
}

void AudioVideoRendererAVFObjC::notifyFirstFrameAvailable(Function<void()>&& callback)
{
    if (m_isShutdown)
        return;
    m_firstFrameAvailableCallback = WTF::move(callback);
}

void AudioVideoRendererAVFObjC::notifyWhenHasAvailableVideoFrame(Function<void(const MediaTime&, double)>&& callback)
{
    if (m_isShutdown)
        return;
    m_hasAvailableVideoFrameCallback = WTF::move(callback);
    configureHasAvailableVideoFrameCallbackIfNeeded();
}

void AudioVideoRendererAVFObjC::notifyWhenRequiresFlushToResume(Function<void()>&& callback)
{
    if (m_isShutdown)
        return;
    m_notifyWhenRequiresFlushToResume = WTF::move(callback);
}

void AudioVideoRendererAVFObjC::notifyRenderingModeChanged(Function<void()>&& callback)
{
    if (m_isShutdown)
        return;
    m_renderingModeChangedCallback = WTF::move(callback);
}

void AudioVideoRendererAVFObjC::expectMinimumUpcomingPresentationTime(const MediaTime& presentationTime)
{
    if (m_isShutdown)
        return;
    if (!m_enabledVideoTrackId)
        return;
    if (RefPtr videoRenderer = m_videoRenderer)
        videoRenderer->expectMinimumUpcomingSampleBufferPresentationTime(presentationTime);
}

void AudioVideoRendererAVFObjC::notifySizeChanged(Function<void(const MediaTime&, FloatSize)>&& callback)
{
    if (m_isShutdown)
        return;
    m_sizeChangedCallback = WTF::move(callback);
}

void AudioVideoRendererAVFObjC::setShouldDisableHDR(bool shouldDisable)
{
    if (m_isShutdown)
        return;
    m_shouldDisableHDR = shouldDisable;
    if (![m_sampleBufferDisplayLayer respondsToSelector:@selector(setToneMapToStandardDynamicRange:)])
        return;

    ALWAYS_LOG(LOGIDENTIFIER, shouldDisable);
    [m_sampleBufferDisplayLayer setToneMapToStandardDynamicRange:shouldDisable];
}

void AudioVideoRendererAVFObjC::setPlatformDynamicRangeLimit(const PlatformDynamicRangeLimit& platformDynamicRangeLimit)
{
    if (m_isShutdown)
        return;
    m_dynamicRangeLimit = platformDynamicRangeLimit;

    if (!m_sampleBufferDisplayLayer)
        return;

    setLayerDynamicRangeLimit(m_sampleBufferDisplayLayer.get(), platformDynamicRangeLimit);
}

void AudioVideoRendererAVFObjC::setResourceOwner(const ProcessIdentity& resourceOwner)
{
    if (m_isShutdown)
        return;
    m_resourceOwner = resourceOwner;
}

RefPtr<VideoFrame> AudioVideoRendererAVFObjC::currentVideoFrame() const
{
    if (m_videoFrameWhileSuspended)
        return m_videoFrameWhileSuspended;

    RefPtr videoRenderer = m_videoRenderer;
    if (!videoRenderer)
        return nullptr;

    auto entry = videoRenderer->copyDisplayedPixelBuffer();
    if (!entry.pixelBuffer)
        return nullptr;

    return VideoFrameCV::create(entry.presentationTimeStamp, false, VideoFrame::Rotation::None, entry.pixelBuffer.get());
}

void AudioVideoRendererAVFObjC::paintCurrentVideoFrameInContext(GraphicsContext& context, const FloatRect& outputRect)
{
    if (m_isShutdown || context.paintingDisabled())
        return;

    auto image = currentNativeImage();
    if (!image)
        return;

    GraphicsContextStateSaver stateSaver(context);
    FloatRect imageRect { FloatPoint::zero(), image->size() };
    context.drawNativeImage(*image, outputRect, imageRect);
}

std::optional<VideoPlaybackQualityMetrics> AudioVideoRendererAVFObjC::videoPlaybackQualityMetrics()
{
    RefPtr videoRenderer = m_videoRenderer;
    if (!videoRenderer)
        return std::nullopt;

    return videoRenderer->videoPlaybackQualityMetrics();
}

PlatformLayer* AudioVideoRendererAVFObjC::platformVideoLayer() const
{
    if (!m_videoRenderer)
        return nullptr;
    return m_videoLayerManager->videoInlineLayer();
}

void AudioVideoRendererAVFObjC::setVideoLayerSize(const FloatSize& newSize)
{
    if (m_isShutdown)
        return;
    if (!layerOrVideoRenderer() && !newSize.isEmpty())
        updateDisplayLayerIfNeeded();
}

void AudioVideoRendererAVFObjC::setVideoLayerSizeFenced(const FloatSize& newSize, WTF::MachSendRightAnnotated&&)
{
    setVideoLayerSize(newSize);
}

void AudioVideoRendererAVFObjC::setVideoFullscreenLayer(PlatformLayer *videoFullscreenLayer, WTF::Function<void()>&& completionHandler)
{
    if (m_isShutdown) {
        completionHandler();
        return;
    }
    RefPtr currentImage = currentNativeImage();
    m_videoLayerManager->setVideoFullscreenLayer(videoFullscreenLayer, WTF::move(completionHandler), currentImage ? currentImage->platformImage() : nullptr);
}

void AudioVideoRendererAVFObjC::setVideoFullscreenFrame(const FloatRect& frame)
{
    if (m_isShutdown)
        return;
    m_videoLayerManager->setVideoFullscreenFrame(frame);
}

void AudioVideoRendererAVFObjC::setTextTrackRepresentation(TextTrackRepresentation* representation)
{
    if (m_isShutdown)
        return;
    RetainPtr representationLayer = representation ? representation->platformLayer() : nil;
    m_videoLayerManager->setTextTrackRepresentationLayer(representationLayer.get());
}

void AudioVideoRendererAVFObjC::syncTextTrackBounds()
{
    if (m_isShutdown)
        return;
    m_videoLayerManager->syncTextTrackBounds();
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::setVideoTarget(const PlatformVideoTarget& videoTarget)
{
#if !ENABLE(LINEAR_MEDIA_PLAYER)
    UNUSED_PARAM(videoTarget);
    return GenericPromise::createAndReject();
#else
    if (m_isShutdown)
        return GenericPromise::createAndReject();
    m_videoTarget = videoTarget;
    return updateDisplayLayerIfNeeded();
#endif
}

void AudioVideoRendererAVFObjC::isInFullscreenOrPictureInPictureChanged(bool isInFullscreenOrPictureInPicture)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (m_isShutdown)
        return;
    ALWAYS_LOG(LOGIDENTIFIER, isInFullscreenOrPictureInPicture);
    destroyExpiringVideoRenderersIfNeeded();
#else
    UNUSED_PARAM(isInFullscreenOrPictureInPicture);
#endif
}

RetainPtr<AVSampleBufferAudioRenderer> AudioVideoRendererAVFObjC::audioRendererFor(TrackIdentifier trackId) const
{
    return m_audioRenderers.get(trackId);
}

void AudioVideoRendererAVFObjC::applyOnAudioRenderers(NOESCAPE const Function<void(AVSampleBufferAudioRenderer *)>& function) const
{
    for (auto& pair : borrow(m_audioRenderers)) {
        RetainPtr renderer = pair.value;
        function(renderer.get());
    }
}

void AudioVideoRendererAVFObjC::addAudioRenderer(TrackIdentifier trackId)
{
    ASSERT(!m_audioRenderers.contains(trackId));

    if (!m_audioTracksMap.add(trackId, AudioTrackProperties()).isNewEntry)
        return;
    updateAllRenderersHaveAvailableSamples();

    RetainPtr renderer = adoptNS([PAL::allocAVSampleBufferAudioRendererInstance() init]);

    if (!renderer) {
        ERROR_LOG(LOGIDENTIFIER, "-[AVSampleBufferAudioRenderer init] returned nil! bailing!");
        ASSERT_NOT_REACHED();

        notifyError(PlatformMediaError::AudioDecodingError);
        return;
    }

    [renderer setMuted:m_muted];
    [renderer setVolume:m_volume];
    RetainPtr algorithm = MediaSessionManagerCocoa::audioTimePitchAlgorithmForMediaPlayerPitchCorrectionAlgorithm(m_pitchCorrectionAlgorithm.value_or(PitchCorrectionAlgorithm::BestAllAround), m_preservesPitch, m_rate).createNSString();
    setAudioTimePitchAlgorithm(renderer.get(), algorithm.get());

#if HAVE(AUDIO_OUTPUT_DEVICE_UNIQUE_ID)
    if (!!m_audioOutputDeviceId)
        setOutputDeviceIdOnRenderer(renderer.get());
#endif

    @try {
        [m_synchronizer addRenderer:renderer.get()];
    } @catch(NSException *exception) {
        ERROR_LOG(LOGIDENTIFIER, "-[AVSampleBufferRenderSynchronizer addRenderer:] threw an exception: ", exception.name, ", reason : ", exception.reason);
        ASSERT_NOT_REACHED();

        notifyError(PlatformMediaError::AudioDecodingError);
        return;
    }

    m_audioRenderers.set(trackId, renderer);
    m_listener->beginObservingAudioRenderer(renderer.get());
}

void AudioVideoRendererAVFObjC::removeAudioRenderer(TrackIdentifier trackId)
{
    if (RetainPtr audioRenderer = audioRendererFor(trackId)) {
        destroyAudioRenderer(audioRenderer);
        m_audioRenderers.remove(trackId);
        ASSERT(m_audioTracksMap.contains(trackId));
        m_audioTracksMap.remove(trackId);
        updateAllRenderersHaveAvailableSamples();
    }
}

void AudioVideoRendererAVFObjC::destroyAudioRenderer(RetainPtr<AVSampleBufferAudioRenderer> renderer)
{
    removeRendererFromSynchronizerIfNeeded(renderer.get());
    m_listener->stopObservingAudioRenderer(renderer.get());
    [renderer flush];
    [renderer stopRequestingMediaData];
}

void AudioVideoRendererAVFObjC::destroyAudioRenderers()
{
    for (auto& pair : borrow(m_audioRenderers)) {
        auto renderer = pair.value;
        destroyAudioRenderer(renderer);
    }
    m_audioRenderers.clear();
}

bool AudioVideoRendererAVFObjC::seeking() const
{
    return m_seekState != SeekCompleted;
}

void AudioVideoRendererAVFObjC::setScreenReserved(bool reserved)
{
    if (m_isShutdown)
        return;
    setSynchronizerScreenReserved(m_synchronizer, reserved);
}

MediaTime AudioVideoRendererAVFObjC::clampTimeToLastSeekTime(const MediaTime& time) const
{
    ASSERT(isMainThread());
    if (m_lastSeekTime.isFinite() && time < m_lastSeekTime)
        return m_lastSeekTime;

    return time;
}

void AudioVideoRendererAVFObjC::setTimeFloor(const MediaTime& time)
{
    ASSERT(isMainThread());
    m_lastSeekTime = time;
    Locker locker { m_publishLock };
    m_publishedTimeFloor = time;
}

void AudioVideoRendererAVFObjC::maybeCompleteSeek()
{
    ALWAYS_LOG(LOGIDENTIFIER, "state: ", toString(m_seekState));

    if (m_seekState == SeekCompleted || !m_seekPromise)
        return;

    if (m_videoRenderer && !allRenderersHaveAvailableSamples()) {
        ALWAYS_LOG(LOGIDENTIFIER, "Waiting for all frames");
        m_seekState = WaitingForAvailableFame;
        return;
    }
    if (m_isSynchronizerSeeking) {
        ALWAYS_LOG(LOGIDENTIFIER, "Waiting on synchronizer to complete seeking");
        return;
    }
    m_seekState = SeekCompleted;
    updateVideoSuspension();
    if (shouldBePlaying())
        setSynchronizerRate(m_rate, { });
    else {
        ALWAYS_LOG(LOGIDENTIFIER, "Not resuming playback, shouldBePlaying:false");
        updateSharedTimebase();
    }

    if (auto promise = std::exchange(m_seekPromise, std::nullopt))
        promise->resolve();
    ALWAYS_LOG(LOGIDENTIFIER, "seek completed");
}

bool AudioVideoRendererAVFObjC::shouldBePlaying() const
{
    return m_isPlaying && !seeking() && allRenderersHaveAvailableSamples();
}

void AudioVideoRendererAVFObjC::setHasAvailableAudioSample(TrackIdentifier trackId, bool flag)
{
    if (flag && allRenderersHaveAvailableSamples())
        return;

    {
        Borrow audioTracksMap { m_audioTracksMap };
        auto it = audioTracksMap->find(trackId);
        if (it == audioTracksMap->end())
            return;
        auto& properties = it->value;
        if (properties.hasAudibleSample == flag)
            return;
        ALWAYS_LOG(LOGIDENTIFIER, flag);
        properties.hasAudibleSample = flag;
    }

    updateAllRenderersHaveAvailableSamples();
}

AudioVideoRendererAVFObjC::AudioTrackProperties& AudioVideoRendererAVFObjC::audioTrackPropertiesFor(TrackIdentifier trackId)
{
    auto it = m_audioTracksMap.find(trackId);
    RELEASE_ASSERT(it != m_audioTracksMap.end());
    return it->value;
}

void AudioVideoRendererAVFObjC::updateAllRenderersHaveAvailableSamples()
{
    bool allRenderersHaveAvailableSamples = [&] {
        if (m_enabledVideoTrackId && !m_hasAvailableVideoFrame)
            return false;
        for (auto& properties : m_audioTracksMap.values()) {
            if (!properties.hasAudibleSample)
                return false;
        }
        return true;
    }();

    if (m_allRenderersHaveAvailableSamples == allRenderersHaveAvailableSamples)
        return;

    DEBUG_LOG(LOGIDENTIFIER, allRenderersHaveAvailableSamples);
    m_allRenderersHaveAvailableSamples = allRenderersHaveAvailableSamples;

    if (allRenderersHaveAvailableSamples)
        maybeCompleteSeek();
    if (shouldBePlaying() && synchronizerRate() != m_rate) {
        [m_synchronizer setRate:m_rate];
        m_lastSetSyncRate = m_rate;
    } else if (!shouldBePlaying() && synchronizerRate())
        stall();
}

void AudioVideoRendererAVFObjC::setHasAvailableVideoFrame(bool hasAvailableVideoFrame)
{
    if (std::exchange(m_hasAvailableVideoFrame, hasAvailableVideoFrame) == hasAvailableVideoFrame)
        return;
    if (hasAvailableVideoFrame) {
        if (m_firstFrameAvailableCallback)
            m_firstFrameAvailableCallback();
        setNeedsPlaceholderImage(false);
    }
    updateAllRenderersHaveAvailableSamples();
    updateVideoSuspension();
}

std::optional<TracksRendererManager::TrackType> AudioVideoRendererAVFObjC::typeOf(TrackIdentifier trackId) const
{
    if (auto it = m_trackTypes.find(trackId); it != m_trackTypes.end())
        return it->value;
    return { };
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::updateDisplayLayerIfNeeded()
{
    if (!m_enabledVideoTrackId)
        return GenericPromise::createAndResolve();

    if (shouldEnsureLayerOrVideoRenderer())
        return ensureLayerOrVideoRenderer();

    // Using renderless video renderer.
    return setVideoRenderer(nil);
}

bool AudioVideoRendererAVFObjC::shouldEnsureLayerOrVideoRenderer() const
{
    if (!canUseDecompressionSession())
        return true;

    return m_renderingCanBeAccelerated;
}

WebSampleBufferVideoRendering *AudioVideoRendererAVFObjC::layerOrVideoRenderer() const
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    switch (acceleratedVideoMode()) {
    case AcceleratedVideoMode::Layer:
        return m_sampleBufferDisplayLayer.get();
    case AcceleratedVideoMode::VideoRenderer:
        return m_sampleBufferVideoRenderer.get();
    }
#else
    return m_sampleBufferDisplayLayer.get();
#endif
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::ensureLayerOrVideoRenderer()
{
    switch (acceleratedVideoMode()) {
    case AcceleratedVideoMode::Layer:
        ensureLayer();
        break;
    case AcceleratedVideoMode::VideoRenderer:
        ensureVideoRenderer();
        break;
    }

    RetainPtr renderer = layerOrVideoRenderer();
    if (!renderer) {
        notifyError(PlatformMediaError::DecoderCreationError);
        return GenericPromise::createAndReject();
    }
    RefPtr videoRenderer = m_videoRenderer;

    bool needsRenderingModeChanged = (!videoRenderer && renderer) || (videoRenderer && videoRenderer->renderer() != renderer.get());

    ALWAYS_LOG(LOGIDENTIFIER, acceleratedVideoMode(), ", renderer=", !!renderer);

    Ref promise = setVideoRenderer(renderer.get());

    if (needsRenderingModeChanged && m_renderingModeChangedCallback)
        m_renderingModeChangedCallback();

    return promise;
}

void AudioVideoRendererAVFObjC::ensureLayer()
{
    if (m_sampleBufferDisplayLayer) {
        if (m_sampleBufferDisplayLayerState == SampleBufferLayerState::AddedToSynchronizer)
            return;
        configureLayerOrVideoRenderer(m_sampleBufferDisplayLayer.get());
        return;
    }

    m_sampleBufferDisplayLayer = adoptNS([PAL::allocAVSampleBufferDisplayLayerInstance() init]);
    if (!m_sampleBufferDisplayLayer) {
        ERROR_LOG(LOGIDENTIFIER, "-[AVSampleBufferDisplayLayer init] returned nil! bailing!");
        ASSERT_NOT_REACHED();
        notifyError(PlatformMediaError::VideoDecodingError);
        return;
    }
    [m_sampleBufferDisplayLayer setName:@"AudioVideoRendererAVFObjC AVSampleBufferDisplayLayer"];
    // False positive see webkit.org/b/298035
    SUPPRESS_UNRETAINED_ARG [m_sampleBufferDisplayLayer setVideoGravity:(m_shouldMaintainAspectRatio ? AVLayerVideoGravityResizeAspect : AVLayerVideoGravityResize)];

    configureLayerOrVideoRenderer(m_sampleBufferDisplayLayer.get());

    if ([m_sampleBufferDisplayLayer respondsToSelector:@selector(setToneMapToStandardDynamicRange:)])
        [m_sampleBufferDisplayLayer setToneMapToStandardDynamicRange:m_shouldDisableHDR];

    setLayerDynamicRangeLimit(m_sampleBufferDisplayLayer.get(), m_dynamicRangeLimit);

    m_videoLayerManager->setVideoLayer(m_sampleBufferDisplayLayer.get(), m_presentationSize);

    if (m_videoSuspendedForVisibility)
        setDisplayLayerHidden(true);
}

void AudioVideoRendererAVFObjC::destroyLayer()
{
    if (!m_sampleBufferDisplayLayer)
        return;

    ALWAYS_LOG(LOGIDENTIFIER);

    removeRendererFromSynchronizerIfNeeded(m_sampleBufferDisplayLayer.get());

    m_videoLayerManager->didDestroyVideoLayer();

    m_sampleBufferDisplayLayer = nullptr;
}

void AudioVideoRendererAVFObjC::ensureVideoRenderer()
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    destroyExpiringVideoRenderersIfNeeded();

    if (m_sampleBufferVideoRenderer)
        return;

    ALWAYS_LOG(LOGIDENTIFIER);

    m_sampleBufferVideoRenderer = adoptNS([PAL::allocAVSampleBufferVideoRendererInstance() init]);
    if (!m_sampleBufferVideoRenderer) {
        ERROR_LOG(LOGIDENTIFIER, "-[VSampleBufferVideoRenderer init] returned nil! bailing!");
        ASSERT_NOT_REACHED();
        notifyError(PlatformMediaError::VideoDecodingError);
        return;
    }

    if (m_videoTarget)
        m_videoTarget->attach(m_sampleBufferVideoRenderer.get());

    configureLayerOrVideoRenderer(m_sampleBufferVideoRenderer.get());
#endif // ENABLE(LINEAR_MEDIA_PLAYER)
}

void AudioVideoRendererAVFObjC::destroyVideoRenderer()
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (!m_sampleBufferVideoRenderer)
        return;

    ALWAYS_LOG(LOGIDENTIFIER);

    removeRendererFromSynchronizerIfNeeded(m_sampleBufferVideoRenderer.get());

    if ([m_sampleBufferVideoRenderer respondsToSelector:@selector(removeAllVideoTargets)])
        [m_sampleBufferVideoRenderer removeAllVideoTargets];
    m_sampleBufferVideoRenderer = nullptr;
#endif // ENABLE(LINEAR_MEDIA_PLAYER)
}

void AudioVideoRendererAVFObjC::destroyExpiringVideoRenderersIfNeeded()
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    for (RetainPtr renderer : std::exchange(m_expiringSampleBufferVideoRenderers, { }))
        [renderer removeAllVideoTargets];
#endif
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::setVideoRenderer(WebSampleBufferVideoRendering *renderer)
{
    ALWAYS_LOG(LOGIDENTIFIER, "!!renderer = ", !!renderer);

    if (m_videoRenderer)
        return stageVideoRenderer(renderer);

    if (!renderer) {
        destroyLayer();
        destroyVideoRenderer();
    }

    RefPtr videoRenderer = VideoMediaSampleRenderer::create(renderer, logger(), logIdentifier());
    m_videoRenderer = videoRenderer;

    videoRenderer->setPreferences(m_preferences);
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG videoRenderer->setTimebase([m_synchronizer timebase]);
    videoRenderer->notifyWhenDecodingErrorOccurred([weakThis = ThreadSafeWeakPtr { *this }](NSError *error) {
        if (RefPtr protectedThis = weakThis.get()) {
#if ENABLE(ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)
            if ([error code] == 'HDCP') {
                bool obscured = [[retainPtr([error userInfo]) valueForKey:@"obscured"] boolValue];
                if (RefPtr cdmInstance = protectedThis->m_cdmInstance)
                    cdmInstance->setHDCPStatus(obscured ? CDMInstance::HDCPStatus::OutputRestricted : CDMInstance::HDCPStatus::Valid);
                return;
            }
#endif
            bool hardwareDecoderUnavailable = error.code == kVTCouldNotFindVideoDecoderErr || error.code == kVTVideoDecoderNotAvailableNowErr;
            if (hardwareDecoderUnavailable && protectedThis->m_preferences.contains(VideoRendererPreference::RequiresHardwareDecoder)) {
                protectedThis->notifyError(PlatformMediaError::HardwareDecoderUnavailable);
                return;
            }
            protectedThis->notifyError(PlatformMediaError::VideoDecodingError);
        }
    });
    videoRenderer->notifyFirstFrameAvailable([weakThis = ThreadSafeWeakPtr { *this }](const MediaTime&, double) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->setHasAvailableVideoFrame(true);
    });
    configureHasAvailableVideoFrameCallbackIfNeeded();
    videoRenderer->notifyWhenVideoRendererRequiresFlushToResumeDecoding([weakThis = ThreadSafeWeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->notifyRequiresFlushToResume();
    });
    videoRenderer->setResourceOwner(m_resourceOwner);

    return GenericPromise::createAndResolve();
}

void AudioVideoRendererAVFObjC::configureHasAvailableVideoFrameCallbackIfNeeded()
{
    if (RetainPtr observer = std::exchange(m_videoFrameMetadataGatheringObserver, nil))
        [m_synchronizer removeTimeObserver:observer.get()];

    if (!m_hasAvailableVideoFrameCallback)
        return;

    RefPtr videoRenderer = m_videoRenderer;
    if (videoRenderer) {
        videoRenderer->notifyWhenHasAvailableVideoFrame([weakThis = ThreadSafeWeakPtr { *this }](const MediaTime& presentationTime, double displayTime) {
            if (RefPtr protectedThis = weakThis.get(); protectedThis && protectedThis->m_hasAvailableVideoFrameCallback)
                protectedThis->m_hasAvailableVideoFrameCallback(presentationTime, displayTime);
        });
    }
    if (isUsingDecompressionSession())
        return;

    m_preferences |= VideoRendererPreference::PrefersDecompressionSession;
    if (videoRenderer)
        videoRenderer->setPreferences(m_preferences);

    if (hasSelectedVideo()) {
        // Activating AvailableVideoFrame callback may force the use of decompression session.
        updateDisplayLayerIfNeeded();
    }

    if (willUseDecompressionSessionIfNeeded())
        return;

    m_videoFrameMetadataGatheringObserver = [m_synchronizer addPeriodicTimeObserverForInterval:PAL::CMTimeMake(1, 60) queue:mainDispatchQueueSingleton() usingBlock:[weakThis = ThreadSafeWeakPtr { *this }](CMTime currentCMTime) {
        ensureOnMainThread([weakThis, currentCMTime] {
            if (RefPtr protectedThis = weakThis.get(); protectedThis && protectedThis->m_hasAvailableVideoFrameCallback)
                protectedThis->m_hasAvailableVideoFrameCallback(PAL::toMediaTime(currentCMTime), (MonotonicTime::now() - protectedThis->m_startupTime).seconds());
        });
    }];
}

void AudioVideoRendererAVFObjC::configureLayerOrVideoRenderer(WebSampleBufferVideoRendering *renderer)
{
#if HAVE(SPATIAL_TRACKING_LABEL)
    updateSpatialTrackingLabel();
#endif

    renderer.preventsDisplaySleepDuringVideoPlayback = NO;

    if ([renderer respondsToSelector:@selector(setPreventsAutomaticBackgroundingDuringVideoPlayback:)])
        renderer.preventsAutomaticBackgroundingDuringVideoPlayback = NO;

    bool isAVSBDL = is_objc<AVSampleBufferDisplayLayer>(renderer);
    if (isAVSBDL && m_sampleBufferDisplayLayerState == SampleBufferLayerState::AddedToSynchronizer)
        return;

    @try {
        [m_synchronizer addRenderer:renderer];
    } @catch(NSException *exception) {
        ERROR_LOG(LOGIDENTIFIER, "-[AVSampleBufferRenderSynchronizer addRenderer:] threw an exception: ", exception.name, ", reason : ", exception.reason);
        ASSERT_NOT_REACHED();

        notifyError(PlatformMediaError::DecoderCreationError);
        return;
    }

    if (isAVSBDL)
        m_sampleBufferDisplayLayerState = SampleBufferLayerState::AddedToSynchronizer;
}


void AudioVideoRendererAVFObjC::sizeWillChangeAtTime(const MediaTime& time, const FloatSize& size)
{
    if (!m_sizeChangedCallback)
        return;

    NSArray* times = @[[NSValue valueWithCMTime:PAL::toCMTime(time)]];
    RetainPtr<id> observer = [m_synchronizer addBoundaryTimeObserverForTimes:times queue:mainDispatchQueueSingleton() usingBlock:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, time, size] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        ASSERT(!protectedThis->m_sizeChangeObservers.isEmpty());
        if (!protectedThis->m_sizeChangeObservers.isEmpty()) {
            RetainPtr<id> observer = protectedThis->m_sizeChangeObservers.takeFirst();
            [protectedThis->m_synchronizer removeTimeObserver:observer.get()];
        }
        if (protectedThis->m_sizeChangedCallback)
            protectedThis->m_sizeChangedCallback(time, size);
    }).get()];
    m_sizeChangeObservers.append(WTF::move(observer));

    if (currentTime() >= time && m_sizeChangedCallback)
        m_sizeChangedCallback(currentTime(), size);
}

void AudioVideoRendererAVFObjC::flushPendingSizeChanges()
{
    m_cachedSize.reset();
    while (!m_sizeChangeObservers.isEmpty()) {
        RetainPtr<id> observer = m_sizeChangeObservers.takeFirst();
        [m_synchronizer removeTimeObserver:observer.get()];
    }
}

bool AudioVideoRendererAVFObjC::canUseDecompressionSession() const
{
    if (!m_preferences.contains(VideoRendererPreference::PrefersDecompressionSession))
        return false;
    if (m_preferences.contains(VideoRendererPreference::UseDecompressionSessionForProtectedContent))
        return true;
    return !m_hasProtectedVideoContent;
}

bool AudioVideoRendererAVFObjC::isUsingDecompressionSession() const
{
    return m_videoRenderer && m_videoRenderer->isUsingDecompressionSession();
}

bool AudioVideoRendererAVFObjC::isReceivingDecodedSamples() const
{
    return m_videoRenderer && m_videoRenderer->isReceivingDecodedSamples();
}

bool AudioVideoRendererAVFObjC::willUseDecompressionSessionIfNeeded() const
{
    if (!canUseDecompressionSession())
        return false;

    return m_preferences.contains(VideoRendererPreference::PrefersDecompressionSession) || m_hasAvailableVideoFrameCallback;
}

Ref<GenericPromise> AudioVideoRendererAVFObjC::stageVideoRenderer(WebSampleBufferVideoRendering *renderer)
{
    ASSERT(m_videoRenderer);

    RefPtr videoRenderer = m_videoRenderer;

    RendererConfiguration newConfiguration {
        .isRenderingCompressedVideo = !!renderer && !willUseDecompressionSessionIfNeeded() && !isReceivingDecodedSamples() && m_hasEverSubmittedVideoSample
    };
    if (renderer == videoRenderer->renderer()) {
        if (std::exchange(m_previousRendererConfiguration, newConfiguration) != newConfiguration && renderer)
            notifyRequiresFlushToResume();
        return GenericPromise::createAndResolve();
    }
    ASSERT(!renderer || hasSelectedVideo());

    RetainPtr<WebSampleBufferVideoRendering> rendererToExpire;
    if (renderer) {
        switch (acceleratedVideoMode()) {
        case AcceleratedVideoMode::Layer:
            m_expiringSampleBufferVideoRenderers.append(m_sampleBufferVideoRenderer);
            rendererToExpire = std::exchange(m_sampleBufferVideoRenderer, { });
            break;
        case AcceleratedVideoMode::VideoRenderer:
            // We only need to remove the AVSampleBufferDisplayLayer from the synchronizer.
            rendererToExpire = m_sampleBufferDisplayLayer;
            m_sampleBufferDisplayLayerState = SampleBufferLayerState::PendingRemovalFromSynchronizer;
            break;
        }
    } else {
        destroyLayer();
        destroyVideoRenderer();
    }

    bool flushRequired = std::exchange(m_previousRendererConfiguration, newConfiguration) != newConfiguration && m_hasEverSubmittedVideoSample;
    if (flushRequired)
        clearReadyToRequestVideoData();
    else
        m_readyToRequestVideoData = !m_videoSuspendedForVisibility;
    ALWAYS_LOG(LOGIDENTIFIER, "renderer: ", !!renderer, " flushRequired: ", flushRequired);

    return videoRenderer->changeRenderer(renderer)->whenSettled(RunLoop::mainSingleton(), [weakThis = ThreadSafeWeakPtr { *this }, rendererToExpire = WTF::move(rendererToExpire), flushRequired] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return GenericPromise::createAndReject();
        if (rendererToExpire)
            protectedThis->removeRendererFromSynchronizerIfNeeded(rendererToExpire.get());
        if (flushRequired)
            protectedThis->notifyRequiresFlushToResume();
        else if (protectedThis->m_readyToRequestVideoData)
            protectedThis->setReadyToRequestVideoData();
        return GenericPromise::createAndResolve();
    });
}

void AudioVideoRendererAVFObjC::destroyVideoTrack()
{
    cancelVideoDataRequest();
    m_requestVideoPromise.reset();
    if (RefPtr videoRenderer = std::exchange(m_videoRenderer, { }))
        videoRenderer->shutdown();
    destroyLayer();
    destroyVideoRenderer();
    m_enabledVideoTrackId.reset();
}

void AudioVideoRendererAVFObjC::removeRendererFromSynchronizerIfNeeded(id renderer)
{
    bool isAVSBDL = is_objc<AVSampleBufferDisplayLayer>(renderer);
    if (isAVSBDL && m_sampleBufferDisplayLayerState == SampleBufferLayerState::RemovedFromSynchronizer)
        return;
    // False positive see webkit.org/b/298024
    SUPPRESS_UNRETAINED_ARG CMTime currentTime = PAL::CMTimebaseGetTime([m_synchronizer timebase]);
    [m_synchronizer removeRenderer:renderer atTime:currentTime completionHandler:nil];
    if (isAVSBDL)
        m_sampleBufferDisplayLayerState = SampleBufferLayerState::RemovedFromSynchronizer;
}

AudioVideoRendererAVFObjC::AcceleratedVideoMode AudioVideoRendererAVFObjC::acceleratedVideoMode() const
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (m_videoTarget)
        return AcceleratedVideoMode::VideoRenderer;
#endif // ENABLE(LINEAR_MEDIA_PLAYER)

    return AcceleratedVideoMode::Layer;
}

void AudioVideoRendererAVFObjC::notifyError(PlatformMediaError error)
{
    if (m_errorCallback)
        m_errorCallback(error);
}

void AudioVideoRendererAVFObjC::audioRendererDidReceiveError(AVSampleBufferAudioRenderer *, NSError *)
{
    notifyError(PlatformMediaError::AudioDecodingError);
}

void AudioVideoRendererAVFObjC::audioRendererWasAutomaticallyFlushed(AVSampleBufferAudioRenderer *renderer, const CMTime& cmTime)
{
    std::optional<TrackIdentifier> trackId;
    for (auto& pair : m_audioRenderers) {
        if (pair.value.get() == renderer) {
            trackId = pair.key;
            break;
        }
    }
    if (!trackId) {
        ERROR_LOG(LOGIDENTIFIER, "Couldn't find track attached to Audio Renderer.");
        return;
    }
    Borrow audioTracksMap { m_audioTracksMap };
    auto it = audioTracksMap->find(*trackId);
    if (it == audioTracksMap->end())
        return;
    auto& properties = it->value;
    if (!properties.callbackForReenqueuing)
        return;
    properties.callbackForReenqueuing(*trackId, PAL::toMediaTime(cmTime));
}

#if HAVE(SPATIAL_TRACKING_LABEL)
void AudioVideoRendererAVFObjC::setSpatialTrackingInfo(bool prefersSpatialAudioExperience, SoundStageSize soundStage, const String& sceneIdentifier, const String& defaultLabel, const String& label)
{
    if (m_isShutdown)
        return;
    if (m_prefersSpatialAudioExperience == prefersSpatialAudioExperience
        && m_soundStage == soundStage
        && m_sceneIdentifier == sceneIdentifier
        && m_defaultSpatialTrackingLabel == defaultLabel
        && m_spatialTrackingLabel == label)
        return;

    m_prefersSpatialAudioExperience = prefersSpatialAudioExperience;
    m_soundStage = soundStage;
    m_sceneIdentifier = sceneIdentifier;
    m_defaultSpatialTrackingLabel = defaultLabel;
    m_spatialTrackingLabel = label;

    ALWAYS_LOG(LOGIDENTIFIER, "prefersSpatialAudioExperience(", prefersSpatialAudioExperience, "), soundStage(", soundStage, "), sceneIdentifier(", sceneIdentifier, "), defaultLabel(", defaultLabel, "), label(", label, ")");
    updateSpatialTrackingLabel();
}

void AudioVideoRendererAVFObjC::updateSpatialTrackingLabel()
{
    RetainPtr renderer = m_sampleBufferVideoRenderer ? m_sampleBufferVideoRenderer.get() : [m_sampleBufferDisplayLayer sampleBufferRenderer];

#if HAVE(SPATIAL_AUDIO_EXPERIENCE)
    if (m_prefersSpatialAudioExperience) {
        RetainPtr experience = createSpatialAudioExperienceWithOptions({
            .hasLayer = !!renderer,
            .hasTarget = !!m_videoTarget,
            .isVisible = m_visible,
            .soundStageSize = m_soundStage,
            .sceneIdentifier = m_sceneIdentifier,
#if HAVE(SPATIAL_TRACKING_LABEL)
            .spatialTrackingLabel = m_spatialTrackingLabel,
#endif
        });
        ALWAYS_LOG(LOGIDENTIFIER, "Setting spatialAudioExperience: ", spatialAudioExperienceDescription(experience.get()));
        [m_synchronizer setIntendedSpatialAudioExperience:experience.get()];
        return;
    }
#endif

    if (!m_spatialTrackingLabel.isNull()) {
        INFO_LOG(LOGIDENTIFIER, "Explicitly set STSLabel: ", m_spatialTrackingLabel);
        [renderer setSTSLabel:m_spatialTrackingLabel.createNSString().get()];
        return;
    }

    if (renderer && m_visible) {
        // Let AVSBRS manage setting the spatial tracking label in its video renderer itself.
        INFO_LOG(LOGIDENTIFIER, "Has visible renderer, set STSLabel: nil");
        [renderer setSTSLabel:nil];
        return;
    }

    if (m_audioRenderers.isEmpty()) {
        // If there are no audio renderers, there's nothing to do.
        INFO_LOG(LOGIDENTIFIER, "No audio renderers - no-op");
        return;
    }

    // If there is no video renderer, use the default spatial tracking label if available, or
    // the session's spatial tracking label if not, and set the label directly on each audio
    // renderer.
    AVAudioSession *session = [PAL::getAVAudioSessionClassSingleton() sharedInstance];
    RetainPtr<NSString> defaultLabel;
    if (!m_defaultSpatialTrackingLabel.isNull()) {
        INFO_LOG(LOGIDENTIFIER, "Default STSLabel: ", m_defaultSpatialTrackingLabel);
        defaultLabel = m_defaultSpatialTrackingLabel.createNSString();
    } else {
        INFO_LOG(LOGIDENTIFIER, "AVAudioSession label: ", session.spatialTrackingLabel);
        defaultLabel = session.spatialTrackingLabel;
    }
    for (auto& pair : m_audioRenderers)
        [(__bridge AVSampleBufferAudioRenderer *)pair.value.get() setSTSLabel:defaultLabel.get()];
}
#endif

#if HAVE(AVCONTENTKEYSESSION)
#if ENABLE(ENCRYPTED_MEDIA)
void AudioVideoRendererAVFObjC::setCDMInstance(CDMInstance* instance)
{
    if (m_isShutdown)
        return;
    RefPtr fpsInstance = dynamicDowncast<CDMInstanceFairPlayStreamingAVFObjC>(instance);
    if (fpsInstance == m_cdmInstance)
        return;

    ALWAYS_LOG(LOGIDENTIFIER);
    if (RefPtr cdmInstance = m_cdmInstance)
        cdmInstance->removeKeyStatusesChangedObserver(m_keyStatusesChangedObserver);

    m_cdmInstance = fpsInstance;
    if (fpsInstance)
        fpsInstance->addKeyStatusesChangedObserver(m_keyStatusesChangedObserver);

    attemptToDecrypt();
}

Ref<MediaPromise> AudioVideoRendererAVFObjC::setInitData(Ref<SharedBuffer> initData)
{
    if (m_isShutdown)
        return MediaPromise::createAndReject(PlatformMediaError::Shutdown);
#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
    m_initData = initData.copyRef();
    if (RefPtr session = m_session.get()) {
        session->setInitData(initData);
        return MediaPromise::createAndResolve();
    }
#endif
    auto keyIDs = CDMPrivateFairPlayStreaming::extractKeyIDsSinf(initData);
#if HAVE(FAIRPLAYSTREAMING_MTPS_INITDATA)
    if (!keyIDs)
        keyIDs = CDMPrivateFairPlayStreaming::extractKeyIDsMpts(initData);
#endif
    if (!keyIDs)
        return MediaPromise::createAndResolve();

    if (RefPtr cdmInstance = m_cdmInstance) {
        if (RefPtr instanceSession = cdmInstance->sessionForKeyIDs(keyIDs.value()))
            return MediaPromise::createAndResolve();
    }

    m_keyIDs = WTF::move(keyIDs.value());
    return MediaPromise::createAndReject(PlatformMediaError::CDMInstanceKeyNeeded);
}

void AudioVideoRendererAVFObjC::attemptToDecrypt()
{
    if (m_isShutdown)
        return;
    if (m_blockedSamples.isEmpty())
        return;
    if (m_cdmInstance && m_keyIDs.isEmpty()) {
        ALWAYS_LOG(LOGIDENTIFIER, "CDMInstance set, but no keyIDs");
        return;
    }

    if (RefPtr cdmInstance = m_cdmInstance) {
        RefPtr instanceSession = cdmInstance->sessionForKeyIDs(m_keyIDs);
        if (!instanceSession)
            return;
    } else if (!m_session.get())
        return;

    tryToEnqueueBlockedSamples();
}

void AudioVideoRendererAVFObjC::tryToEnqueueBlockedSamples()
{
    while (!m_blockedSamples.isEmpty()) {
        auto& firstPair = m_blockedSamples.first();

        // If we still can't enqueue the sample, bail.
        if (!canEnqueueSample(firstPair.first, firstPair.second))
            return;

        auto firstPairTaken = m_blockedSamples.takeFirst();
        enqueueSample(firstPairTaken.first, WTF::move(firstPairTaken.second), { });
    }
}

bool AudioVideoRendererAVFObjC::canEnqueueSample(TrackIdentifier trackId, const MediaSample& sample)
{
    // if sample is unencrytped: enqueue sample
    if (!sample.isProtected())
        return true;

    // if sample is encrypted, but we are not attached to a CDM: do not enqueue sample.
    if (!m_cdmInstance && !m_session.get())
        return false;

    if (typeOf(trackId) == TrackType::Video && !isEnabledVideoTrackId(trackId))
        return false;

    Ref sampleAVFObjC = downcast<MediaSampleAVFObjC>(sample);

    // if sample is encrypted, and keyIDs match the current set of keyIDs: enqueue sample.
    {
        Borrow currentTrackIds { m_currentTrackIds };
        if (auto findResult = currentTrackIds->find(trackId); findResult != currentTrackIds->end() && findResult->value == sampleAVFObjC->keyIDs())
            return true;
    }

    // if sample's set of keyIDs does not match the current set of keyIDs, consult with the CDM
    // to determine if the keyIDs are usable; if so, update the current set of keyIDs and enqueue sample.
    if (RefPtr cdmInstance = m_cdmInstance; cdmInstance && cdmInstance->isAnyKeyUsable(sampleAVFObjC->keyIDs())) {
        m_currentTrackIds.add(trackId, sampleAVFObjC->keyIDs());
        return true;
    }

    if (RefPtr session = m_session.get(); session && session->isAnyKeyUsable(sampleAVFObjC->keyIDs())) {
        m_currentTrackIds.add(trackId, sampleAVFObjC->keyIDs());
        return true;
    }

    ALWAYS_LOG(LOGIDENTIFIER, "Can't enqueue sample: ", sample, ", no CDM with usable keyIDs: ", sampleAVFObjC->keyIDs());
    return false;
}

void AudioVideoRendererAVFObjC::attachContentKeyToSampleIfNeeded(const MediaSample& sample)
{
    if (RefPtr cdmInstance = m_cdmInstance)
        cdmInstance->attachContentKeyToSample(downcast<MediaSampleAVFObjC>(sample));
    else if (RefPtr session = m_session.get())
        session->attachContentKeyToSample(downcast<MediaSampleAVFObjC>(sample));
}
#endif

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
void AudioVideoRendererAVFObjC::setCDMSession(LegacyCDMSession* session)
{
    if (m_isShutdown)
        return;
    RefPtr oldSession = m_session.get();
    if (session == oldSession)
        return;

    ALWAYS_LOG(LOGIDENTIFIER);

    if (RefPtr oldSession = m_session.get())
        oldSession->removeRenderer(*this);

    m_session = dynamicDowncast<CDMSessionAVContentKeySession>(session);

    if (RefPtr session = m_session.get()) {
        session->addRenderer(*this);
        if (RefPtr initData = m_initData)
            session->setInitData(*initData);
        attemptToDecrypt();
    }
}
#endif
#endif

void AudioVideoRendererAVFObjC::setSynchronizerRate(float rate, std::optional<MonotonicTime> hostTime)
{
    if (hostTime) {
        auto cmHostTime = PAL::CMClockMakeHostTimeFromSystemUnits(hostTime->toMachAbsoluteTime());
        ALWAYS_LOG(LOGIDENTIFIER, "setting rate to: ", m_rate, " at host time: ", PAL::CMTimeGetSeconds(cmHostTime));
        [m_synchronizer setRate:rate time:PAL::kCMTimeInvalid atHostTime:cmHostTime];
    } else
        [m_synchronizer setRate:rate];
    m_lastSetSyncRate = rate;

    // If we are pausing the synchronizer, update the last image to ensure we have something
    // to display if and when the decoders are purged while in the background. And vice-versa,
    // purge our retained images and pixel buffers when playing the synchronizer, to release that
    // retained memory.
    if (!rate)
        updateLastPixelBuffer();
    else
        maybePurgeLastPixelBuffer();

    // Rate (and possibly time) just changed; publish so the reader extrapolates from a fresh anchor.
    updateSharedTimebase();

    if (!m_sharedTimebase)
        return;
    if (rate && !m_registeredWithSharedTimer) {
        m_registeredWithSharedTimer = true;
        sharedTimebaseTimer().addClient(*this);
    } else if (!rate && m_registeredWithSharedTimer) {
        m_registeredWithSharedTimer = false;
        sharedTimebaseTimer().removeClient(*this);
    }
}

void AudioVideoRendererAVFObjC::periodicSharedTimerFired()
{
    ASSERT(m_sharedTimebase);
    SUPPRESS_UNRETAINED_ARG auto timebase = [m_synchronizer timebase];
    SUPPRESS_UNRETAINED_ARG MediaTime rawTime = std::max(MediaTime::zeroTime(), PAL::toMediaTime(PAL::CMTimebaseGetTime(timebase)));
    SUPPRESS_UNRETAINED_ARG double rate = PAL::CMTimebaseGetEffectiveRate(timebase);
    publishSnapshot(rawTime, rate);
}

RefPtr<NativeImage> AudioVideoRendererAVFObjC::currentNativeImage() const
{
    if (RefPtr videoFrame = currentVideoFrame()) {
        if (!m_rgbConformer) {
            auto attributes = @{ (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) };
            m_rgbConformer = makeUnique<PixelBufferConformerCV>((__bridge CFDictionaryRef)attributes);
        }
        RetainPtr pixelBuffer = videoFrame->pixelBuffer();
        return m_rgbConformer->createImageFromPixelBuffer(pixelBuffer.get());
    }
    return nullptr;
}

Ref<AudioVideoRenderer::BitmapImagePromise> AudioVideoRendererAVFObjC::currentBitmapImage() const
{
    if (m_isShutdown)
        return BitmapImagePromise::createAndReject();
    RefPtr nativeImage = currentNativeImage();
    if (!nativeImage)
        return BitmapImagePromise::createAndReject();
    if (RefPtr bitmapImage = MediaPlayerPrivateInterface::bitmapFromImage(*nativeImage))
        return BitmapImagePromise::createAndResolve(bitmapImage.releaseNonNull());
    return BitmapImagePromise::createAndReject();
}

bool AudioVideoRendererAVFObjC::updateLastPixelBuffer()
{
    RefPtr videoRenderer = m_videoRenderer;
    if (!videoRenderer)
        return false;
    auto entry = videoRenderer->copyDisplayedPixelBuffer();
    if (!entry.pixelBuffer)
        return false;

    INFO_LOG(LOGIDENTIFIER, "displayed pixelbuffer copied for time: ", entry.presentationTimeStamp);
    m_lastPixelBuffer = WTF::move(entry.pixelBuffer);
    return true;
}

void AudioVideoRendererAVFObjC::maybePurgeLastPixelBuffer()
{
    m_lastPixelBuffer = nullptr;
}

void AudioVideoRendererAVFObjC::setNeedsPlaceholderImage(bool needsPlaceholder)
{
    if (m_needsPlaceholderImage == needsPlaceholder)
        return;
    m_needsPlaceholderImage = needsPlaceholder;

    if (m_needsPlaceholderImage)
        [m_sampleBufferDisplayLayer setContents:(id)m_lastPixelBuffer.get()];
    else
        [m_sampleBufferDisplayLayer setContents:nil];
}

bool AudioVideoRendererAVFObjC::isEnabledVideoTrackId(TrackIdentifier trackId) const
{
    return m_enabledVideoTrackId == trackId;
}

bool AudioVideoRendererAVFObjC::hasSelectedVideo() const
{
    return !!m_enabledVideoTrackId;
}

void AudioVideoRendererAVFObjC::flushVideo()
{
    ALWAYS_LOG(LOGIDENTIFIER);

    m_videoSamplesDroppedWhileSuspended = false;
    setHasAvailableVideoFrame(false);
    m_hasEverSubmittedVideoSample = false;
    // Flush may immediately call requestMediaDataWhenReady, so set m_readyToRequestVideoData before flushing the renderer.
    setReadyToRequestVideoData();
    if (RefPtr videoRenderer = m_videoRenderer)
        videoRenderer->flush();
    removeBlockedSamples([&](auto trackId) {
        return typeOf(trackId) == TrackType::Video;
    });
    flushPendingSizeChanges();
    m_keyframeNeeded = true;
}

void AudioVideoRendererAVFObjC::flushAudio()
{
    for (auto& [trackId, properties] : borrow(m_audioTracksMap)) {
        properties.hasAudibleSample = false;
        setReadyToRequestAudioData(trackId);
    }
    updateAllRenderersHaveAvailableSamples();

    applyOnAudioRenderers([&](auto *renderer) {
        [renderer flush];
    });
    removeBlockedSamples([&](auto trackId) {
        return typeOf(trackId) == TrackType::Audio;
    });
}

void AudioVideoRendererAVFObjC::flushAudioTrack(TrackIdentifier trackId)
{
    ALWAYS_LOG(LOGIDENTIFIER);
    RetainPtr audioRenderer = audioRendererFor(trackId);
    if (!audioRenderer)
        return;
    setReadyToRequestAudioData(trackId);
    [audioRenderer flush];
    removeBlockedSamples([&](auto blockedTrackId) {
        return blockedTrackId == trackId;
    });
    setHasAvailableAudioSample(trackId, false);
}

void AudioVideoRendererAVFObjC::removeBlockedSamples(NOESCAPE const Function<bool(TrackIdentifier)>& predicate)
{
#if ENABLE(ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)
    if (!predicate) {
        m_blockedSamples.clear();
        return;
    }
    m_blockedSamples.removeAllMatching([&](auto& blockedSample) {
        return predicate(blockedSample.first);
    });
#else
    UNUSED_PARAM(predicate);
#endif
}

void AudioVideoRendererAVFObjC::notifyRequiresFlushToResume()
{
    ALWAYS_LOG(LOGIDENTIFIER);
    clearReadyToRequestVideoData();
    setNeedsPlaceholderImage(true);
    if (m_notifyWhenRequiresFlushToResume)
        m_notifyWhenRequiresFlushToResume();
}

void AudioVideoRendererAVFObjC::cancelSeekingPromiseIfNeeded()
{
    m_seekPromise.reset();
}

WTFLogChannel& AudioVideoRendererAVFObjC::logChannel() const
{
    return LogMedia;
}

String AudioVideoRendererAVFObjC::toString(TrackIdentifier trackId) const
{
    StringBuilder builder;

    builder.append('[');
    if (auto type = typeOf(trackId)) {
        switch (*type) {
        case TrackType::Video:
            builder.append("video:"_s);
            break;
        case TrackType::Audio:
            builder.append("audio:"_s);
            break;
        default:
            builder.append("unknown:"_s);
            break;
        }
    } else
        builder.append("NotFound:"_s);
    builder.append(trackId.loggingString());
    builder.append(']');
    return builder.toString();
}

String AudioVideoRendererAVFObjC::toString(SeekState state) const
{
    switch (state) {
    case Seeking:
        return "Seeking"_s;
    case WaitingForAvailableFame:
        return "WaitingForAvailableFame"_s;
    case SeekCompleted:
        return "SeekCompleted"_s;
    }
}

} // namespace WebCore
