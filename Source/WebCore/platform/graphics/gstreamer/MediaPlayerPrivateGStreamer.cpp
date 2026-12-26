/*
 * Copyright (C) 2007, 2009 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Collabora Ltd. All rights reserved.
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2009 Gustavo Noronha Silva <gns@gnome.org>
 * Copyright (C) 2014 Cable Television Laboratories, Inc.
 * Copyright (C) 2009, 2019 Igalia S.L
 * Copyright (C) 2015, 2019 Metrological Group B.V.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * aint with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "MediaPlayerPrivateGStreamer.h"
#include "TrackPrivateBaseGStreamer.h"
#include <optional>

#if ENABLE(VIDEO) && USE(GSTREAMER)

#include "AudioTrackPrivateGStreamer.h"
#include "GStreamerAudioMixer.h"
#include "GStreamerCaptureDeviceManager.h"
#include "GStreamerCommon.h"
#include "GStreamerQuirks.h"
#include "GStreamerRegistryScanner.h"
#include "GraphicsContext.h"
#include "HTTPHeaderNames.h"
#include "ImageGStreamer.h"
#include "ImageOrientation.h"
#include "InbandMetadataTextTrackPrivateGStreamer.h"
#include "InbandTextTrackPrivateGStreamer.h"
#include "IntRect.h"
#include "LegacySchemeRegistry.h"
#include "Logging.h"
#include "MIMETypeRegistry.h"
#include "MediaPlayer.h"
#include "NotImplemented.h"
#include "OriginAccessPatterns.h"
#include "SecurityOrigin.h"
#include "TextCombinerGStreamer.h"
#include "TextSinkGStreamer.h"
#include "TimeRanges.h"
#include "VideoFrameMetadataGStreamer.h"
#include "VideoSinkGStreamer.h"
#include "VideoTrackPrivateGStreamer.h"
#include "WebKitAudioSinkGStreamer.h"
#include "WebKitWebSourceGStreamer.h"

#if ENABLE(MEDIA_STREAM)
#include "GStreamerMediaStreamSource.h"
#include "MediaStreamPrivate.h"
#endif

#if ENABLE(MEDIA_SOURCE)
#include "MediaSource.h"
#include "WebKitMediaSourceGStreamer.h"
#endif

#if ENABLE(ENCRYPTED_MEDIA)
#include "CDMInstance.h"
#include "GStreamerEMEUtilities.h"
#include "SharedBuffer.h"
#include "WebKitCommonEncryptionDecryptorGStreamer.h"
#if ENABLE(THUNDER)
#include "CDMThunder.h"
#endif
#endif

#if ENABLE(WEB_AUDIO)
#include "AudioSourceProviderGStreamer.h"
#endif

#include <cstring>
#include <glib.h>
#include <gst/audio/streamvolume.h>
#include <gst/gst.h>
#include <gst/pbutils/missing-plugins.h>
#include <gst/pbutils/pbutils.h>
#include <gst/video/gstvideometa.h>
#include <limits>
#include <wtf/FileSystem.h>
#include <wtf/HexNumber.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/MathExtras.h>
#include <wtf/MediaTime.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/StringPrintStream.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/UniStdExtras.h>
#include <wtf/WallTime.h>
#include <wtf/glib/GMallocString.h>
#include <wtf/glib/GSpanExtras.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/WTFString.h>

#if USE(GSTREAMER_MPEGTS)
#define GST_USE_UNSTABLE_API
#include <gst/mpegts/mpegts.h>
#undef GST_USE_UNSTABLE_API
#endif // ENABLE(VIDEO) && USE(GSTREAMER_MPEGTS)

#if USE(GSTREAMER_GL)
#include "GLVideoSinkGStreamer.h"
#endif // USE(GSTREAMER_GL)

#if USE(COORDINATED_GRAPHICS)
#include "BitmapTexture.h"
#include "BitmapTexturePool.h"
#include "CoordinatedPlatformLayerBufferHolePunch.h"
#include "CoordinatedPlatformLayerBufferProxy.h"
#include "CoordinatedPlatformLayerBufferVideo.h"
#endif // USE(COORDINATED_GRAPHICS)

#if USE(EXTERNAL_HOLEPUNCH)
#include "MediaPlayerPrivateHolePunch.h"
#endif

GST_DEBUG_CATEGORY(webkit_media_player_debug);
#define GST_CAT_DEFAULT webkit_media_player_debug

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MediaPlayerPrivateGStreamer);

static const FloatSize s_holePunchDefaultFrameSize(1280, 720);

bool isMediaDiskCacheDisabled();

#ifndef GST_DISABLE_GST_DEBUG
class MediaLogObserver : public WebCoreLogObserver {
public:
    GstDebugCategory* debugCategory() const final
    {
        return webkit_media_player_debug;
    }
    bool shouldEmitLogMessage(const WTFLogChannel& channel) const final
    {
        auto name = StringView::fromLatin1(channel.name);
        return name.startsWith("Media"_s);
    }
};

MediaLogObserver& mediaLogObserverSingleton()
{
    static NeverDestroyed<MediaLogObserver> sharedInstance;
    return sharedInstance;
}
#endif // GST_DISABLE_GST_DEBUG

MediaPlayerPrivateGStreamer::MediaPlayerPrivateGStreamer(MediaPlayer& player)
    : m_notifier(MainThreadNotifier<MainThreadNotification>::create())
    , m_player(player)
    , m_referrer(player.referrer())
    , m_cachedDuration(MediaTime::invalidTime())
    , m_timeOfOverlappingSeek(MediaTime::invalidTime())
    , m_fillTimer(*this, &MediaPlayerPrivateGStreamer::fillTimerFired)
    , m_maxTimeLoaded(MediaTime::zeroTime())
    , m_preload(player.preload())
    , m_maxTimeLoadedAtLastDidLoadingProgress(MediaTime::zeroTime())
    , m_drawTimer(RunLoop::mainSingleton(), "MediaPlayerPrivateGStreamer::DrawTimer"_s, this, &MediaPlayerPrivateGStreamer::repaint)
    , m_eosTimerHandler(RunLoop::mainSingleton(), "MediaPlayerPrivateGStreamer::EOSTimer"_s, this, &MediaPlayerPrivateGStreamer::eosTimerFired)
#if !RELEASE_LOG_DISABLED
    , m_logger(player.mediaPlayerLogger())
    , m_logIdentifier(player.mediaPlayerLogIdentifier())
#endif
    , m_startTime(MediaTime::invalidTime())
    , m_loader(player.mediaResourceLoader())
{

#if !RELEASE_LOG_DISABLED && !defined(GST_DISABLE_GST_DEBUG)
    // MediaPlayer relies on the Document logger, so to prevent duplicate messages in case
    // more than one MediaPlayer is created, we register a single observer.
    if (auto player = m_player.get()) {
        auto& logObserver = mediaLogObserverSingleton();
        logObserver.addWatch(player->mediaPlayerLogger());
    }
#endif

#if USE(GLIB)
    m_eosTimerHandler.setPriority(G_PRIORITY_DEFAULT_IDLE);
#endif
    m_isPlayerShuttingDown.store(false);

    if (player.isGStreamerHolePunchingEnabled()) {
        lazyInitialize(m_quirksManagerForTesting, GStreamerQuirksManager::createForTesting());
        m_quirksManagerForTesting->setHolePunchEnabledForTesting(true);
    }

    ensureGStreamerInitialized();
    m_audioSink = createAudioSink();
}

MediaPlayerPrivateGStreamer::~MediaPlayerPrivateGStreamer()
{
    tearDown(true);
}

void MediaPlayerPrivateGStreamer::tearDown(bool clearMediaPlayer)
{
    GST_DEBUG_OBJECT(pipeline(), "Disposing player");
    m_isPlayerShuttingDown.store(true);

#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Stop);
#endif

    updateVideoSinkStatistics();

    m_sinkTaskQueue.startAborting();

    m_audioTracks.clear();
    m_videoTracks.clear();
    m_textTracks.clear();
    {
        Locker locker { m_decoderConfigurationLock };
        m_codecProbes.clear();
    }

    if (m_fillTimer.isActive())
        m_fillTimer.stop();

    if (m_eosTimerHandler.isActive())
        m_eosTimerHandler.stop();

    if (m_videoSink) {
        GRefPtr<GstPad> videoSinkPad = adoptGRef(gst_element_get_static_pad(m_videoSink.get(), "sink"));
        g_signal_handlers_disconnect_matched(videoSinkPad.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);
    }

#if USE(GSTREAMER_GL)
    if (m_videoDecoderPlatform == GstVideoDecoderPlatform::Video4Linux)
        flushCurrentBuffer();
#endif

    if (m_videoSink)
        g_signal_handlers_disconnect_matched(m_videoSink.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);

    // This will release the GStreamer thread from m_drawCondition in non AC mode in case there's an ongoing triggerRepaint call
    // waiting there, and ensure that any triggerRepaint call reaching the lock won't wait on m_drawCondition.
    cancelRepaint(true);

#if ENABLE(ENCRYPTED_MEDIA)
    {
        Locker cdmAttachmentLocker { m_cdmAttachmentLock };
        m_cdmAttachmentCondition.notifyAll();
    }
#endif

    // The change to GST_STATE_NULL state is always synchronous. So after this gets executed we don't need to worry
    // about handlers running in the GStreamer thread.
    if (m_pipeline) {
        unregisterPipeline(m_originalPipelineName);
        willSetPipelineToNull();
        gst_element_set_state(m_pipeline.get(), GST_STATE_NULL);

        GRefPtr bus = adoptGRef(gst_pipeline_get_bus(GST_PIPELINE(m_pipeline.get())));
        gst_bus_disable_sync_message_emission(bus.get());
        disconnectSimpleBusMessageCallback(m_pipeline.get());
        g_signal_handlers_disconnect_matched(m_pipeline.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);

        m_source = nullptr;
        resetDataFlowSuspension();

        cancelLoopIteration();
        uninstallVideoSinkStatsProbe();
        m_audioSinkLoopProbe = nullptr;
        m_videoSink = nullptr;
        m_audioSink = nullptr;
        m_textSink = nullptr;
        m_pipeline = nullptr;
    }

    if (!clearMediaPlayer)
        return;

    mediaPlayerWillBeDestroyed();
    m_player = nullptr;
    if (m_notifier->isValid())
        m_notifier->invalidate();

#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Destroy);
#endif
}

bool MediaPlayerPrivateGStreamer::isAvailable()
{
    return true;
}

class MediaPlayerFactoryGStreamer final : public MediaPlayerFactory {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(MediaPlayerFactoryGStreamer);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaPlayerFactoryGStreamer);
private:
    MediaPlayerEnums::MediaEngineIdentifier identifier() const final { return MediaPlayerEnums::MediaEngineIdentifier::GStreamer; };

    Ref<MediaPlayerPrivateInterface> createMediaEnginePlayer(MediaPlayer& player) const final
    {
        return adoptRef(*new MediaPlayerPrivateGStreamer(player));
    }

    void getSupportedTypes(HashSet<String>& types) const final
    {
        return MediaPlayerPrivateGStreamer::getSupportedTypes(types);
    }

    MediaPlayer::SupportsType supportsTypeAndCodecs(const MediaEngineSupportParameters& parameters) const final
    {
        return MediaPlayerPrivateGStreamer::supportsType(parameters);
    }

    bool supportsKeySystem(const String& keySystem, const String& mimeType) const final
    {
        return MediaPlayerPrivateGStreamer::supportsKeySystem(keySystem, mimeType);
    }
};

void MediaPlayerPrivateGStreamer::registerMediaEngine(MediaEngineRegistrar registrar)
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        GST_DEBUG_CATEGORY_INIT(webkit_media_player_debug, "webkitmediaplayer", 0, "WebKit media player");
    });
    registrar(makeUnique<MediaPlayerFactoryGStreamer>());
}

void MediaPlayerPrivateGStreamer::mediaPlayerWillBeDestroyed()
{
    GST_DEBUG_OBJECT(m_pipeline.get(), "Parent MediaPlayer is about to be destroyed");
#if !RELEASE_LOG_DISABLED && !defined(GST_DISABLE_GST_DEBUG)
    if (auto player = m_player.get()) {
        auto& logObserver = mediaLogObserverSingleton();
        logObserver.removeWatch(player->mediaPlayerLogger());
    }
#endif
}

void MediaPlayerPrivateGStreamer::load(const String& urlString)
{
    URL url { urlString.impl() };
    if (url.protocolIsAbout()) {
        loadingFailed(MediaPlayer::NetworkState::FormatError, MediaPlayer::ReadyState::HaveNothing, true);
        return;
    }

    if (!isProtocolAllowed(url)) {
        loadingFailed(MediaPlayer::NetworkState::FormatError, MediaPlayer::ReadyState::HaveNothing, true);
        return;
    }

    if (!ensureGStreamerInitialized()) {
        loadingFailed(MediaPlayer::NetworkState::FormatError, MediaPlayer::ReadyState::HaveNothing, true);
        return;
    }
    static uint64_t registeredSchemesGeneration { 0 }; // load() is main-thread only.
    if (auto generation = LegacySchemeRegistry::urlSchemesHandledBySchemeHandlerGeneration(); generation != registeredSchemesGeneration) {
        registeredSchemesGeneration = generation;
        webKitWebSrcRefreshUriProtocols();
    }

    RefPtr player = m_player.get();
    if (!player) {
        loadingFailed(MediaPlayer::NetworkState::FormatError, MediaPlayer::ReadyState::HaveNothing, true);
        return;
    }

    resetVideoSinkStatistics();

    registerWebKitGStreamerElements();

    if (!m_pipeline)
        createGSTPlayBin(url);
    syncOnClock(true);
    if (m_fillTimer.isActive())
        m_fillTimer.stop();

    ASSERT(m_pipeline);
    setPlaybinURL(url);
    setViewportVisibility(player->viewportVisibility());

    GST_DEBUG_OBJECT(pipeline(), "preload: %s", convertEnumerationToString(m_preload));
    if (m_preload == MediaPlayer::Preload::None && !isMediaSource()) {
        GST_INFO_OBJECT(pipeline(), "Delaying load.");
        m_isDelayingLoad = true;
    }

    // Reset network and ready states. Those will be set properly once the pipeline pre-rolled.
    // Those states are managed directly by the MSE player sub-class.
    if (!isMediaSource()) {
        m_networkState = m_isDelayingLoad ? MediaPlayer::NetworkState::Idle : MediaPlayer::NetworkState::Loading;
        player->networkStateChanged();
        m_readyState = MediaPlayer::ReadyState::HaveNothing;
        player->readyStateChanged();
    }

    m_areVolumeAndMuteInitialized = false;
    m_isEndReached = false;
    m_isCachedPositionValid = false;
    m_cachedDuration = MediaTime::invalidTime();
    m_isSeeking = false;
    m_isSeekPending = false;
    m_seekTarget = { };
    resetDataFlowSuspension();

#if ENABLE(ENCRYPTED_MEDIA)
    if (m_cdmContext)
        gst_element_set_context(GST_ELEMENT(m_pipeline.get()), m_cdmContext.get());
#endif

    if (!m_isDelayingLoad)
        commitLoad();
}

#if ENABLE(MEDIA_SOURCE)
void MediaPlayerPrivateGStreamer::load(const URL&, const LoadOptions&, MediaSourcePrivateClient&)
{
    // Properly fail so the global MediaPlayer tries to fallback to the next MediaPlayerPrivate.
    m_networkState = MediaPlayer::NetworkState::FormatError;
    if (RefPtr player = m_player.get())
        player->networkStateChanged();
}
#endif

#if ENABLE(MEDIA_STREAM)
void MediaPlayerPrivateGStreamer::load(MediaStreamPrivate& stream)
{
    m_streamPrivate = &stream;
    load(makeString("mediastream://"_s, stream.id()));
    syncOnClock(false);

    if (RefPtr player = m_player.get())
        player->play();
}
#endif

void MediaPlayerPrivateGStreamer::cancelLoad()
{
    GST_DEBUG_OBJECT(pipeline(), "cancelLoad() requested");
    if (m_networkState < MediaPlayer::NetworkState::Loading || m_networkState == MediaPlayer::NetworkState::Loaded)
        return;

    GST_DEBUG_OBJECT(pipeline(), "Setting pipeline to READY state");
    if (m_pipeline)
        changePipelineState(GST_STATE_READY);
}

void MediaPlayerPrivateGStreamer::prepareToPlay()
{
    GST_DEBUG_OBJECT(pipeline(), "Prepare to play");
    m_preload = MediaPlayer::Preload::Auto;
    if (m_isDelayingLoad) {
        m_isDelayingLoad = false;
        commitLoad();
    }
}

bool MediaPlayerPrivateGStreamer::isPipelineWaitingPreroll(GstState current, GstState pending, GstStateChangeReturn change) const
{
    return change == GST_STATE_CHANGE_ASYNC && current == GST_STATE_PAUSED && pending >= GST_STATE_PAUSED;
}

bool MediaPlayerPrivateGStreamer::isPipelineWaitingPreroll() const
{
    if (!m_pipeline)
        return true;
    GstState current, pending;
    GstStateChangeReturn change = gst_element_get_state(m_pipeline.get(), &current, &pending, 0);
    return isPipelineWaitingPreroll(current, pending, change);
}

void MediaPlayerPrivateGStreamer::play()
{
    GST_DEBUG_OBJECT(pipeline(), "Processing playback request");
    m_isPausedByClient = false;
    if (isMediaStreamPlayer()) {
        m_pausedTime.reset();
        if (m_startTime.isInvalid())
            m_startTime = MediaTime::createWithDouble(MonotonicTime::now().secondsSinceEpoch().value());
    }

    if (!m_playbackRate) {
        if (m_playbackRatePausedState == PlaybackRatePausedState::InitiallyPaused
            || m_playbackRatePausedState == PlaybackRatePausedState::ManuallyPaused
            || m_playbackRatePausedState == PlaybackRatePausedState::BufferingPaused)
            m_playbackRatePausedState = PlaybackRatePausedState::RatePaused;
        return;
    }

    if (isPipelineWaitingPreroll()) {
        GST_DEBUG_OBJECT(pipeline(), "pipeline is waiting preroll (after seek or flush), let's delay moving the pipeline to playing right now");
        m_playbackRatePausedState = PlaybackRatePausedState::ShouldMoveToPlaying;
        return;
    }

    auto result = changePipelineState(GST_STATE_PLAYING);
    if (result == ChangePipelineStateResult::Ok || result == ChangePipelineStateResult::SavedUntilResume) {
        m_isEndReached = false;
        m_isDelayingLoad = false;
        m_preload = MediaPlayer::Preload::Auto;
        GST_INFO_OBJECT(pipeline(), "Play%s", (result == ChangePipelineStateResult::Ok) ? "" : " (state change saved due to suspend)");
#if ENABLE(MEDIA_TELEMETRY)
        MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Play);
#endif
        RefPtr player = m_player.get();
        if (player) {
            if (isSeamlessSeekingEnabled() && !m_initialSegmentSeekDone)
                primeInitialSegmentSeek();
            else
                updateDownloadBufferingFlag();
        }
    } else
        loadingFailed(MediaPlayer::NetworkState::Empty);
}

void MediaPlayerPrivateGStreamer::pause()
{
    if (isMediaStreamPlayer())
        m_pausedTime = currentTime();

    m_isPausedByClient = true;
    m_playbackRatePausedState = PlaybackRatePausedState::ManuallyPaused;
    GstState currentState, pendingState;
    gst_element_get_state(m_pipeline.get(), &currentState, &pendingState, 0);
    if (currentState < GST_STATE_PAUSED && pendingState <= GST_STATE_PAUSED)
        return;

    GST_DEBUG_OBJECT(pipeline(), "Pausing");
    auto result = changePipelineState(GST_STATE_PAUSED);
    if (result == ChangePipelineStateResult::Ok) {
        GST_INFO_OBJECT(pipeline(), "Pause");
#if ENABLE(MEDIA_TELEMETRY)
        MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Pause);
#endif
    } else if (result == ChangePipelineStateResult::Failed) {
        loadingFailed(MediaPlayer::NetworkState::Empty);
        return;
    }

    // The buffering policy can change before pause() is called, e.g. when a playing element is removed from
    // the document. If the pipeline was already paused (buffering), no state change will reach updateStates().
    suspendDataFlowIfNeeded();
}

bool MediaPlayerPrivateGStreamer::paused() const
{
    if (!m_pipeline)
        return true;

    if (m_isEndReached) {
        GST_DEBUG_OBJECT(pipeline(), "Ignoring pause at EOS");
        return true;
    }

    if (m_playbackRatePausedState == PlaybackRatePausedState::RatePaused
        || m_playbackRatePausedState == PlaybackRatePausedState::ShouldMoveToPlaying
        || m_playbackRatePausedState == PlaybackRatePausedState::BufferingPaused) {
        GST_DEBUG_OBJECT(pipeline(), "Playback rate is 0 or paused for buffering, simulating PAUSED state");
        return false;
    }

    // For debug mode (either GStreamer of WebKit) we make some extra check to ensure there is no desynchronization
    // between pipeline and player. In the case of media stream, we just return the result of the pipeline as there are
    // nuances regarding the prerolling creating some regressions in the tests.
#if !defined(GST_DISABLE_GST_DEBUG) || !defined(NDEBUG) || ENABLE(MEDIA_STREAM)
    GstState state, pending;
    auto stateChange = gst_element_get_state(m_pipeline.get(), &state, &pending, 0);
    bool isPipelinePaused = state <= GST_STATE_PAUSED;

    if (isMediaStreamPlayer())
        return isPipelinePaused;

#if !defined(GST_DISABLE_GST_DEBUG) || !defined(NDEBUG)
    if (!isPipelineWaitingPreroll(state, pending, stateChange) && isPipelinePaused != !m_isPipelinePlaying
        && (stateChange == GST_STATE_CHANGE_SUCCESS || stateChange == GST_STATE_CHANGE_NO_PREROLL)) {
        GST_WARNING_OBJECT(pipeline(), "states are not synchronized, player paused %s, pipeline paused %s. Current state is %s with %s pending",
            boolForPrinting(!m_isPipelinePlaying), boolForPrinting(isPipelinePaused),
            gst_state_get_name(state), gst_state_get_name(pending));
        ASSERT_NOT_REACHED_WITH_MESSAGE("pipeline and player states are not synchronized");
    }
#else
    UNUSED_VARIABLE(stateChange);
#endif
#endif

    GST_DEBUG_OBJECT(pipeline(), "paused %s", boolForPrinting(!m_isPipelinePlaying));
    return !m_isPipelinePlaying;
}

static bool isPurgeableBufferingPolicy(MediaPlayer::BufferingPolicy policy)
{
    return policy == MediaPlayer::BufferingPolicy::MakeResourcesPurgeable || policy == MediaPlayer::BufferingPolicy::PurgeResources;
}

void MediaPlayerPrivateGStreamer::setBufferingPolicy(MediaPlayer::BufferingPolicy bufferingPolicy)
{
    bool wasPurgeable = isPurgeableBufferingPolicy(m_bufferingPolicy);
    m_bufferingPolicy = bufferingPolicy;

    bool isPurgeable = isPurgeableBufferingPolicy(bufferingPolicy);
    if (isPurgeable == wasPurgeable || isMediaStreamPlayer())
        return;

    GST_DEBUG_OBJECT(pipeline(), "Buffering policy changed to %s", makeUTF8CString(convertEnumerationToString(bufferingPolicy)));
    if (isPurgeable) {
        // The policy can arrive while the pipeline is still playing, seeking or prerolling. In that case the
        // suspension is deferred until pause(), the end of the seek or the next state change.
        m_isDataFlowSuspensionPending = true;
        suspendDataFlowIfNeeded();
    } else {
        m_isDataFlowSuspensionPending = false;
        resumeDataFlow(RestorePosition::Yes);
    }

}

bool MediaPlayerPrivateGStreamer::doSeek(const SeekTarget& target, float rate, bool isSegment)
{
    RefPtr player = m_player.get();
    if (!player)
        return false;

    // Default values for rate >= 0.
    MediaTime startTime = target.time, endTime = MediaTime::invalidTime();

    if (rate < 0) {
        startTime = MediaTime::zeroTime();
        // If we are at beginning of media, start from the end to avoid immediate EOS.
        endTime = target.time <= MediaTime::zeroTime() ? duration() : target.time;
    }

    if (!rate)
        rate = 1.0;

    cancelLoopIteration();

    if (m_hasWebKitWebSrcSentEOS && m_downloadBuffer) {
        GST_DEBUG_OBJECT(pipeline(), "Setting high-percent=0 on GstDownloadBuffer to force 100%% buffered reporting");
        g_object_set(m_downloadBuffer.get(), "high-percent", 0, nullptr);
    }

    GstSeekFlags flag;
    if (m_isInitialPrimingSeekPending)
        flag = static_cast<GstSeekFlags>(GST_SEEK_FLAG_SEGMENT | GST_SEEK_FLAG_FLUSH);
    else {
        flag = (player->isLooping() && isSegment) ? GST_SEEK_FLAG_SEGMENT : GST_SEEK_FLAG_FLUSH;
        if (paused() && !m_isEndReached && player->isLooping()) {
            GST_DEBUG_OBJECT(pipeline(), "Segment non-flushing seek attempt not supported on a paused pipeline, enabling flush");
            m_isSegmentSeekAllowed = false;
            flag = GST_SEEK_FLAG_FLUSH;
        }
    }
    auto seekFlags = static_cast<GstSeekFlags>(flag | GST_SEEK_FLAG_ACCURATE);

    // Seeking towards the end is not well supported in oggdemux, sometimes it receives EOS
    // while trying to retrieve a chain and thus disables seeking in push mode.
    if (rate >= 0 && startTime == duration() && m_containerType == ContainerType::Ogg) {
        GST_DEBUG_OBJECT(pipeline(), "Seek requested at duration for ogg media, triggering EOS handler");
        didEnd();
        return false;
    }

    // Stream mode. Seek will automatically deplete buffer level, so we always want to pause the pipeline and wait until the
    // buffer is replenished. But we don't want this behaviour on immediate seeks that only change the playback rate.
    // We restrict this behaviour to protocols that use NetworkProcess.
    if (!player->isLooping() && !m_downloadBuffer && !m_isChangingRate && m_url.protocolIsInHTTPFamily() && currentTime() != startTime) {
        GST_DEBUG_OBJECT(pipeline(), "[Buffering] Pausing pipeline, resetting buffering level to 0 and forcing m_isBuffering true before seeking on stream mode");

        auto& quirksManager = GStreamerQuirksManager::singleton();
        if (quirksManager.isEnabled())
            quirksManager.resetBufferingPercentage(this, 0);

        // Make sure that m_isBuffering is set to true, so that when buffering completes it's set to false again and playback resumes.
        updateBufferingStatus(GST_BUFFERING_STREAM, 0.0, true, false);
        changePipelineState(GST_STATE_PAUSED);
    }

    auto seekStart = toGstClockTime(startTime);
    auto seekStop = toGstClockTime(endTime);
    GRefPtr event = adoptGRef(gst_event_new_seek(rate, GST_FORMAT_TIME, seekFlags, GST_SEEK_TYPE_SET, seekStart, GST_SEEK_TYPE_SET, seekStop));

    GST_DEBUG_OBJECT(pipeline(), "[Seek] Performing actual seek to %" GST_TIMEP_FORMAT " (endTime: %" GST_TIMEP_FORMAT ") at rate %f", &seekStart, &seekStop, rate);

    auto result = gst_element_send_event(m_pipeline.get(), event.leakRef());
    if (isSegment || !isSeamlessSeekingEnabled() || !result)
        return result;

    GST_DEBUG_OBJECT(m_pipeline.get(), "Resuming segment playback");
    seekFlags = static_cast<GstSeekFlags>(GST_SEEK_FLAG_SEGMENT | GST_SEEK_FLAG_ACCURATE);
    return gst_element_send_event(m_pipeline.get(), gst_event_new_seek(rate, GST_FORMAT_TIME, seekFlags, GST_SEEK_TYPE_SET, seekStart, GST_SEEK_TYPE_SET, seekStop));
}

void MediaPlayerPrivateGStreamer::primeInitialSegmentSeek()
{
    // Switch the pipeline into segment mode once, so SEGMENT_DONE is posted at the loop point. Issue it
    // as a flushing segment seek at preroll, before playback data accumulates between the demuxer and the
    // sinks: a non-flushing seek here would let that queued data render before the restarted segment,
    // replaying the opening of the clip.
    m_initialSegmentSeekDone = true;
    m_isInitialPrimingSeekPending = true;
    doSeek(SeekTarget { playbackPosition() }, m_playbackRate, true);
    m_isInitialPrimingSeekPending = false;
}

void MediaPlayerPrivateGStreamer::queueLoopIteration()
{
    auto flags = static_cast<GstSeekFlags>(GST_SEEK_FLAG_SEGMENT | GST_SEEK_FLAG_ACCURATE);
    GRefPtr event = adoptGRef(gst_event_new_seek(m_playbackRate, GST_FORMAT_TIME, flags, GST_SEEK_TYPE_SET, 0, GST_SEEK_TYPE_SET, GST_CLOCK_TIME_NONE));
    auto seqnum = gst_event_get_seqnum(event.get());

    GST_DEBUG_OBJECT(pipeline(), "Queueing the next loop iteration behind the buffered tail, seqnum %u", seqnum);
    if (gst_element_send_event(m_pipeline.get(), event.leakRef())) {
        m_queuedLoopIterationSeqnums.append(seqnum);
        return;
    }

    GST_WARNING_OBJECT(pipeline(), "Queueing the next loop iteration failed");
    didEnd();
}

void MediaPlayerPrivateGStreamer::handleSegmentDone()
{
    RefPtr player = m_player;
    if (!player || !player->isLooping())
        return;

    GST_DEBUG_OBJECT(pipeline(), "Handling segment-done message");
    if (m_playbackRate < 0) {
        didEnd();
        return;
    }

    // A non-flushing segment seek is only supported on a playing pipeline.
    GstState state, pending;
    gst_element_get_state(m_pipeline.get(), &state, &pending, 0);
    if (state != GST_STATE_PLAYING || pending != GST_STATE_VOID_PENDING) {
        GST_DEBUG_OBJECT(pipeline(), "Not playing, deferring the next loop iteration");
        m_isLoopIterationDeferred = true;
        return;
    }
    queueLoopIteration();
}

void MediaPlayerPrivateGStreamer::segmentReachedSink(uint32_t seqnum, GstClockTime runningTime)
{
    if (!m_queuedLoopIterationSeqnums.removeFirst(seqnum))
        return;

    GST_DEBUG_OBJECT(pipeline(), "Next loop iteration starts at running time %" GST_TIME_FORMAT, GST_TIME_ARGS(runningTime));
    m_loopWrapRunningTimes.append(runningTime);
    if (m_loopWrapRunningTimes.size() == 1)
        scheduleLoopWrap();
}

void MediaPlayerPrivateGStreamer::unscheduleLoopWrap()
{
    if (auto clockId = std::exchange(m_loopWrapClockId, nullptr))
        gst_clock_id_unschedule(clockId.get());
}

void MediaPlayerPrivateGStreamer::cancelLoopIteration()
{
    m_queuedLoopIterationSeqnums.clear();
    m_isLoopIterationDeferred = false;
    m_loopWrapRunningTimes.clear();
    unscheduleLoopWrap();
}

std::optional<GstClockTime> MediaPlayerPrivateGStreamer::loopWrapClockTime() const
{
    if (m_loopWrapRunningTimes.isEmpty())
        return std::nullopt;

    // The base time is only valid while playing; reaching PLAYING again reschedules the wrap.
    GstState state, pending;
    gst_element_get_state(m_pipeline.get(), &state, &pending, 0);
    if (state != GST_STATE_PLAYING || pending != GST_STATE_VOID_PENDING)
        return std::nullopt;

    return gst_element_get_base_time(m_pipeline.get()) + m_loopWrapRunningTimes.first() + m_loopWrapLatency;
}

bool MediaPlayerPrivateGStreamer::isLoopWrapDue() const
{
    auto wrapTime = loopWrapClockTime();
    if (!wrapTime)
        return false;

    GRefPtr clock = adoptGRef(gst_element_get_clock(m_pipeline.get()));
    return !clock || gst_clock_get_time(clock.get()) >= *wrapTime;
}

void MediaPlayerPrivateGStreamer::scheduleLoopWrap()
{
    unscheduleLoopWrap();

    m_loopWrapLatency = 0;
    GRefPtr query = adoptGRef(gst_query_new_latency());
    if (gst_element_query(m_pipeline.get(), query.get()))
        gst_query_parse_latency(query.get(), nullptr, &m_loopWrapLatency, nullptr);

    auto wrapTime = loopWrapClockTime();
    if (!wrapTime)
        return;

    if (isLoopWrapDue()) {
        GST_DEBUG_OBJECT(pipeline(), "Current loop iteration ended, reporting it");
        m_loopWrapRunningTimes.removeFirst();
        m_isReportingLoopWrap = true;
        didEnd();
        m_isReportingLoopWrap = false;
        scheduleLoopWrap();
        return;
    }

    GRefPtr clock = adoptGRef(gst_element_get_clock(m_pipeline.get()));
    m_loopWrapClockId = adoptGRef(static_cast<GstClockEntry*>(gst_clock_new_single_shot_id(clock.get(), *wrapTime)));
    gst_clock_id_wait_async(m_loopWrapClockId.get(), [](GstClock*, GstClockTime, GstClockID id, gpointer userData) -> gboolean {
        callOnMainThread([weakThis = *static_cast<ThreadSafeWeakPtr<MediaPlayerPrivateGStreamer>*>(userData), id = GRefPtr { static_cast<GstClockEntry*>(id) }] {
            RefPtr self = weakThis;
            if (self && id == self->m_loopWrapClockId)
                self->scheduleLoopWrap();
        });
        return TRUE;
    }, new ThreadSafeWeakPtr<MediaPlayerPrivateGStreamer> { *this }, [](gpointer userData) {
        delete static_cast<ThreadSafeWeakPtr<MediaPlayerPrivateGStreamer>*>(userData);
    });
}

Ref<MediaTimePromise> MediaPlayerPrivateGStreamer::seekToTarget(const SeekTarget& inTarget)
{
    if (auto previousSeekPromise = std::exchange(m_seekPromise, std::nullopt))
        previousSeekPromise->reject(PlatformMediaError::Cancelled);

    if (!m_pipeline || m_didErrorOccur || isMediaStreamPlayer())
        return MediaTimePromise::createAndReject(PlatformMediaError::Cancelled);

    if (m_isReportingLoopWrap && inTarget.time == MediaTime::zeroTime()) {
        GST_DEBUG_OBJECT(pipeline(), "[Seek] Loop restart, the next iteration is already playing");
        m_isEndReached = false;
        invalidateCachedPosition();
        return MediaTimePromise::createAndResolve(inTarget.time);
    }

    GST_INFO_OBJECT(pipeline(), "[Seek] seek attempt to %s", toString(inTarget.time));

    // The seek requested by the client restores the position, so resuming only needs to stop flushing the source.
    bool wasDataFlowSuspended = m_dataFlowSuspended;
    if (wasDataFlowSuspended)
        resumeDataFlow(RestorePosition::No);

    // Avoid useless seeking. After a data flow suspension, the flushing seek is needed even to the same position.
    if (inTarget.time == currentTime() && !wasDataFlowSuspended) {
        GST_DEBUG_OBJECT(pipeline(), "[Seek] Already at requested position. Aborting.");
        return MediaTimePromise::createAndResolve(inTarget.time);
    }

    if (m_isLiveStream.value_or(false)) {
        // A live stream can't move its playback position, but per the seek algorithm the seek still
        // completes at the current position.
        GST_DEBUG_OBJECT(pipeline(), "[Seek] Live stream seek unhandled");
        return MediaTimePromise::createAndResolve(currentTime());
    }

    RefPtr player = m_player.get();
    if (!player) {
        GST_DEBUG_OBJECT(pipeline(), "[Seek] m_player is nullptr");
        return MediaTimePromise::createAndReject(PlatformMediaError::Cancelled);
    }

    auto target = inTarget;
    target.time = std::min(inTarget.time, maxTimeSeekable());
    GST_INFO_OBJECT(pipeline(), "[Seek] seeking to %s", toString(target.time));
#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::SeekStart, makeString(toString(playbackPosition()), "->"_s, toString(target.time)));
#endif

    m_seekPromise.emplace(PlatformMediaError::Cancelled);
    Ref promise = m_seekPromise->promise();

    if (!isSeamlessSeekingEnabled() && m_isSeeking) {
        if (m_seekTarget.time == target.time) {
            // Nothing new to seek to, we continue current seek.
            return promise;
        }
        m_timeOfOverlappingSeek = target.time;
        if (m_isSeekPending) {
            GST_DEBUG_OBJECT(pipeline(), "[Seek] A seek is pending already, letting it finish");
            m_seekTarget = target;
            return promise;
        }
    }

    if (!prepareSeek(target, wasDataFlowSuspended ? IsResumingDataFlow::Yes : IsResumingDataFlow::No)) {
        // prepareSeek() may have completed the seek by reaching EOS (Ogg seek-to-duration handled in
        // doSeek()), in which case didEnd() -> finishSeek() already resolved and cleared m_seekPromise.
        // Otherwise the pipeline genuinely couldn't perform the seek: reject with a real error rather
        // than Cancelled so it isn't mistaken for a superseded/aborted seek.
        if (auto seekPromise = std::exchange(m_seekPromise, std::nullopt)) {
            m_isSeeking = false;
            seekPromise->reject(PlatformMediaError::InvalidState);
        }
    }
    return promise;
}

bool MediaPlayerPrivateGStreamer::prepareSeek(const SeekTarget& target, IsResumingDataFlow isResumingDataFlow)
{
    RefPtr player = m_player.get();
    if (!player) {
        GST_DEBUG_OBJECT(pipeline(), "[Seek] m_player is nullptr");
        return false;
    }

    GstState state;
    GstStateChangeReturn getStateResult = gst_element_get_state(m_pipeline.get(), &state, nullptr, 0);
    if (getStateResult == GST_STATE_CHANGE_FAILURE || getStateResult == GST_STATE_CHANGE_NO_PREROLL) {
        GST_DEBUG_OBJECT(pipeline(), "[Seek] cannot seek, current state change is %s", gst_state_change_return_get_name(getStateResult));
        return false;
    }

    // Mark the seek as in-flight before issuing it: doSeek() may synchronously reach EOS (the Ogg
    // seek-to-duration workaround), which calls didEnd() -> finishSeek(), and finishSeek() needs
    // m_isSeeking set (and m_seekTarget) to complete the seek promise.
    m_isSeeking = true;
    m_seekTarget = target;

    // When resuming from a data flow suspension, the sinks lost their preroll in the flush, so the state change is ASYNC.
    // The pipeline had prerolled before being suspended and can be seeked right away. Waiting for a new preroll instead
    // would never end when the demuxer pulls from the source, because FLUSH_STOP doesn't restart the demuxer's task.
    bool shouldWaitForPreroll = getStateResult == GST_STATE_CHANGE_ASYNC && isResumingDataFlow == IsResumingDataFlow::No;
    if (shouldWaitForPreroll || state < GST_STATE_PAUSED || m_isEndReached) {
        m_isSeekPending = true;
        if (m_isEndReached && (!player->isLooping() || !isSeamlessSeekingEnabled())) {
            GST_DEBUG_OBJECT(pipeline(), "[Seek] reset pipeline");
            m_shouldResetPipeline = true;
            if (changePipelineState(GST_STATE_PAUSED) == ChangePipelineStateResult::Failed) {
                loadingFailed(MediaPlayer::NetworkState::Empty);
                return false;
            }
        }
    } else {
        // We can seek now.
        if (!doSeek(target, player->rate())) {
            GST_DEBUG_OBJECT(pipeline(), "[Seek] seeking to %s failed", toString(target.time));
            return false;
        }
    }

    m_isEndReached = false;
    return true;
}

void MediaPlayerPrivateGStreamer::updatePlaybackRate()
{
    if (isMediaStreamPlayer() || !m_isChangingRate)
        return;

    GST_INFO_OBJECT(pipeline(), "Set playback rate to %f", m_playbackRate);

    // Mute the sound if the playback rate is negative or too extreme and audio pitch is not adjusted.
    bool mute = m_playbackRate <= 0 || (!m_shouldPreservePitch && (m_playbackRate < 0.8 || m_playbackRate > 2));

    GST_INFO_OBJECT(pipeline(), mute ? "Need to mute audio" : "Do not need to mute audio");

    if (m_lastPlaybackRate != m_playbackRate) {
        auto& quirksManager = GStreamerQuirksManager::singleton();
        const auto [processed, didInstantRateChange] = quirksManager.applyCustomInstantRateChange(
            m_isPipelinePlaying, isPipelineWaitingPreroll(), m_playbackRate, mute, pipeline());
        if (processed && didInstantRateChange)
                m_lastPlaybackRate = m_playbackRate;
        else if (doSeek(SeekTarget { playbackPosition() }, m_playbackRate)) {
            g_object_set(m_pipeline.get(), "mute", mute, nullptr);
            m_lastPlaybackRate = m_playbackRate;
        } else {
            GST_ERROR_OBJECT(pipeline(), "Set rate to %f failed", m_playbackRate);
            m_playbackRate = m_lastPlaybackRate;
        }
    }

    m_isChangingRate = false;
    if (RefPtr player = m_player.get())
        player->rateChanged();
}

MediaTime MediaPlayerPrivateGStreamer::duration() const
{
    if (isMediaStreamPlayer())
        return MediaTime::positiveInfiniteTime();

    GST_TRACE_OBJECT(pipeline(), "Cached duration: %s", m_cachedDuration.toString());
    if (m_cachedDuration.isValid())
        return m_cachedDuration;

    MediaTime duration = platformDuration();
    if (duration.isInvalid())
        return m_isLiveStream.value_or(true) ? MediaTime::positiveInfiniteTime() : MediaTime::zeroTime();

    m_cachedDuration = duration;

    return m_cachedDuration;
}

MediaTime MediaPlayerPrivateGStreamer::currentTime() const
{
    if (isMediaStreamPlayer()) {
        if (m_pausedTime)
            return *m_pausedTime;

        return MediaTime::createWithDouble(MonotonicTime::now().secondsSinceEpoch().value()) - m_startTime;
    }

    if (!m_pipeline)
        return MediaTime::zeroTime();

    GST_TRACE_OBJECT(pipeline(), "seeking: %s, seekTarget: %s", boolForPrinting(m_isSeeking), m_seekTarget.toString());
    if (m_isSeeking)
        return m_seekTarget.time;

    return playbackPosition();
}

void MediaPlayerPrivateGStreamer::setRate(float rate)
{
    if (!m_pipeline)
        return;
    RefPtr player = m_player.get();

    float rateClamped = clampTo(rate, -20.0, 20.0);
    if (rateClamped != rate)
        GST_WARNING_OBJECT(pipeline(), "Clamping original rate (%f) to [-20, 20] (%f), higher rates cause crashes", rate, rateClamped);

    GST_DEBUG_OBJECT(pipeline(), "Setting playback rate to %f", rateClamped);
    // Avoid useless playback rate update.
    if (m_playbackRate == rateClamped) {
        // And make sure that upper layers were notified if rate was set.

        if (!m_isChangingRate && player && player->rate() != m_playbackRate)
            player->rateChanged();
        return;
    }

    if (m_isLiveStream.value_or(false)) {
        // Notify upper layers that we cannot handle passed rate.
        m_isChangingRate = false;
        if (player)
            player->rateChanged();
        return;
    }

    m_playbackRate = rateClamped;
    m_isChangingRate = true;

    if (!rateClamped) {
        m_isChangingRate = false;
        if (m_playbackRatePausedState == PlaybackRatePausedState::Playing || m_playbackRatePausedState == PlaybackRatePausedState::ShouldMoveToPlaying) {
            m_playbackRatePausedState = PlaybackRatePausedState::RatePaused;
            updateStates();
        }
        if (m_currentState == GST_STATE_PLAYING && !m_playbackRate
            && m_playbackRatePausedState != PlaybackRatePausedState::RatePaused) {
            GST_INFO_OBJECT(pipeline(), "Pausing stream because of zero playback rate in setRate");
            m_playbackRatePausedState = PlaybackRatePausedState::RatePaused;
            changePipelineState(GST_STATE_PAUSED);
            updatePlaybackRate();
        }
        return;
    } else if (m_playbackRatePausedState == PlaybackRatePausedState::RatePaused) {
        m_playbackRatePausedState = PlaybackRatePausedState::ShouldMoveToPlaying;
        updateStates();
    }

    GstState state, pending;
    gst_element_get_state(m_pipeline.get(), &state, &pending, 0);
    if ((state != GST_STATE_PLAYING && state != GST_STATE_PAUSED)
        || (pending == GST_STATE_PAUSED))
        return;
    if (m_currentState == GST_STATE_PAUSED && m_playbackRate
        && m_playbackRatePausedState != PlaybackRatePausedState::Playing) {
        m_playbackRatePausedState = PlaybackRatePausedState::Playing;
        GST_INFO_OBJECT(pipeline(), "[Buffering] Restarting playback (because of resuming from zero playback rate) in setRate");
        changePipelineState(GST_STATE_PLAYING);
    }
    updatePlaybackRate();
}

double MediaPlayerPrivateGStreamer::rate() const
{
    return m_playbackRate;
}

void MediaPlayerPrivateGStreamer::setPreservesPitch(bool preservesPitch)
{
    GST_DEBUG_OBJECT(pipeline(), "Preserving audio pitch: %s", boolForPrinting(preservesPitch));
    m_shouldPreservePitch = preservesPitch;
}

void MediaPlayerPrivateGStreamer::setPreload(MediaPlayer::Preload preload)
{
    if (isMediaStreamPlayer())
        return;

    GST_DEBUG_OBJECT(pipeline(), "Setting preload to %s", convertEnumerationToString(preload));
    if (preload == MediaPlayer::Preload::Auto && m_isLiveStream.value_or(false))
        return;

    m_preload = preload;
    updateDownloadBufferingFlag();

    if (m_isDelayingLoad && m_preload != MediaPlayer::Preload::None) {
        m_isDelayingLoad = false;
        commitLoad();
    }
}

const PlatformTimeRanges& MediaPlayerPrivateGStreamer::buffered() const
{
    if (m_didErrorOccur || m_isLiveStream.value_or(false) || !m_pipeline)
        return PlatformTimeRanges::emptyRanges();

    MediaTime mediaDuration = duration();
    if (!mediaDuration || mediaDuration.isPositiveInfinite())
        return PlatformTimeRanges::emptyRanges();

    GRefPtr<GstQuery> query = adoptGRef(gst_query_new_buffering(GST_FORMAT_PERCENT));

    if (!gst_element_query(m_pipeline.get(), query.get()))
        return PlatformTimeRanges::emptyRanges();

    m_buffered.clear();
    unsigned numBufferingRanges = gst_query_get_n_buffering_ranges(query.get());
    for (unsigned index = 0; index < numBufferingRanges; index++) {
        gint64 rangeStart = 0, rangeStop = 0;
        if (gst_query_parse_nth_buffering_range(query.get(), index, &rangeStart, &rangeStop)) {
            uint64_t startTime = gst_util_uint64_scale_int_round(toGstUnsigned64Time(mediaDuration), rangeStart, GST_FORMAT_PERCENT_MAX);
            uint64_t stopTime = gst_util_uint64_scale_int_round(toGstUnsigned64Time(mediaDuration), rangeStop, GST_FORMAT_PERCENT_MAX);
            if (!GST_CLOCK_TIME_IS_VALID(startTime) || !GST_CLOCK_TIME_IS_VALID(stopTime))
                continue;
            m_buffered.add(MediaTime(startTime, GST_SECOND), MediaTime(stopTime, GST_SECOND));
        }
    }

    // Fallback to the more general maxTimeLoaded() if no range has been found.
    if (!m_buffered.length()) {
        MediaTime loaded = maxTimeLoaded();
        if (loaded > MediaTime::zeroTime())
            m_buffered.add(MediaTime::zeroTime(), loaded);
    }

    return m_buffered;
}

MediaTime MediaPlayerPrivateGStreamer::maxTimeSeekable() const
{
    GST_TRACE_OBJECT(pipeline(), "errorOccured: %s", boolForPrinting(m_didErrorOccur));
    if (m_didErrorOccur)
        return MediaTime::zeroTime();

    bool isLiveStream = m_isLiveStream.value_or(false);
    GST_TRACE_OBJECT(pipeline(), "isLiveStream: %s (has value %s)", boolForPrinting(isLiveStream), boolForPrinting(m_isLiveStream.has_value()));
    if (isLiveStream)
        return MediaTime::positiveInfiniteTime();

    if (isMediaStreamPlayer())
        return MediaTime::zeroTime();

    recalculateDurationIfNeeded();
    MediaTime duration = this->duration();
    GST_DEBUG_OBJECT(pipeline(), "maxTimeSeekable, duration: %s", toString(duration));
    // Infinite duration means live stream.
    if (duration.isPositiveInfinite())
        return MediaTime::zeroTime();

    return duration;
}

MediaTime MediaPlayerPrivateGStreamer::maxTimeLoaded() const
{
    if (m_didErrorOccur)
        return MediaTime::zeroTime();

    MediaTime loaded = m_maxTimeLoaded;
    if (m_isEndReached)
        loaded = duration();
    GST_LOG_OBJECT(pipeline(), "maxTimeLoaded: %s", toString(loaded));
    return loaded;
}

bool MediaPlayerPrivateGStreamer::didLoadingProgress() const
{
    if (m_didErrorOccur || m_loadingStalled)
        return false;

    if (WEBKIT_IS_WEB_SRC(m_source.get())) {
        GST_LOG_OBJECT(pipeline(), "Last network read position: %" G_GUINT64_FORMAT ", current: %" G_GUINT64_FORMAT, m_readPositionAtLastDidLoadingProgress, m_networkReadPosition);
        bool didLoadingProgress = m_readPositionAtLastDidLoadingProgress < m_networkReadPosition;
        m_readPositionAtLastDidLoadingProgress = m_networkReadPosition;
        GST_LOG_OBJECT(pipeline(), "didLoadingProgress: %s", boolForPrinting(didLoadingProgress));
        return didLoadingProgress;
    }

    if (!m_pipeline || !duration() || (!isMediaSource() && !totalBytes())) [[unlikely]]
        return false;

    MediaTime currentMaxTimeLoaded = maxTimeLoaded();
    bool didLoadingProgress = currentMaxTimeLoaded != m_maxTimeLoadedAtLastDidLoadingProgress;
    m_maxTimeLoadedAtLastDidLoadingProgress = currentMaxTimeLoaded;
    GST_LOG_OBJECT(pipeline(), "didLoadingProgress: %s", boolForPrinting(didLoadingProgress));
    return didLoadingProgress;
}

unsigned long long MediaPlayerPrivateGStreamer::totalBytes() const
{
    if (m_didErrorOccur || !m_source || m_isLiveStream.value_or(false) || isMediaStreamPlayer())
        return 0;

    if (m_totalBytes)
        return m_totalBytes;

    GstFormat fmt = GST_FORMAT_BYTES;
    gint64 length = 0;
    if (gst_element_query_duration(m_source.get(), fmt, &length)) {
        GST_INFO_OBJECT(pipeline(), "totalBytes %" G_GINT64_FORMAT, length);
        m_totalBytes = static_cast<unsigned long long>(length);
        m_isLiveStream = !length;
        return m_totalBytes;
    }

    // Fall back to querying the source pads manually. See also https://bugzilla.gnome.org/show_bug.cgi?id=638749
    GstIterator* iter = gst_element_iterate_src_pads(m_source.get());
    bool done = false;
    while (!done) {
        GValue item = G_VALUE_INIT;
        switch (gst_iterator_next(iter, &item)) {
        case GST_ITERATOR_OK: {
            GstPad* pad = static_cast<GstPad*>(g_value_get_object(&item));
            gint64 padLength = 0;
            if (gst_pad_query_duration(pad, fmt, &padLength) && padLength > length)
                length = padLength;
            break;
        }
        case GST_ITERATOR_RESYNC:
            gst_iterator_resync(iter);
            break;
        case GST_ITERATOR_ERROR:
            [[fallthrough]];
        case GST_ITERATOR_DONE:
            done = true;
            break;
        }

        g_value_unset(&item);
    }

    gst_iterator_free(iter);

    GST_INFO_OBJECT(pipeline(), "totalBytes %" G_GINT64_FORMAT, length);
    m_totalBytes = static_cast<unsigned long long>(length);
    m_isLiveStream = !length;
    return m_totalBytes;
}

std::optional<bool> MediaPlayerPrivateGStreamer::isCrossOrigin(const SecurityOrigin& origin) const
{
    if (WEBKIT_IS_WEB_SRC(m_source.get()))
        return webKitSrcIsCrossOrigin(WEBKIT_WEB_SRC(m_source.get()), origin);
    return false;
}

void MediaPlayerPrivateGStreamer::simulateAudioInterruption()
{
    GstMessage* message = gst_message_new_request_state(GST_OBJECT(m_pipeline.get()), GST_STATE_PAUSED);
    gst_element_post_message(m_pipeline.get(), message);
}

#if ENABLE(WEB_AUDIO)
void MediaPlayerPrivateGStreamer::ensureAudioSourceProvider()
{
    if (!m_audioSourceProvider)
        lazyInitialize(m_audioSourceProvider, AudioSourceProviderGStreamer::create());
}

AudioSourceProvider* MediaPlayerPrivateGStreamer::audioSourceProvider()
{
    ensureAudioSourceProvider();
    return m_audioSourceProvider.get();
}
#endif

void MediaPlayerPrivateGStreamer::durationChanged()
{
    MediaTime previousDuration = duration();
    m_cachedDuration = MediaTime::invalidTime();

    // Avoid emitting durationChanged in the case where the previous
    // duration was 0 because that case is already handled by the
    // HTMLMediaElement.
    if (previousDuration && duration() != previousDuration) {
        if (RefPtr player = m_player.get())
            player->durationChanged();
    }
}

void MediaPlayerPrivateGStreamer::sourceSetup(GstElement* sourceElement)
{
    GST_DEBUG_OBJECT(pipeline(), "Source element set-up for %s", GST_ELEMENT_NAME(sourceElement));

    m_source = sourceElement;

    // The new source replaces the one that was flushed to suspend the data flow, for instance after the READY -> PAUSED
    // cycle of managePlayerSuspend(), and that cycle also reactivated the pads. Nothing is suspended anymore.
    if (m_dataFlowSuspended) {
        GST_DEBUG_OBJECT(pipeline(), "Source replaced while data flow was suspended");
        resetDataFlowSuspension();
    }

    if (WEBKIT_IS_WEB_SRC(m_source.get())) {

        if (m_isLegacyPlaybin) {
            // Give meaningful unique name to our HTTP source elements. uridecodebin hardcodes it to
            // "source", which doesn't ease debugging involving multiple players.
            static Atomic<unsigned> id = 0;
            auto newName = makeString("http-src-"_s, id.exchangeAdd(1));
            gst_object_set_name(GST_OBJECT_CAST(m_source.get()), makeUTF8CString(newName).legacyCStringPointer());
        }

        auto* source = WEBKIT_WEB_SRC_CAST(m_source.get());
        webKitWebSrcSetReferrer(source, m_referrer);
        webKitWebSrcSetResourceLoader(source, m_loader);
        webKitWebSrcSetPlayer(source, ThreadSafeWeakPtr { *this });
#if ENABLE(MEDIA_STREAM)
    } else if (WEBKIT_IS_MEDIA_STREAM_SRC(sourceElement)) {
        RefPtr player = m_player.get();
        auto stream = m_streamPrivate.get();
        ASSERT(stream);
        webkitMediaStreamSrcSetStream(WEBKIT_MEDIA_STREAM_SRC(sourceElement), stream, player && player->isVideoPlayer());
#endif
    }
}

void MediaPlayerPrivateGStreamer::sourceSetupCallback(MediaPlayerPrivateGStreamer* player, GstElement* sourceElement)
{
    player->sourceSetup(sourceElement);
}

MediaPlayerPrivateGStreamer::ChangePipelineStateResult MediaPlayerPrivateGStreamer::changePipelineState(GstState newState)
{
    ASSERT(m_pipeline);

    if (isSuspended()) {
        // Save requests to play until we resume.
        if (newState > GST_STATE_PAUSED) {
            GST_DEBUG_OBJECT(pipeline(), "Saving state for when player is resumed: %s", gst_state_get_name(newState));
            m_stateToResume = newState;
            return ChangePipelineStateResult::SavedUntilResume;
        }

        // Any other state changes are ok to execute right away.
        m_stateToResume = GST_STATE_VOID_PENDING;
    }

    GstState currentState, pending;
    GstStateChangeReturn change = gst_element_get_state(m_pipeline.get(), &currentState, &pending, 0);
    if (isPipelineWaitingPreroll(currentState, pending, change)) {
        GST_DEBUG_OBJECT(pipeline(), "rejected state change during preroll");
        return ChangePipelineStateResult::Rejected;
    }

    GST_DEBUG_OBJECT(pipeline(), "Changing state from %s to %s with %s pending", gst_state_get_name(currentState),
        gst_state_get_name(newState), gst_state_get_name(pending));

    updateVideoSinkStatistics();

    change = gst_element_set_state(m_pipeline.get(), newState);
    GST_DEBUG_OBJECT(pipeline(), "Changing state returned %s", gst_state_change_return_get_name(change));

    GstState pausedOrPlaying = newState == GST_STATE_PLAYING ? GST_STATE_PAUSED : GST_STATE_PLAYING;
    if (currentState != pausedOrPlaying && change == GST_STATE_CHANGE_FAILURE) {
        GST_WARNING_OBJECT(pipeline(), "Changing state from %s to %s with %s pending failed", gst_state_get_name(currentState),
            gst_state_get_name(newState), gst_state_get_name(pending));
        return ChangePipelineStateResult::Failed;
    }

    m_isPipelinePlaying = newState == GST_STATE_PLAYING;

    auto& quirksManager = GStreamerQuirksManager::singleton();
    auto eosState = quirksManager.eosMediaPlayerState();

    // Create a timer when entering the EOS state (which depending on quirks can be either READY or
    // PAUSED) so that we can free resources if we stay for too long in EOS state. Also lets remove
    // the timer if we request a state change for any state other than EOS state. See also
    // https://bugs.webkit.org/show_bug.cgi?id=117354
    if (RefPtr player = m_player.get(); newState == eosState && m_isEndReached && player && !player->isLooping()
        && !isMediaSource() && !m_eosTimerHandler.isActive()) {
        // Max interval in seconds to stay in the eos state after video finished on manual state change requests.
        static const Seconds delay { 5_min };
        m_eosTimerHandler.startOneShot(delay);
    } else if (newState != eosState)
        m_eosTimerHandler.stop();

    return ChangePipelineStateResult::Ok;
}

void MediaPlayerPrivateGStreamer::setPlaybinURL(const URL& url)
{
    // Clean out everything after file:// url path.
    String cleanURLString(url.string());
    if (url.protocolIsFile())
        cleanURLString = cleanURLString.left(url.pathEnd());

    m_url = URL { cleanURLString.impl() };
    GST_INFO_OBJECT(pipeline(), "Load %s", m_url.string());
    g_object_set(m_pipeline.get(), "uri", makeUTF8CString(m_url.string()).legacyCStringPointer(), nullptr);
}

static void setSyncOnClock(GstElement* element, bool sync)
{
    if (!element)
        return;

    if (!GST_IS_BIN(element)) {
        g_object_set(element, "sync", sync, nullptr);
        return;
    }

    GUniquePtr<GstIterator> iterator(gst_bin_iterate_sinks(GST_BIN_CAST(element)));
    while (gst_iterator_foreach(iterator.get(), static_cast<GstIteratorForeachFunction>([](const GValue* item, void* syncPtr) {
        bool* sync = static_cast<bool*>(syncPtr);
        setSyncOnClock(GST_ELEMENT_CAST(g_value_get_object(item)), *sync);
    }), &sync) == GST_ITERATOR_RESYNC)
        gst_iterator_resync(iterator.get());
}

void MediaPlayerPrivateGStreamer::syncOnClock(bool sync)
{
    auto& quirksManager = GStreamerQuirksManager::singleton();
    if (quirksManager.supportsVideoHolePunchRendering() && !quirksManager.sinksRequireClockSynchronization())
        return;

    setSyncOnClock(videoSink(), sync);
    setSyncOnClock(audioSink(), sync);
}

template <typename TrackPrivateType>
void MediaPlayerPrivateGStreamer::notifyPlayerOfTrack()
{
    if (!m_pipeline || !m_source) [[unlikely]]
        return;

    RefPtr player = m_player.get();
    if (!player)
        return;

    ASSERT(m_isLegacyPlaybin);

    Variant<TrackIDHashMap<Ref<AudioTrackPrivateGStreamer>>*, TrackIDHashMap<Ref<VideoTrackPrivateGStreamer>>*, TrackIDHashMap<Ref<InbandTextTrackPrivateGStreamer>>*> variantTracks = static_cast<TrackIDHashMap<Ref<TrackPrivateType>>*>(0);
    auto type(static_cast<GStreamerTrackType>(variantTracks.index()));
    ASCIILiteral typeName;
    bool* hasType;
    switch (type) {
    case GStreamerTrackType::Audio:
        typeName = "audio"_s;
        hasType = &m_hasAudio;
        variantTracks = &m_audioTracks;
        break;
    case GStreamerTrackType::Video:
        typeName = "video"_s;
        hasType = &m_hasVideo;
        variantTracks = &m_videoTracks;
        break;
    case GStreamerTrackType::Text:
        typeName = "text"_s;
        hasType = nullptr;
        variantTracks = &m_textTracks;
        break;
    default:
        ASSERT_NOT_REACHED();
    }
    auto& tracks = *std::get<TrackIDHashMap<Ref<TrackPrivateType>>*>(variantTracks);

    // Ignore notifications after a EOS. We don't want the tracks to disappear when the video is finished.
    if (m_isEndReached && (type == GStreamerTrackType::Audio || type == GStreamerTrackType::Video))
        return;

    unsigned numberOfTracks = 0;
    auto numberOfTracksProperty = makeString("n-"_s, typeName);
    g_object_get(m_pipeline.get(), makeUTF8CString(numberOfTracksProperty).legacyCStringPointer(), &numberOfTracks, nullptr);

    GST_INFO_OBJECT(pipeline(), "Media has %d %s tracks", numberOfTracks, typeName.characters());

    if (hasType) {
        bool oldHasType = *hasType;
        *hasType = numberOfTracks > 0;
        if (oldHasType != *hasType)
            player->characteristicChanged();

        if (*hasType && type == GStreamerTrackType::Video)
            player->sizeChanged();
    }

    Vector<TrackID> validStreams;
    auto getPadProperty = makeString("get-"_s, typeName, "-pad"_s);

    bool changed = false;
    for (unsigned i = 0; i < numberOfTracks; ++i) {
        GRefPtr<GstPad> pad;
        g_signal_emit_by_name(m_pipeline.get(), makeUTF8CString(getPadProperty).legacyCStringPointer(), i, &pad.outPtr(), nullptr);
        ASSERT(pad);
        if (!pad)
            continue;

        TrackID streamId(getStreamIdFromPad(pad).value_or(i));
        validStreams.append(streamId);

        if (i < tracks.size()) {
            RefPtr<TrackPrivateType> existingTrack = tracks.get(streamId);
            if (existingTrack) {
                ASSERT(existingTrack->index() == i);
                // TODO: Position of index should remain the same on replay.
                existingTrack->setIndex(i);
                // If the video has been played twice, the track is still there, but we need
                // to update the pad pointer.
                if (existingTrack->pad() != pad)
                    existingTrack->setPad(GRefPtr(pad));
                continue;
            }
        }

        auto track = TrackPrivateType::create(*this, i, GRefPtr(pad), streamId);
        ASSERT(track->streamId() == streamId);
        if (!track->trackIndex() && (type == GStreamerTrackType::Audio || type == GStreamerTrackType::Video))
            track->setActive(true);

        Variant<AudioTrackPrivate*, VideoTrackPrivate*, InbandTextTrackPrivate*> variantTrack(&track.get());
        auto trackType(static_cast<GStreamerTrackType>(variantTrack.index()));
        switch (trackType) {
        case GStreamerTrackType::Audio:
            player->addAudioTrack(*std::get<AudioTrackPrivate*>(variantTrack));
            break;
        case GStreamerTrackType::Video:
            player->addVideoTrack(*std::get<VideoTrackPrivate*>(variantTrack));
            break;
        case GStreamerTrackType::Text:
            player->addTextTrack(*std::get<InbandTextTrackPrivate*>(variantTrack));
            break;
        default:
            ASSERT_NOT_REACHED();
            return;
        }
        tracks.add(track->streamId(), WTF::move(track));
        changed = true;
    }

    // Purge invalid tracks
    changed = changed || tracks.removeIf([validStreams](auto& keyAndValue) {
        return !validStreams.contains(keyAndValue.key);
    });

    if (changed)
        player->mediaEngineUpdated();
}

bool MediaPlayerPrivateGStreamer::hasFirstVideoSampleReachedSink() const
{
    Locker sampleLocker { m_sampleMutex };
    return !!m_sample;
}

bool MediaPlayerPrivateGStreamer::requiresVideoSinkCapsNotifications() const
{
    if (isHolePunchRenderingEnabled())
        return false;

    RefPtr player = m_player.get();
    if (!player)
        return false;

    return player->isVideoPlayer();
}

void MediaPlayerPrivateGStreamer::videoSinkCapsChanged(GstPad* videoSinkPad)
{
    GRefPtr<GstCaps> caps = adoptGRef(gst_pad_get_current_caps(videoSinkPad));
    if (!caps) {
        // This can happen when downgrading the state of the pipeline, which causes the caps to be unset.
        return;
    }

    // We're in videoSinkPad streaming thread.
    ASSERT(!isMainThread());

    GST_DEBUG_OBJECT(videoSinkPad, "Received new caps: %" GST_PTR_FORMAT, caps.get());

    if (!hasFirstVideoSampleReachedSink()) {
        // We want to wait for the sink to receive the first buffer before emitting dimensions, since only by then we
        // are guaranteed that any potential tag event with a rotation has been handled.
        GST_DEBUG_OBJECT(videoSinkPad, "Ignoring notify::caps until the first buffer reaches the sink.");
        return;
    }

    RunLoop::mainSingleton().dispatch([weakThis = ThreadSafeWeakPtr { *this }, this, caps = WTF::move(caps)] {
        RefPtr self = weakThis.get();
        if (!self)
            return;
        updateVideoSizeAndOrientationFromCaps(caps.get());
    });
}

void MediaPlayerPrivateGStreamer::elementIdChanged(const String& elementId) const
{
    if (!m_pipeline) [[unlikely]]
        return;

    auto objectName = GMallocString::unsafeAdoptFromUTF8(gst_object_get_name(GST_OBJECT_CAST(m_pipeline.get())));
    auto currentName = String(objectName.span());
    auto tokens = currentName.split('-');
    auto newName = makeString(tokens[0], '-', elementId, '-', tokens.last());
    auto nameCString = makeUTF8CString(newName);
    GST_DEBUG_OBJECT(m_pipeline.get(), "Renaming to %s", nameCString);
    gst_object_set_name(GST_OBJECT_CAST(m_pipeline.get()), nameCString.legacyCStringPointer());
}

void MediaPlayerPrivateGStreamer::handleTextSample(GRefPtr<GstSample>&& sample, TrackID streamId)
{
    for (auto& track : m_textTracks.values()) {
        if (track->streamId() == streamId) {
            track->handleSample(WTF::move(sample));
            return;
        }
    }

    GST_WARNING_OBJECT(m_pipeline.get(), "Got sample with unknown stream ID %" PRIu64 ".", streamId);
}

MediaTime MediaPlayerPrivateGStreamer::platformDuration() const
{
    if (!m_pipeline)
        return MediaTime::invalidTime();

    if (isMediaStreamPlayer())
        return MediaTime::positiveInfiniteTime();

    GST_TRACE_OBJECT(pipeline(), "errorOccured: %s, pipeline state: %s", boolForPrinting(m_didErrorOccur), gst_state_get_name(GST_STATE(m_pipeline.get())));
    if (m_didErrorOccur)
        return MediaTime::invalidTime();

    int64_t duration = 0;

    if (!gst_element_query_duration(m_pipeline.get(), GST_FORMAT_TIME, &duration) || !GST_CLOCK_TIME_IS_VALID(duration)) {
        GST_DEBUG_OBJECT(pipeline(), "Time duration query failed for %s", m_url.string());
        // https://www.w3.org/TR/2011/WD-html5-20110113/video.html#getting-media-metadata
        // In order to be strict with the spec, consider that not "enough of the media data has been fetched to determine
        // the duration of the media resource" and therefore return invalidTime only when we know for sure that the
        // stream isn't live (treating empty value as unsure).
        return MediaTime::invalidTime();
    }

    GST_LOG_OBJECT(pipeline(), "Duration: %" GST_TIME_FORMAT, GST_TIME_ARGS(duration));
    return MediaTime(duration, GST_SECOND);
}

bool MediaPlayerPrivateGStreamer::isMuted() const
{
    bool isMuted = false;

    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());
    if (streamVolume)
        isMuted = gst_stream_volume_get_mute(streamVolume);

    GST_INFO_OBJECT(pipeline(), "Player is muted: %s", boolForPrinting(isMuted));
    return isMuted;
}

void MediaPlayerPrivateGStreamer::commitLoad()
{
    ASSERT(!m_isDelayingLoad);
    GST_DEBUG_OBJECT(pipeline(), "Committing load.");

    // GStreamer needs to have the pipeline set to a paused state to
    // start providing anything useful.
    changePipelineState(GST_STATE_PAUSED);

    updateDownloadBufferingFlag();
    updateStates();
}

std::optional<int> MediaPlayerPrivateGStreamer::queryBufferingPercentage()
{
    GRefPtr<GstQuery> query = adoptGRef(gst_query_new_buffering(GST_FORMAT_PERCENT));

    bool isQueryOk = false;
    ASCIILiteral elementName = nullptr;

    auto& quirksManager = GStreamerQuirksManager::singleton();
    if (!isQueryOk && quirksManager.isEnabled()) {
        elementName = quirksManager.queryBufferingPercentage(this, query);
        isQueryOk = elementName;
    }

    if (!isQueryOk) {
        isQueryOk = m_audioSink && gst_element_query(m_audioSink.get(), query.get());
        if (isQueryOk)
            elementName = "audiosink"_s;
    }
    if (!isQueryOk) {
        isQueryOk = m_videoSink && gst_element_query(m_videoSink.get(), query.get());
        if (isQueryOk)
            elementName = "videosink"_s;
    }
    if (!isQueryOk) {
        isQueryOk = gst_element_query(m_pipeline.get(), query.get());
        if (isQueryOk)
            elementName = "pipeline"_s;
    }
    if (!isQueryOk)
        return std::nullopt;

    int percentage = 0;
    GstBufferingMode mode;
    gst_query_parse_buffering_percent(query.get(), nullptr, &percentage);
    gst_query_parse_buffering_stats(query.get(), &mode, nullptr, nullptr, nullptr);

    if (elementName.isNull())
        elementName = "<undefined>"_s;
    GST_TRACE_OBJECT(pipeline(), "[Buffering] %s reports %d buffering", elementName.characters(), percentage);

    // Normally, the fillTimer only works with buffering download (GstDownloadBuffer present), but for some
    // protocols, such as mediastream or file, that element isn't present and que query works in buffering
    // stream mode. When buffering has reached 100%, we stop the fillTimer because it won't ever go down.
    if (mode != GST_BUFFERING_DOWNLOAD && percentage >= 100.0) {
        m_fillTimer.stop();
        GST_DEBUG_OBJECT(pipeline(), "[Buffering] fillTimer not in GST_BUFFERING_DOWNLOAD mode and buffer level 100%%, disabling fillTimer.");
        return percentage;
    }

    return percentage;
}

// This method is only called when doing on-disk buffering. No need to apply any of the extra corrections done for Broadcom when stream buffering.
void MediaPlayerPrivateGStreamer::fillTimerFired()
{
    if (m_didErrorOccur) {
        GST_DEBUG_OBJECT(pipeline(), "[Buffering] An error occurred, disabling the fill timer");
        m_fillTimer.stop();
        return;
    }

    double fillStatus = 100.0;
    std::optional<int> percentage = queryBufferingPercentage();

    if (percentage.has_value()) {
        fillStatus = percentage.value();
    } else if (m_httpResponseTotalSize) {
        GST_DEBUG_OBJECT(pipeline(), "[Buffering] Query failed, falling back to network read position estimation");
        fillStatus = 100.0 * (static_cast<double>(m_networkReadPosition) / static_cast<double>(m_httpResponseTotalSize));
    } else {
        GST_DEBUG_OBJECT(pipeline(), "[Buffering] Unable to determine on-disk buffering status");
        return;
    }

    updateBufferingStatus(GST_BUFFERING_DOWNLOAD, fillStatus);
}

void MediaPlayerPrivateGStreamer::loadStateChanged()
{
    updateStates();
}

void MediaPlayerPrivateGStreamer::timeChanged()
{
    if (!isMediaSource())
        updateStates();
    GST_DEBUG_OBJECT(pipeline(), "Emitting timeChanged notification");
    if (RefPtr player = m_player.get())
        player->timeChanged();
}

void MediaPlayerPrivateGStreamer::loadingFailed(MediaPlayer::NetworkState networkError, MediaPlayer::ReadyState readyState, bool forceNotifications)
{
    GST_WARNING("Loading failed, error: %s, forceNotifications: %s", convertEnumerationToString(networkError), boolForPrinting(forceNotifications));

    RefPtr player = m_player.get();

    m_didErrorOccur = true;
    if (forceNotifications || m_networkState != networkError) {
        m_networkState = networkError;
        if (player)
            player->networkStateChanged();
    }
    if (forceNotifications || m_readyState != readyState) {
        m_readyState = readyState;
        if (player)
            player->readyStateChanged();
    }

    // Loading failed, remove ready timer.
    m_eosTimerHandler.stop();
}

GstElement* MediaPlayerPrivateGStreamer::createAudioSink()
{
    auto& quirksManager = GStreamerQuirksManager::singleton();

    if (quirksManager.isEnabled()) {
        if (auto* sink = quirksManager.createAudioSink())
            return sink;
    }

    RefPtr player = m_player.get();
    if (!player)
        return nullptr;

    auto role = player->isVideoPlayer() ? "video"_s : "music"_s;
    GstElement* audioSink = nullptr;

#if ENABLE(MEDIA_STREAM)
    auto deviceId = player->audioOutputDeviceId();
    if (!deviceId.isEmpty()) {
        auto [resolvedId, device] = gstResolveAudioOutputDevice(deviceId);
        if (device)
            audioSink = createPlatformAudioSink(role, resolvedId, device);
    }
#endif

    if (!audioSink)
        audioSink = createPlatformAudioSink(role);
    RELEASE_ASSERT(audioSink);
    if (!audioSink)
        return nullptr;

#if ENABLE(WEB_AUDIO)
    GstElement* audioSinkBin = gst_bin_new("audio-sink");
    ensureAudioSourceProvider();
    m_audioSourceProvider->configureAudioBin(audioSinkBin, audioSink);
    return audioSinkBin;
#else
    return audioSink;
#endif
}

bool MediaPlayerPrivateGStreamer::isMediaStreamPlayer() const
{
#if ENABLE(MEDIA_STREAM)
    // Set by load(MediaStreamPrivate&) before the pipeline is created, unlike m_url and m_source.
    if (m_streamPrivate)
        return true;
    if (m_source)
        return WEBKIT_IS_MEDIA_STREAM_SRC(m_source.get());
#endif
    return m_url.protocolIs("mediastream"_s);
}

GstClockTime MediaPlayerPrivateGStreamer::gstreamerPositionFromSinks() const
{
    gint64 gstreamerPosition = GST_CLOCK_TIME_NONE;
    // Asking directly to the sinks and choosing the highest value is faster than asking to the pipeline.
    GST_TRACE_OBJECT(pipeline(), "Querying position to audio sink (if any).");
    GRefPtr<GstQuery> query = adoptGRef(gst_query_new_position(GST_FORMAT_TIME));
    if (m_audioSink && gst_element_query(m_audioSink.get(), query.get())) {
        gint64 audioPosition = GST_CLOCK_TIME_NONE;
        gst_query_parse_position(query.get(), 0, &audioPosition);
        if (GST_CLOCK_TIME_IS_VALID(audioPosition))
            gstreamerPosition = audioPosition;
        GST_TRACE_OBJECT(pipeline(), "Audio position %" GST_TIME_FORMAT, GST_TIME_ARGS(audioPosition));
        query = adoptGRef(gst_query_new_position(GST_FORMAT_TIME));
    }
    GST_TRACE_OBJECT(pipeline(), "Querying position to video sink (if any).");
    RefPtr player = m_player.get();
    if (player && player->isVideoPlayer() && m_videoSink && gst_element_query(m_videoSink.get(), query.get())) {
        gint64 videoPosition = GST_CLOCK_TIME_NONE;
        gst_query_parse_position(query.get(), 0, &videoPosition);
        GST_TRACE_OBJECT(pipeline(), "Video position %" GST_TIME_FORMAT, GST_TIME_ARGS(videoPosition));
        if (GST_CLOCK_TIME_IS_VALID(videoPosition) && (!GST_CLOCK_TIME_IS_VALID(gstreamerPosition)
            || (m_playbackRate >= 0 && videoPosition > gstreamerPosition)
            || (m_playbackRate < 0 && videoPosition < gstreamerPosition)))
            gstreamerPosition = videoPosition;
    }
    return static_cast<GstClockTime>(gstreamerPosition);
}

MediaTime MediaPlayerPrivateGStreamer::playbackPosition() const
{
    GST_TRACE_OBJECT(pipeline(), "isEndReached: %s, seeking: %s, seekTime: %s", boolForPrinting(m_isEndReached), boolForPrinting(m_isSeeking), m_seekTarget.time.toString());

#if ENABLE(MEDIA_STREAM)
    RefPtr player = m_player.get();
    if (m_streamPrivate && player && player->isVideoPlayer() && !hasFirstVideoSampleReachedSink())
        return MediaTime::zeroTime();
#endif

    if (m_isSeeking) {
        GST_TRACE_OBJECT(pipeline(), "Seek in progress, returning target time %s", m_seekTarget.toString());
        return m_seekTarget.time;
    }

    if (m_isEndReached) {
        auto position = m_playbackRate > 0 ? this->duration() : MediaTime::zeroTime();
        GST_TRACE_OBJECT(pipeline(), "End reached at rate %f, returning %s", m_playbackRate, position.toString());
        return position;
    }

    if (isLoopWrapDue()) {
        GST_TRACE_OBJECT(pipeline(), "Loop iteration ended, returning the duration until the wrap is reported");
        return duration();
    }

    if (m_isCachedPositionValid) {
        GST_TRACE_OBJECT(pipeline(), "Returning cached position: %s", m_cachedPosition.toString());
        return m_cachedPosition;
    }

    // We can't trust sinks position when pipeline is flushed (e.g. after MSE samples removal).
    GstClockTime gstreamerPosition = isPipelineWaitingPreroll() ? GST_CLOCK_TIME_NONE : gstreamerPositionFromSinks();
    GST_TRACE_OBJECT(pipeline(), "Position %" GST_TIME_FORMAT ", canFallBackToLastFinishedSeekPosition: %s", GST_TIME_ARGS(gstreamerPosition), boolForPrinting(m_canFallBackToLastFinishedSeekPosition));

    // Cached position is marked as non valid here but we might fail to get a new one so initializing to this as "educated guess".
    MediaTime playbackPosition = m_cachedPosition;

    if (GST_CLOCK_TIME_IS_VALID(gstreamerPosition))
        playbackPosition = MediaTime(gstreamerPosition, GST_SECOND);
    else if (m_canFallBackToLastFinishedSeekPosition)
        playbackPosition = m_seekTarget.time;

    // Avoid exceeding the reported duration even by minuscule amounts.
    // The multiplatform layer could degrade us to HaveMetadata if we let that happen (e.g. in MSE monitorSourceBuffers()).
    // Don't apply this condition in the special zero duration case, since zero is a special value used when the duration
    // is unknown, and applying the condition in that case may have undesired effects.
    // See: MediaPlayerPrivateGStreamer::duration(), MediaPlayerPrivateGStreamerMSE::duration().
    if (duration() != MediaTime::zeroTime() && playbackPosition > duration())
        playbackPosition = duration();

    setCachedPosition(playbackPosition);
    invalidateCachedPositionOnNextIteration();
    return playbackPosition;
}

void MediaPlayerPrivateGStreamer::updateEnabledVideoTrack()
{
    VideoTrackPrivateGStreamer* wantedTrack = nullptr;
    for (auto& pair : m_videoTracks) {
        auto& track = pair.value.get();
        if (track.selected()) {
            wantedTrack = &track;
            break;
        }
    }

    // No active track, no changes.
    if (!wantedTrack)
        return;

    if (m_isLegacyPlaybin) {
        GST_DEBUG_OBJECT(m_pipeline.get(), "Setting playbin2 current-video=%d", wantedTrack->trackIndex());
        g_object_set(m_pipeline.get(), "current-video", wantedTrack->trackIndex(), nullptr);
    } else {
        m_wantedVideoStreamId = wantedTrack->streamId();
        playbin3SendSelectStreamsIfAppropriate();
    }
}

void MediaPlayerPrivateGStreamer::updateEnabledAudioTrack()
{
    AudioTrackPrivateGStreamer* wantedTrack = nullptr;
    for (auto& pair : m_audioTracks) {
        auto& track = pair.value.get();
        if (track.enabled()) {
            wantedTrack = &track;
            break;
        }
    }

    // No active track, no changes.
    if (!wantedTrack)
        return;

    if (m_isLegacyPlaybin) {
        GST_DEBUG_OBJECT(m_pipeline.get(), "Setting playbin2 current-audio=%d", wantedTrack->trackIndex());
        g_object_set(m_pipeline.get(), "current-audio", wantedTrack->trackIndex(), nullptr);
    } else {
        m_wantedAudioStreamId = wantedTrack->streamId();
        playbin3SendSelectStreamsIfAppropriate();
    }
}

void MediaPlayerPrivateGStreamer::playbin3SendSelectStreamsIfAppropriate()
{
    ASSERT(!m_isLegacyPlaybin);

    bool haveDifferentStreamIds = (m_wantedAudioStreamId != m_currentAudioStreamId || m_wantedVideoStreamId != m_currentVideoStreamId);
    bool shouldSendSelectStreams = !m_waitingForStreamsSelectedEvent && haveDifferentStreamIds && m_currentState == GST_STATE_PLAYING;
    GST_DEBUG_OBJECT(m_pipeline.get(), "Checking if to send SELECT_STREAMS, m_waitingForStreamsSelectedEvent = %s, haveDifferentStreamIds = %s, m_currentState = %s... shouldSendSelectStreams = %s",
        boolForPrinting(m_waitingForStreamsSelectedEvent), boolForPrinting(haveDifferentStreamIds), gst_state_get_name(m_currentState), boolForPrinting(shouldSendSelectStreams));
    if (!shouldSendSelectStreams)
        return;

    GList* streams = nullptr;
    if (m_wantedVideoStreamId) {
        auto track = m_videoTracks.get(m_wantedVideoStreamId.value());
        m_requestedVideoStreamId = m_wantedVideoStreamId;
        streams = g_list_append(streams, gStrdup(makeUTF8CString(track->gstStreamId())));
    }
    if (m_wantedAudioStreamId) {
        auto track = m_audioTracks.get(m_wantedAudioStreamId.value());
        m_requestedAudioStreamId = m_wantedAudioStreamId;
        streams = g_list_append(streams, gStrdup(makeUTF8CString(track->gstStreamId())));
    }
    if (m_wantedTextStreamId) {
        auto track = m_textTracks.get(m_wantedTextStreamId.value());
        m_requestedTextStreamId = m_wantedTextStreamId;
        streams = g_list_append(streams, gStrdup(makeUTF8CString(track->gstStreamId())));
    }

    if (!streams)
        return;

    m_waitingForStreamsSelectedEvent = true;
    gst_element_send_event(m_pipeline.get(), gst_event_new_select_streams(streams));
    g_list_free_full(streams, reinterpret_cast<GDestroyNotify>(g_free));
}

void MediaPlayerPrivateGStreamer::updateTracks([[maybe_unused]] const GRefPtr<GstObject>& collectionOwner, const GRefPtr<GstStreamCollection>& streamCollection)
{
    ASSERT(!m_isLegacyPlaybin);

    bool oldHasAudio = m_hasAudio;
    bool oldHasVideo = m_hasVideo;
    auto oldReadyState = m_readyState;
    bool isVideoSizeKnown = false;

    RefPtr player = m_player.get();

    // fast/mediastream/MediaStream-video-element-remove-track.html expects audio tracks gone, not deactivated.
    if (player) {
        for (auto& track : m_audioTracks.values())
            player->removeAudioTrack(track);
    }
    m_audioTracks.clear();

    for (auto& track : m_videoTracks.values())
        track->setActive(false);
    for (auto& track : m_textTracks.values())
        track->setActive(false);

    auto scopeExit = makeScopeExit([&, protectedThis = ThreadSafeWeakPtr { *this }, this] {
        RefPtr self = protectedThis.get();
        if (!self)
            return;

        RefPtr player = m_player.get();

        m_hasAudio = !m_audioTracks.isEmpty();
        m_hasVideo = false;

        for (auto& track : m_videoTracks.values()) {
            if (track->selected()) {
                m_hasVideo = true;
                break;
            }
        }

        if (self->isPlayerShuttingDown())
            return;

        if (player) {
            if (oldHasVideo != m_hasVideo || oldHasAudio != m_hasAudio)
                player->characteristicChanged();

            auto duration = this->duration();
            bool isDurationRelevant = duration != MediaTime::positiveInfiniteTime() && duration != MediaTime::zeroTime();
            if (isMediaStreamPlayer())
                isDurationRelevant = true;
            if (!isMediaSource() && oldReadyState < MediaPlayer::ReadyState::HaveMetadata && isDurationRelevant && ((m_hasVideo && isVideoSizeKnown) || (m_hasAudio && !player->isVideoPlayer()))) {
                m_readyState = MediaPlayer::ReadyState::HaveMetadata;
                player->readyStateChanged();
            }

            player->mediaEngineUpdated();
        }

        if (!m_hasAudio && !m_hasVideo)
            didEnd();
    });

    using TextTrackPrivateGStreamer = InbandTextTrackPrivateGStreamer;
#define CREATE_OR_SELECT_TRACK(type, Type) G_STMT_START { \
        bool isTrackCached = m_##type##Tracks.contains(streamId);       \
        if (!isTrackCached) { \
            auto track = Type##TrackPrivateGStreamer::create(*this, type##TrackIndex, WTF::move(stream)); \
            if (player && !useMediaSource)                              \
                player->add##Type##Track(track);                        \
            m_##type##Tracks.add(streamId, WTF::move(track));             \
        }                                                               \
        auto track = m_##type##Tracks.get(streamId);                    \
        if (isTrackCached)                                              \
            track->updateConfigurationFromCaps(WTF::move(caps));          \
        auto trackId = track->streamId();                               \
        if (!type##TrackIndex) { \
            m_wanted##Type##StreamId = trackId;                         \
            m_requested##Type##StreamId = trackId;                      \
            track->setActive(true);                                     \
        }                                                               \
        type##TrackIndex++;                                             \
    } G_STMT_END

    // FIXME: We probably don't need to create any *TrackPrivateGStreamer in MSE.
    bool useMediaSource = isMediaSource();
    unsigned audioTrackIndex = 0;
    unsigned videoTrackIndex = 0;
    unsigned textTrackIndex = 0;
    unsigned length = gst_stream_collection_get_size(streamCollection.get());
    GST_DEBUG_OBJECT(pipeline(), "Received STREAM_COLLECTION message with upstream id \"%s\" from %" GST_PTR_FORMAT " defining the following streams:", gst_stream_collection_get_upstream_id(streamCollection.get()), collectionOwner.get());
    for (unsigned i = 0; i < length; i++) {
        GRefPtr stream = gst_stream_collection_get_stream(streamCollection.get(), i);
        RELEASE_ASSERT(stream);
        auto streamId = getStreamIdFromStream(stream).value_or(0);
        auto type = gst_stream_get_stream_type(stream.get());
        GRefPtr caps = adoptGRef(gst_stream_get_caps(stream.get()));

        GST_DEBUG_OBJECT(pipeline(), "#%u %s track with ID %" PRIu64 ": %" GST_PTR_FORMAT, i, gst_stream_type_get_name(type), streamId, stream.get());

        if (type & GST_STREAM_TYPE_AUDIO) {
            CREATE_OR_SELECT_TRACK(audio, Audio);
            configureMediaStreamAudioTracks();
        } else if (type & GST_STREAM_TYPE_VIDEO && player && player->isVideoPlayer()) {
            isVideoSizeKnown = updateVideoSizeAndOrientationFromStream(stream.get());
            CREATE_OR_SELECT_TRACK(video, Video);
        } else if (type & GST_STREAM_TYPE_TEXT)
            CREATE_OR_SELECT_TRACK(text, Text);
        else
            GST_WARNING("Unknown track type found for stream %" PRIu64 "", streamId);
    }

#undef CREATE_OR_SELECT_TRACK

    // Issue an error when we are backing a <video> element where we want to expose a text track
    // while no video track was found. This is covered by test media/video-source-error.html.
    if (player && player->isVideoPlayer() && textTrackIndex && !videoTrackIndex)
        loadingFailed(MediaPlayer::NetworkState::FormatError, m_readyState, true);
}

void MediaPlayerPrivateGStreamer::handleStreamCollectionMessage(GstMessage* message)
{
    if (m_isLegacyPlaybin)
        return;

    if (!m_source)
        return;

    // GStreamer workaround: Unfortunately, when we have a stream-collection aware source (like
    // WebKitMediaSrc) parsebin and decodebin3 emit their own stream-collection messages, but late,
    // and sometimes with duplicated streams. Let's only listen for stream-collection messages from
    // the source to avoid these issues.
    bool sourceIsStreamAware = isMediaSource() || isMediaStreamPlayer();
    if (sourceIsStreamAware && GST_MESSAGE_SRC(message) != GST_OBJECT(m_source.get())) {
        GST_DEBUG_OBJECT(pipeline(), "Ignoring redundant STREAM_COLLECTION from %" GST_PTR_FORMAT, message->src);
        return;
    }

    ASSERT(GST_MESSAGE_TYPE(message) == GST_MESSAGE_STREAM_COLLECTION);

    GRefPtr<GstStreamCollection> streamCollection;
    gst_message_parse_stream_collection(message, &streamCollection.outPtr());

    auto callback = [weakThis = ThreadSafeWeakPtr { *this }, owner = GRefPtr<GstObject>(GST_MESSAGE_SRC(message)), streamCollection = WTF::move(streamCollection)] {
        RefPtr player = weakThis.get();
        if (!player)
            return;
        player->updateTracks(owner, streamCollection);
        GST_DEBUG_OBJECT(player->pipeline(), "Updating tracks DONE");
    };


    if (isPlayerShuttingDown()) {
        GST_DEBUG_OBJECT(pipeline(), "Pipeline being teared down, ignoring STREAM_COLLECTION message");
        return;
    }

    GST_DEBUG_OBJECT(pipeline(), "Updating tracks");
    // In the MSE case stream collection messages are emitted from the main thread right before the
    // initialization segment is parsed and "updateend" is fired. We need therefore to handle these
    // synchronously in the same main thread tick to make the tracks information available to JS no
    // later than "updateend".
    if (isMediaSource())
        callOnMainThreadAndWait(WTF::move(callback));
    else
        callOnMainThread(WTF::move(callback));
}

bool MediaPlayerPrivateGStreamer::handleNeedContextMessage(GstMessage* message)
{
    ASSERT(GST_MESSAGE_TYPE(message) == GST_MESSAGE_NEED_CONTEXT);

    const gchar* contextTypeChars;
    if (!gst_message_parse_context_type(message, &contextTypeChars))
        return false;

    auto contextType = UTF8CStringView::unsafeFromUTF8(contextTypeChars);

    GST_DEBUG_OBJECT(pipeline(), "Handling %s need-context message for %s", contextType.utf8(), GST_MESSAGE_SRC_NAME(message));

    if (contextType == WEBKIT_WEB_SRC_RESOURCE_LOADER_CONTEXT_TYPE_NAME) {
        GRefPtr context = adoptGRef(gst_context_new(WEBKIT_WEB_SRC_RESOURCE_LOADER_CONTEXT_TYPE_NAME.characters(), FALSE));
        GstStructure* contextStructure = gst_context_writable_structure(context.get());

        gst_structure_set(contextStructure, "loader", G_TYPE_POINTER, m_loader.ptr(), nullptr);
        gst_element_set_context(GST_ELEMENT(GST_MESSAGE_SRC(message)), context.get());
        return true;
    }

#if ENABLE(ENCRYPTED_MEDIA)
    if (contextType == "drm-preferred-decryption-system-id"_s) {
        initializationDataEncountered(parseInitDataFromProtectionMessage(message));
        bool isCDMAttached = waitForCDMAttachment();
        if (isCDMAttached && !isPlayerShuttingDown() && !m_cdmInstance->keySystem().isEmpty()) {
            ASCIILiteral preferredKeySystemUuid = GStreamerEMEUtilities::keySystemToUuid(m_cdmInstance->keySystem());
            GST_INFO_OBJECT(pipeline(), "working with key system %s, continuing with key system %s on %s",
                m_cdmInstance->keySystem(), preferredKeySystemUuid.characters(), GST_MESSAGE_SRC_NAME(message));

            GRefPtr<GstContext> context = adoptGRef(gst_context_new("drm-preferred-decryption-system-id", FALSE));
            GstStructure* contextStructure = gst_context_writable_structure(context.get());
            gst_structure_set(contextStructure, "decryption-system-id", G_TYPE_STRING, preferredKeySystemUuid.characters(), nullptr);
            gst_element_set_context(GST_ELEMENT(GST_MESSAGE_SRC(message)), context.get());
            return true;
        }

        GST_WARNING_OBJECT(pipeline(), "waiting for a CDM failed, no CDM available");
        return false;
    }
#endif // ENABLE(ENCRYPTED_MEDIA)

    GST_DEBUG_OBJECT(pipeline(), "Unhandled %s need-context message for %s", contextType.utf8(), GST_MESSAGE_SRC_NAME(message));
    return false;
}

// Returns the size of the video.
FloatSize MediaPlayerPrivateGStreamer::naturalSize() const
{
    if (!hasVideo())
        return FloatSize();

    if (!m_videoSize.isEmpty())
        return m_videoSize;

    // When using the holepunch we may not be able to get the video frames size, so we can't use
    // it. But we need to report some non empty naturalSize for the player's GraphicsLayer
    // to be properly created.
    if (isHolePunchRenderingEnabled())
        return s_holePunchDefaultFrameSize;

    return FloatSize();
}

void MediaPlayerPrivateGStreamer::configureMediaStreamAudioTracks()
{
#if ENABLE(MEDIA_STREAM)
    if (WEBKIT_IS_MEDIA_STREAM_SRC(m_source.get()))
        webkitMediaStreamSrcConfigureAudioTracks(WEBKIT_MEDIA_STREAM_SRC(m_source.get()), volume(), isMuted(), !paused());
#endif
}

void MediaPlayerPrivateGStreamer::setVolumeLocked(bool volumeLocked)
{
    if (m_volumeLocked == volumeLocked)
        return;

    m_volumeLocked = volumeLocked;
    GST_DEBUG_OBJECT(pipeline(), "Volume is now %s", m_volumeLocked ? "locked" : "unlocked");
}

void MediaPlayerPrivateGStreamer::setVolumeDouble(double volume)
{
    if (m_volumeLocked) {
        GST_DEBUG_OBJECT(pipeline(), "Volume is locked, aborting");
        return;
    }

    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());
    if (!streamVolume)
        return;

    GST_DEBUG_OBJECT(pipeline(), "Setting volume: %f", volume);
    gst_stream_volume_set_volume(streamVolume, GST_STREAM_VOLUME_FORMAT_LINEAR, volume);
    configureMediaStreamAudioTracks();
}

float MediaPlayerPrivateGStreamer::volume() const
{
    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());
    if (!streamVolume)
        return 0;

    auto volume = gst_stream_volume_get_volume(streamVolume, GST_STREAM_VOLUME_FORMAT_LINEAR);
    GST_DEBUG_OBJECT(pipeline(), "Volume: %f", volume);
    return volume;
}

void MediaPlayerPrivateGStreamer::notifyPlayerOfVolumeChange()
{
    RefPtr player = m_player.get();
    if (!player)
        return;

    // get_volume() can return values superior to 1.0 if the user applies software user gain via
    // third party application (GNOME volume control for instance).
    auto oldVolume = this->volume();
    auto volume = CLAMP(oldVolume, 0.0, 1.0);

    if (volume != oldVolume)
        GST_DEBUG_OBJECT(pipeline(), "Volume value (%f) was not in [0,1] range. Clamped to %f", oldVolume, volume);
    player->volumeChanged(volume);
}

void MediaPlayerPrivateGStreamer::volumeChangedCallback(MediaPlayerPrivateGStreamer* player)
{
    if (player->isPlayerShuttingDown())
        return;

    GST_DEBUG_OBJECT(player->pipeline(), "Volume changed to: %f", player->volume());

    player->m_notifier->notify(MainThreadNotification::VolumeChanged, [player] {
        player->notifyPlayerOfVolumeChange();
    });
}

MediaPlayer::NetworkState MediaPlayerPrivateGStreamer::networkState() const
{
    return m_networkState;
}

MediaPlayer::ReadyState MediaPlayerPrivateGStreamer::readyState() const
{
    return m_readyState;
}

void MediaPlayerPrivateGStreamer::setMuted(bool shouldMute)
{
    GST_DEBUG_OBJECT(pipeline(), "Attempting to set muted state to %s", boolForPrinting(shouldMute));

    if (shouldMute == isMuted())
        return;

    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());
    if (!streamVolume)
        return;

    GST_INFO_OBJECT(pipeline(), "Setting muted state to %s", boolForPrinting(shouldMute));
    g_object_set(streamVolume, "mute", static_cast<gboolean>(shouldMute), nullptr);
    configureMediaStreamAudioTracks();
    managePlayerSuspend();
}

void MediaPlayerPrivateGStreamer::notifyPlayerOfMute()
{
    RefPtr player = m_player.get();
    if (!player)
        return;

    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());
    if (!streamVolume)
        return;

    gboolean value;
    bool isMuted;
    g_object_get(streamVolume, "mute", &value, nullptr);
    isMuted = value;
    if (isMuted == m_isMuted)
        return;

    m_isMuted = isMuted;
    GST_DEBUG_OBJECT(pipeline(), "Notifying player of new mute value: %s", boolForPrinting(isMuted));
    player->muteChanged(m_isMuted);
}

void MediaPlayerPrivateGStreamer::muteChangedCallback(MediaPlayerPrivateGStreamer* player)
{
    player->m_notifier->notify(MainThreadNotification::MuteChanged, [player] {
        player->notifyPlayerOfMute();
    });
}

static bool isMissingTeletextDecoder(const GstStructure* structure)
{
    if (gstStructureGetString(structure, "type"_s) != "decoder"_s)
        return false;

    GRefPtr<GstCaps> caps;
    if (!gst_structure_get(structure, "detail", GST_TYPE_CAPS, &caps.outPtr(), nullptr))
        return false;

    return doCapsHaveType(caps.get(), "application/x-teletext"_s);
}

void MediaPlayerPrivateGStreamer::handleMessage(GstMessage* message)
{
    GUniqueOutPtr<GError> err;
    MediaPlayer::NetworkState error;
    bool issueError = true;
    bool attemptNextLocation = false;
    const GstStructure* structure = gst_message_get_structure(message);
    GstState requestedState, currentState;

    m_canFallBackToLastFinishedSeekPosition = false;

    if (structure) {
        auto messageTypeName = gstStructureGetName(structure);

        // Redirect messages are sent from elements, like qtdemux, to
        // notify of the new location(s) of the media.
        if (messageTypeName == "redirect"_s) {
            mediaLocationChanged(message);
            return;
        }
    }

    RefPtr player = m_player.get();

    // We ignore state changes from internal elements. They are forwarded to playbin2 anyway.
    bool messageSourceIsPlaybin = GST_MESSAGE_SRC(message) == reinterpret_cast<GstObject*>(m_pipeline.get());

    GST_LOG_OBJECT(pipeline(), "Message %s received from element %s", GST_MESSAGE_TYPE_NAME(message), GST_MESSAGE_SRC_NAME(message));
    switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ERROR: {
        gst_message_parse_error(message, &err.outPtr(), nullptr);

        if (m_shouldResetPipeline || m_didErrorOccur) {
            GST_WARNING_OBJECT(pipeline(), "Ignoring error: %s (url=%s) (code=%d)", err->message, m_url.string(), err->code);
            break;
        }
        if (g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_DECRYPT_NOKEY)) {
            GST_DEBUG_OBJECT(pipeline(), "Ignoring decryption no-key error, the MediaKeySession will emit an updated keystatuses event");
            break;
        }

        GST_ERROR_OBJECT(pipeline(), "%s (url=%s) (code=%d)", err->message, m_url.string(), err->code);

        m_errorMessage = String(byteCast<char8_t>(unsafeSpan(err->message)));
#if ENABLE(MEDIA_TELEMETRY)
        MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::PlaybackError, m_errorMessage);
#endif

        error = MediaPlayer::NetworkState::Empty;
        if (g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_CODEC_NOT_FOUND)
            || g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_DECRYPT)
            || g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_WRONG_TYPE)
            || g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_FAILED)
            || g_error_matches(err.get(), GST_CORE_ERROR, GST_CORE_ERROR_MISSING_PLUGIN)
            || g_error_matches(err.get(), GST_CORE_ERROR, GST_CORE_ERROR_PAD)
            || g_error_matches(err.get(), GST_RESOURCE_ERROR, GST_RESOURCE_ERROR_NOT_FOUND))
            error = MediaPlayer::NetworkState::FormatError;
        else if (g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_TYPE_NOT_FOUND)) {
            GST_ERROR_OBJECT(pipeline(), "Decode error, let the Media element emit a stalled event.");
            m_loadingStalled = true;
            error = MediaPlayer::NetworkState::DecodeError;
            attemptNextLocation = true;
        } else if (err->domain == GST_STREAM_ERROR || g_error_matches(err.get(), GST_STREAM_ERROR, GST_STREAM_ERROR_DECODE)) {
            error = MediaPlayer::NetworkState::DecodeError;
            attemptNextLocation = true;
        } else if (err->domain == GST_RESOURCE_ERROR)
            error = MediaPlayer::NetworkState::NetworkError;

        if (attemptNextLocation)
            issueError = !loadNextLocation();
        if (issueError) {
            m_didErrorOccur = true;
            if (m_networkState != error) {
                m_networkState = error;
                if (player)
                    player->networkStateChanged();
            }
        }
        break;
    }
    case GST_MESSAGE_WARNING:
        gst_message_parse_warning(message, &err.outPtr(), nullptr);
        GST_WARNING_OBJECT(pipeline(), "%s (url=%s) (code=%d)", err->message, m_url.string(), err->code);
        break;
    case GST_MESSAGE_EOS: {
        // In some specific cases, an EOS GstEvent can happen right before a seek. The event is translated
        // by playbin as an EOS GstMessage and posted to the bus, waiting to be forwarded to the main thread.
        // The EOS message (now irrelevant after the seek) is received and processed right after the seek,
        // causing the termination of the media at the player private and upper levels. This can even happen
        // after the seek has completed (m_isSeeking already false).
        // The code below detects that condition by ensuring that the playback is coherent with the EOS message,
        // that is, if we're still playing somewhere inside the playable ranges, there should be no EOS at
        // all. If that's the case, it's considered to be one of those spureous EOS and is ignored.
        // Live streams (infinite duration) are special and we still have to detect legitimate EOS there, so
        // this message bailout isn't done in those cases.
        MediaTime duration = this->duration();
        GstClockTime gstreamerPosition = gstreamerPositionFromSinks();
        bool eosFlagIsSetInSink = false;
        if (player && player->isVideoPlayer()) {
            GRefPtr<GstPad> sinkPad = adoptGRef(gst_element_get_static_pad(m_videoSink.get(), "sink"));
            eosFlagIsSetInSink = sinkPad && GST_PAD_IS_EOS(sinkPad.get());
        }

        if (!eosFlagIsSetInSink && m_audioSink) {
            GRefPtr<GstPad> sinkPad = adoptGRef(gst_element_get_static_pad(m_audioSink.get(), "sink"));
            eosFlagIsSetInSink = sinkPad && GST_PAD_IS_EOS(sinkPad.get());
        }

        MediaTime playbackPosition = GST_CLOCK_TIME_IS_VALID(gstreamerPosition)? MediaTime(gstreamerPosition, GST_SECOND) : MediaTime::zeroTime();
        if (!player->isLooping() && !eosFlagIsSetInSink && duration.isValid()
            && ((m_playbackRate >= 0 && playbackPosition < duration && duration.isFinite())
            || (m_playbackRate < 0 && playbackPosition > MediaTime::zeroTime()))) {
            GST_DEBUG_OBJECT(pipeline(), "EOS received but position %s is still in the finite playable limits [%s, %s], ignoring it",
                playbackPosition.toString(), MediaTime::zeroTime().toString(), duration.toString());
            break;
        }
        didEnd();
        break;
    }
    case GST_MESSAGE_ASYNC_DONE:
        if (!messageSourceIsPlaybin || m_isDelayingLoad)
            break;

        // The MediaPlayerPrivateGStreamer superclass now processes what it needs by calling updateStates() in handleMessage() for
        // GST_MESSAGE_STATE_CHANGED. However, subclasses still need to override asyncStateChangeDone() to do their own stuff.
        didPreroll();
        break;
    case GST_MESSAGE_STATE_CHANGED: {
        GstState newState;
        gst_message_parse_state_changed(message, &currentState, &newState, nullptr);

        if (isHolePunchRenderingEnabled() && currentState <= GST_STATE_READY && newState >= GST_STATE_READY) {
            // If we didn't create a video sink, store a reference to the created one.
            if (!m_videoSink) {
                // Detect the videoSink element. Getting the video-sink property of the pipeline requires
                // locking some elements, which may lead to deadlocks during playback. Instead, identify
                // the videoSink based on its metadata.
                GstElement* element = GST_ELEMENT(GST_MESSAGE_SRC(message));
                if (GST_OBJECT_FLAG_IS_SET(element, GST_ELEMENT_FLAG_SINK)) {
                    auto klassStr = UTF8CStringView::unsafeFromUTF8(gst_element_get_metadata(element, "klass"));
                    if (contains(klassStr.span(), "Sink"_s)  && contains(klassStr.span(), "Video"_s)) {
                        m_videoSink = element;
                        installVideoSinkStatsProbe(m_videoSink);

                        // Ensure that there's a buffer with the transparent rectangle available when playback is going to start.
                        pushNextHolePunchBuffer();
                    }
                }
            }
        }

        auto& quirksManager = GStreamerQuirksManager::singleton();
        if (quirksManager.isEnabled() && currentState <= GST_STATE_READY && newState >= GST_STATE_READY) {
            // Detect an audio sink element and store reference to it if it supersedes what we currently have.
            GstElement* element = GST_ELEMENT(GST_MESSAGE_SRC(message));
            if (GST_OBJECT_FLAG_IS_SET(element, GST_ELEMENT_FLAG_SINK)) {
                auto klassStr = UTF8CStringView::unsafeFromUTF8(gst_element_get_metadata(element, "klass"));
                if (contains(klassStr.span(), "Sink"_s) && contains(klassStr.span(), "Audio"_s)
                    && (!m_audioSink || (m_audioSink.get() != element && GST_STATE(m_audioSink.get()) == GST_STATE_NULL)))
                    m_audioSink = element;
            }
        }

        if (quirksManager.isEnabled() && quirksManager.needsBufferingPercentageCorrection() && !isMediaSource() && !isMediaStreamPlayer())
            quirksManager.setupBufferingPercentageCorrection(this, currentState, newState, GRefPtr<GstElement>(GST_ELEMENT(GST_MESSAGE_SRC(message))));

        if (!messageSourceIsPlaybin || m_isDelayingLoad)
            break;

        GST_DEBUG_OBJECT(pipeline(), "Changed state from %s to %s", gst_state_get_name(currentState), gst_state_get_name(newState));

        if (!m_isLegacyPlaybin && currentState == GST_STATE_PAUSED && newState == GST_STATE_PLAYING)
            playbin3SendSelectStreamsIfAppropriate();
        updateStates();
        checkPlayingConsistency();

        break;
    }
    case GST_MESSAGE_BUFFERING:
        processBufferingStats(message);
        break;
    case GST_MESSAGE_DURATION_CHANGED:
        // Duration in MSE is managed by MediaSource, SourceBuffer and AppendPipeline.
        if (messageSourceIsPlaybin && !isMediaSource())
            durationChanged();
        break;
    case GST_MESSAGE_REQUEST_STATE:
        gst_message_parse_request_state(message, &requestedState);
        gst_element_get_state(m_pipeline.get(), &currentState, nullptr, 250 * GST_NSECOND);
        if (requestedState < currentState) {
            GST_INFO_OBJECT(pipeline(), "Element %s requested state change to %s", GST_MESSAGE_SRC_NAME(message),
                gst_state_get_name(requestedState));
            m_requestedState = requestedState;
            if (changePipelineState(requestedState) == ChangePipelineStateResult::Failed)
                loadingFailed(MediaPlayer::NetworkState::Empty);
        }
        break;
    case GST_MESSAGE_CLOCK_LOST:
        // This can only happen in PLAYING state and we should just
        // get a new clock by moving back to PAUSED and then to
        // PLAYING again.
        // This can happen if the stream that ends in a sink that
        // provides the current clock disappears, for example if
        // the audio sink provides the clock and the audio stream
        // is disabled. It also happens relatively often with
        // HTTP adaptive streams when switching between different
        // variants of a stream.
        gst_element_set_state(m_pipeline.get(), GST_STATE_PAUSED);
        gst_element_set_state(m_pipeline.get(), GST_STATE_PLAYING);
        break;
    case GST_MESSAGE_ELEMENT:
#if USE(GSTREAMER_MPEGTS)
        if (GstMpegtsSection* section = gst_message_parse_mpegts_section(message)) {
            processMpegTsSection(section);
            gst_mpegts_section_unref(section);
        } else
#endif
        if (gst_structure_has_name(structure, "http-headers")) {
            GST_DEBUG_OBJECT(pipeline(), "Processing HTTP headers: %" GST_PTR_FORMAT, structure);
            if (auto uri = gstStructureGetString(structure, "uri"_s)) {
                URL url { StringImpl::create(uri.span()) };

                if (url != m_url) {
                    GST_DEBUG_OBJECT(pipeline(), "Ignoring HTTP response headers for non-main URI.");
                    break;
                }
            }

            bool isRangeRequest = false;
            GUniqueOutPtr<GstStructure> requestHeaders;
            if (gst_structure_get(structure, "request-headers", GST_TYPE_STRUCTURE, &requestHeaders.outPtr(), nullptr))
                isRangeRequest = gst_structure_has_field(requestHeaders.get(), "Range");

            GST_DEBUG_OBJECT(pipeline(), "Is range request: %s", boolForPrinting(isRangeRequest));

            GUniqueOutPtr<GstStructure> responseHeaders;
            if (gst_structure_get(structure, "response-headers", GST_TYPE_STRUCTURE, &responseHeaders.outPtr(), nullptr)) {
                auto contentLengthHeaderName = httpHeaderNameString(HTTPHeaderName::ContentLength);
                auto contentLengthFromResponse = gstStructureGet<uint64_t>(responseHeaders.get(), contentLengthHeaderName);
                uint64_t contentLength = 0;
                if (!contentLengthFromResponse) {
                    // souphttpsrc sets a string for Content-Length, so
                    // handle it here, until we remove the webkit+ protocol
                    // prefix from webkitwebsrc.
                    if (auto contentLengthValue = gstStructureGetString(responseHeaders.get(), contentLengthHeaderName)) {
                        if (auto parsedContentLength = parseInteger<uint64_t>(contentLengthValue.span()))
                            contentLength = *parsedContentLength;
                    }
                } else
                    contentLength = *contentLengthFromResponse;
                if (!isRangeRequest) {
                    m_isLiveStream = !contentLength;
                    if (*m_isLiveStream && WEBKIT_IS_WEB_SRC(m_source.get()) && webKitSrcIsSeekable(WEBKIT_WEB_SRC_CAST(m_source.get())))
                        m_isLiveStream = false;
                    GST_INFO_OBJECT(pipeline(), "%s stream detected", m_isLiveStream.value_or(false) ? "Live" : "Non-live");
                    updateDownloadBufferingFlag();
                }
            }
        } else if (gst_structure_has_name(structure, "webkit-network-statistics")) {
            if (gst_structure_get(structure, "read-position", G_TYPE_UINT64, &m_networkReadPosition, "size", G_TYPE_UINT64, &m_httpResponseTotalSize, nullptr)) {
                GST_LOG_OBJECT(pipeline(), "Updated network read position %" G_GUINT64_FORMAT ", size: %" G_GUINT64_FORMAT, m_networkReadPosition, m_httpResponseTotalSize);

                MediaTime mediaDuration = duration();

                // Update maxTimeLoaded only if the media duration is available. Otherwise we can't compute it.
                if (mediaDuration && m_httpResponseTotalSize) {
                    const double fillStatus = 100.0 * (static_cast<double>(m_networkReadPosition) / static_cast<double>(m_httpResponseTotalSize));
                    updateMaxTimeLoaded(fillStatus);
                    GST_DEBUG("Updated maxTimeLoaded base on network read position: %s", m_maxTimeLoaded.toString());
                }
            }
        } else if (gst_structure_has_name(structure, "GstCacheDownloadComplete")) {
            GST_INFO_OBJECT(pipeline(), "Stream is fully downloaded, stopping monitoring downloading progress.");
            m_fillTimer.stop();
            m_bufferingPercentage = 100;
            updateStates();
        } else if (gst_structure_has_name(structure, "webkit-web-src-has-eos")) {
            GST_DEBUG_OBJECT(pipeline(), "WebKitWebSrc has EOS");
            m_hasWebKitWebSrcSentEOS = true;
        } else if (!m_isLegacyPlaybin && gst_is_missing_plugin_message(message)) {
            if (isMissingTeletextDecoder(structure)) {
                GST_INFO_OBJECT(pipeline(), "Ignoring missing teletext decoder, WebKit doesn't render teletext: %" GST_PTR_FORMAT, structure);
                break;
            }
            GST_DEBUG_OBJECT(pipeline(), "Handling missing-plugin message");
            error = MediaPlayer::NetworkState::FormatError;
            m_didErrorOccur = true;
            if (m_networkState != error) {
                m_networkState = error;
                if (player)
                    player->networkStateChanged();
            }
        } else
            GST_DEBUG_OBJECT(pipeline(), "Unhandled element message: %" GST_PTR_FORMAT, structure);
        break;
    case GST_MESSAGE_TOC:
        processTableOfContents(message);
        break;
    case GST_MESSAGE_STREAMS_SELECTED: {
        if (m_isLegacyPlaybin)
            break;

#ifndef GST_DISABLE_GST_DEBUG
        GST_DEBUG_OBJECT(m_pipeline.get(), "Received STREAMS_SELECTED message selecting the following streams:");
        unsigned numStreams = gst_message_streams_selected_get_size(message);
        for (unsigned i = 0; i < numStreams; i++) {
            GRefPtr stream = adoptGRef(gst_message_streams_selected_get_stream(message, i));
            GST_DEBUG_OBJECT(pipeline(), "#%u %s %s", i, gst_stream_type_get_name(gst_stream_get_stream_type(stream.get())), gst_stream_get_stream_id(stream.get()));
        }
#endif
        GST_DEBUG_OBJECT(m_pipeline.get(), "Setting m_waitingForStreamsSelectedEvent to false.");
        m_waitingForStreamsSelectedEvent = false;

        // Unfortunately, STREAMS_SELECTED messages from playbin3 are highly unreliable, often only including the audio
        // stream or only the video stream when both are present and going to be played.
        // Therefore, instead of reading the event data, we will just assume our previously requested selection was honored.
        m_currentAudioStreamId = m_requestedAudioStreamId;
        m_currentVideoStreamId = m_requestedVideoStreamId;
        m_currentTextStreamId = m_requestedTextStreamId;

        // It's possible the user made a track switch before the initial STREAMS_SELECTED. Now it's a good moment to
        // request it being attended. Note that it's not possible to send a SELECT_STREAMS before the first
        // STREAMS_SELECTED message because at that point the pipeline is not compeletely constructed.
        playbin3SendSelectStreamsIfAppropriate();
        break;
    }
    case GST_MESSAGE_STREAM_START: {
        // Real track id configuration in MSE is managed by AppendPipeline. In MediaStream we don't support native stream ids.
        if (!m_isLegacyPlaybin)
            break;

        notifyPlayerOfTrack<VideoTrackPrivateGStreamer>();
        notifyPlayerOfTrack<AudioTrackPrivateGStreamer>();
        notifyPlayerOfTrack<InbandTextTrackPrivateGStreamer>();
        break;
    }
    default:
        GST_DEBUG_OBJECT(pipeline(), "Unhandled GStreamer message type: %s", GST_MESSAGE_TYPE_NAME(message));
        break;
    }
}

void MediaPlayerPrivateGStreamer::processBufferingStats(GstMessage* message)
{
    GstBufferingMode mode;
    gst_message_parse_buffering_stats(message, &mode, nullptr, nullptr, nullptr);

    int percentage;
    gst_message_parse_buffering(message, &percentage);

    auto& quirksManager = GStreamerQuirksManager::singleton();
    if (quirksManager.isEnabled() && quirksManager.needsBufferingPercentageCorrection())
        percentage = quirksManager.correctBufferingPercentage(this, percentage, mode);

    updateBufferingStatus(mode, static_cast<double>(percentage));
}

void MediaPlayerPrivateGStreamer::updateMaxTimeLoaded(double percentage)
{
    MediaTime mediaDuration = duration();
    if (!mediaDuration)
        return;

    m_maxTimeLoaded = MediaTime(percentage * static_cast<double>(toGstUnsigned64Time(mediaDuration)) / 100, GST_SECOND);
    GST_DEBUG_OBJECT(pipeline(), "[Buffering] Updated maxTimeLoaded: %s", toString(m_maxTimeLoaded));
}

void MediaPlayerPrivateGStreamer::updateBufferingStatus(GstBufferingMode mode, double percentage, bool resetHistory, bool shouldUpdateStates)
{
    m_wasBuffering = m_isBuffering;
    m_previousBufferingPercentage = m_bufferingPercentage;

#ifndef GST_DISABLE_GST_DEBUG
    auto modeString = GMallocString::unsafeAdoptFromUTF8(g_enum_to_string(GST_TYPE_BUFFERING_MODE, mode));
    GST_DEBUG_OBJECT(pipeline(), "[Buffering] mode: %s, status: %f%%", modeString.utf8(), percentage);
#endif

    double highWatermark = 100.0;
    double lowWatermark = 100.0;
    if (mode == GST_BUFFERING_STREAM && m_isLegacyPlaybin) {
        highWatermark = 80.0;
        lowWatermark = 20.0;
    }

    // Hysteresis for m_didDownloadFinish.
    if (m_didDownloadFinish && percentage < lowWatermark) {
        GST_TRACE("[Buffering] m_didDownloadFinish: %s, percentage: %f, lowWatermark: %f. Setting m_didDownloadFinish to false",
            boolForPrinting(m_didDownloadFinish), percentage, lowWatermark);
        m_didDownloadFinish = false;
    } else if (!m_didDownloadFinish && percentage >= highWatermark) {
        GST_TRACE("[Buffering] m_didDownloadFinish: %s, percentage: %f, highWatermark: %f. Setting m_didDownloadFinish to true",
            boolForPrinting(m_didDownloadFinish), percentage, highWatermark);
        m_didDownloadFinish = true;
    } else {
        GST_TRACE("[Buffering] m_didDownloadFinish remains %s, lowWatermark: %f, percentage: %f, highWatermark: %f",
            boolForPrinting(m_didDownloadFinish), lowWatermark, percentage, highWatermark);
    }

    // Hysteresis for m_isBuffering.
    if (!m_isBuffering && percentage < lowWatermark) {
        GST_TRACE("[Buffering] m_isBuffering: %s, percentage: %f, lowWatermark: %f. Setting m_isBuffering to true",
            boolForPrinting(m_isBuffering), percentage, lowWatermark);
        m_isBuffering = true;
    } else if (m_isBuffering && percentage >= highWatermark) {
        GST_TRACE("[Buffering] m_isBuffering: %s, percentage: %f, highWatermark: %f. Setting m_isBuffering to false",
            boolForPrinting(m_isBuffering), percentage, highWatermark);
        m_isBuffering = false;
    } else {
        GST_TRACE("[Buffering] m_isBuffering remains %s, lowWatermark: %f, percentage: %f, highWatermark: %f",
            boolForPrinting(m_isBuffering), lowWatermark, percentage, highWatermark);
    }

    if (m_didDownloadFinish)
        m_fillTimer.stop();
    else if (!m_isLiveStream.value_or(false) && m_preload == MediaPlayer::Preload::Auto
        && !isMediaDiskCacheDisabled()) {
        // Should download, so restart the timer.
        m_fillTimer.startRepeating(200_ms);
    }

    m_bufferingPercentage = percentage;

    // resetHistory is used to forget about the past values and set them like the new ones. This is useful when resetting
    // the percentage to 0 before a seek, in order to prevent that setting to be undone by chance in updateStates() if
    // the pipeline is in GST_STATE_CHANGE_ASYNC. We want to make sure that we start from an m_isBuffering true state, so
    // that the change to m_isBuffering false is detected. We want to prevent updateStates() undoing a change to true and
    // keeping m_isBuffering to false, delay it, and when the buffering percentage reaches the high watermark it's ignored
    // because of m_isBuffering being false because of the delay.
    if (resetHistory) {
        m_wasBuffering = m_isBuffering;
        m_previousBufferingPercentage = m_bufferingPercentage;
    }
    updateMaxTimeLoaded(percentage);
    if (shouldUpdateStates)
        updateStates();
    GST_TRACE("[Buffering] Settled results: m_wasBuffering: %s, m_isBuffering: %s, m_previousBufferingPercentage: %d, m_bufferingPercentage: %d",
        boolForPrinting(m_wasBuffering), boolForPrinting(m_isBuffering), m_previousBufferingPercentage, m_bufferingPercentage);
}

#if USE(GSTREAMER_MPEGTS)
void MediaPlayerPrivateGStreamer::processMpegTsSection(GstMpegtsSection* section)
{
    ASSERT(section);

    if (section->section_type == GST_MPEGTS_SECTION_PMT) {
        const GstMpegtsPMT* pmt = gst_mpegts_section_get_pmt(section);
        m_metadataTracks.clear();
        GRefPtr<GPtrArray> streams = pmt->streams;
        for (auto stream : span<GstMpegtsPMTStream*>(streams)) {
            if (stream->stream_type == 0x05 || stream->stream_type >= 0x80) {
                TrackID pid = stream->pid;
                RefPtr<InbandMetadataTextTrackPrivateGStreamer> track = InbandMetadataTextTrackPrivateGStreamer::create(
                    InbandTextTrackPrivate::Kind::Metadata, InbandTextTrackPrivate::CueFormat::Data, String::number(pid));

                // 4.7.10.12.2 Sourcing in-band text tracks
                // If the new text track's kind is metadata, then set the text track in-band metadata track dispatch
                // type as follows, based on the type of the media resource:
                // Let stream type be the value of the "stream_type" field describing the text track's type in the
                // file's program map section, interpreted as an 8-bit unsigned integer. Let length be the value of
                // the "ES_info_length" field for the track in the same part of the program map section, interpreted
                // as an integer as defined by the MPEG-2 specification. Let descriptor bytes be the length bytes
                // following the "ES_info_length" field. The text track in-band metadata track dispatch type must be
                // set to the concatenation of the stream type byte and the zero or more descriptor bytes bytes,
                // expressed in hexadecimal using uppercase ASCII hex digits.
                StringBuilder inbandMetadataTrackDispatchType;
                inbandMetadataTrackDispatchType.append(hex(stream->stream_type, 2));
                GRefPtr<GPtrArray> descriptors = stream->descriptors;
                for (auto descriptor : span<GstMpegtsDescriptor*>(descriptors)) {
                    auto descriptorData = unsafeMakeSpan(descriptor->data, descriptor->length);
                    for (unsigned k = 0; k < descriptor->length; ++k)
                        inbandMetadataTrackDispatchType.append(hex(descriptorData[k], 2));
                }
                track->setInBandMetadataTrackDispatchType(inbandMetadataTrackDispatchType.toString());

                m_metadataTracks.add(stream->pid, track);
                if (RefPtr player = m_player.get())
                    player->addTextTrack(*track);
            }
        }
    } else {
        RefPtr<InbandMetadataTextTrackPrivateGStreamer> track = m_metadataTracks.get(section->pid);
        if (!track)
            return;

        GRefPtr<GBytes> data = adoptGRef(gst_mpegts_section_get_data(section));
        track->addDataCue(currentTime(), currentTime(), span(data));
    }
}
#endif

void MediaPlayerPrivateGStreamer::processTableOfContents(GstMessage* message)
{
    RefPtr player = m_player.get();

    if (player && m_chaptersTrack)
        player->removeTextTrack(*m_chaptersTrack);

    m_chaptersTrack = InbandMetadataTextTrackPrivateGStreamer::create(InbandTextTrackPrivate::Kind::Chapters, InbandTextTrackPrivate::CueFormat::Generic);
    if (player)
        player->addTextTrack(*m_chaptersTrack);

    GRefPtr<GstToc> toc;
    gboolean updated;
    gst_message_parse_toc(message, &toc.outPtr(), &updated);
    ASSERT(toc);

    for (GList* i = gst_toc_get_entries(toc.get()); i; i = i->next)
        processTableOfContentsEntry(static_cast<GstTocEntry*>(i->data));
}

void MediaPlayerPrivateGStreamer::processTableOfContentsEntry(GstTocEntry* entry)
{
    ASSERT(entry);

    auto cue = InbandGenericCue::create();

    gint64 start = -1, stop = -1;
    gst_toc_entry_get_start_stop_times(entry, &start, &stop);

    uint32_t truncatedGstSecond = static_cast<uint32_t>(GST_SECOND);
    if (start != -1)
        cue->setStartTime(MediaTime(static_cast<int64_t>(start), truncatedGstSecond));
    if (stop != -1)
        cue->setEndTime(MediaTime(static_cast<int64_t>(stop), truncatedGstSecond));

    GstTagList* tags = gst_toc_entry_get_tags(entry);
    if (tags) {
        gchar* title = nullptr;
        gst_tag_list_get_string(tags, GST_TAG_TITLE, &title);
        if (title) {
            cue->setContent(String::fromUTF8(title));
            g_free(title);
        }
    }

    m_chaptersTrack->addGenericCue(cue);

    for (GList* i = gst_toc_entry_get_sub_entries(entry); i; i = i->next)
        processTableOfContentsEntry(static_cast<GstTocEntry*>(i->data));
}

void MediaPlayerPrivateGStreamer::configureParsebin(GstElement* parsebin)
{
    // We can save some overhead by not parsing again streams that are already parsed and that
    // the caps match the decoder's. In that case, we can skip creating a parser element in parsebin.
    g_signal_connect(parsebin, "autoplug-select",
        G_CALLBACK(+[](GstElement*, GstPad*, GstCaps* caps, GstElementFactory* factory, MediaPlayerPrivateGStreamer* player) -> unsigned {
            static auto tryAutoPlug = *gstGetAutoplugSelectResult("try"_s);
            static auto skipAutoPlug = *gstGetAutoplugSelectResult("skip"_s);

            auto name = StringView::fromLatin1(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE_CAST(factory)));
            if (name == "webkitthunderparser"_s && !player->isMediaSource())
                return skipAutoPlug;

            auto* structure = gst_caps_get_structure(caps, 0);
            if (!structure)
                return tryAutoPlug;

            // TODO: this already works perfectly well for MediaStream, but in MSE we still plug in a parser despite having
            // already parsed the stream in the append pipeline, because the caps we receive here aren't parsed yet,
            // although it becomes parsed later. We can probably find a way to avoid this extra parsing in MSE too.
            auto isParsed = gstStructureGet<bool>(structure, "parsed"_s);
            if (!isParsed || !*isParsed)
                return tryAutoPlug;

            static auto exposeAutoPlug = *gstGetAutoplugSelectResult("expose"_s);
            auto& scanner = GStreamerRegistryScanner::singleton();
            auto codecName = GMallocString::unsafeAdoptFromUTF8(gst_codec_utils_caps_get_mime_codec(caps));
            auto result = scanner.isCodecSupported(GStreamerRegistryScanner::Configuration::Decoding, codecName.span());
            if (!result.isSupported)
                return tryAutoPlug;

            auto decoderFactoryAcceptsCaps = gst_element_factory_can_sink_any_caps(result.factory.get(), caps);
            GST_DEBUG_OBJECT(player->pipeline(), "Does %" GST_PTR_FORMAT " decoder accept caps %" GST_PTR_FORMAT "? %s", factory, caps, boolForPrinting(decoderFactoryAcceptsCaps));

            if (decoderFactoryAcceptsCaps)
                return exposeAutoPlug;

            return tryAutoPlug;
        }), this);
}

void MediaPlayerPrivateGStreamer::determineContainerTypeFromCaps(const GstCaps* caps)
{
    GST_LOG_OBJECT(m_pipeline.get(), "Determining container type from %" GST_PTR_FORMAT, caps);
    auto name = gstStructureGetName(gst_caps_get_structure(caps, 0));
    if (endsWith(name.span(), "/ogg"_s))
        m_containerType = ContainerType::Ogg;
    else if (endsWith(name.span(), "/webm"_s))
        m_containerType = ContainerType::WebM;
}

void MediaPlayerPrivateGStreamer::configureUriDecodebin2(GstElement* element)
{
    ASSERT(m_isLegacyPlaybin);
    g_signal_connect(element, "autoplug-continue", G_CALLBACK(+[](GstElement*, GstPad*, GstCaps* caps, gpointer userData) -> gboolean {
        auto player = reinterpret_cast<MediaPlayerPrivateGStreamer*>(userData);
        player->determineContainerTypeFromCaps(caps);
        return TRUE;
    }), this);

#if ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER)
    if (CDMFactoryThunder::singleton().supportedKeySystems().isEmpty())
        return;

    // The legacy decodebin2 stack doesn't integrate well with parsebin, so prevent auto-plugging of
    // the webkitthunderparser.
    g_signal_connect(element, "autoplug-select", G_CALLBACK(+[](GstElement*, GstPad*, GstCaps*, GstElementFactory* factory, gpointer) -> unsigned {
        static auto tryAutoPlug = *gstGetAutoplugSelectResult("try"_s);
        static auto skipAutoPlug = *gstGetAutoplugSelectResult("skip"_s);
        auto name = StringView::fromLatin1(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE_CAST(factory)));
        if (name == "webkitthunderparser"_s)
            return skipAutoPlug;
        return tryAutoPlug;
    }), nullptr);
#endif
}

void MediaPlayerPrivateGStreamer::configureElement(GstElement* element)
{
    configureElementPlatformQuirks(element);

    auto name = GMallocString::unsafeAdoptFromUTF8(gst_element_get_name(element));
    String elementClass = String::fromLatin1(unsafeSpan(gst_element_get_metadata(element, GST_ELEMENT_METADATA_KLASS)));
    auto classifiers = elementClass.split('/');

    // In GStreamer 1.20 and older urisourcebin mishandles source elements with dynamic pads. This
    // is not an issue in 1.22. Streams parsing is needed, otherwise decodebin3 might not auto-plug
    // hardware decoders, specially in versions older than 1.24.13 and 1.26.1.
    bool isBlob = m_url.protocolIsBlob();
    bool isDataUri = m_url.protocolIsData();
    if (gst_check_version(1, 22, 0) && startsWith(name.span(), "urisourcebin"_s) && (isBlob || isMediaSource() || isMediaStreamPlayer()))
        g_object_set(element, "use-buffering", FALSE, "parse-streams", TRUE, nullptr);

    if (startsWith(name.span(), "parsebin"_s))
        configureParsebin(element);

    if (startsWith(name.span(), "uridecodebin"_s) && m_isLegacyPlaybin)
        configureUriDecodebin2(element);

    // In case of playbin3 with <video ... preload="auto">, instantiate downloadbuffer element,
    // otherwise the playbin3 would instantiate a queue element instead. When playing blob URIs,
    // configure urisourcebin to setup a ring buffer so that downstream demuxers operate in pull
    // mode. Some demuxers (matroskademux) don't work as well in push mode.
    if (startsWith(name.span(), "urisourcebin"_s) && !m_isLegacyPlaybin && m_preload == MediaPlayer::Preload::Auto) {
        m_urisourceBin = element;
        if (isBlob || isDataUri)
            g_object_set(element, "ring-buffer-max-size", static_cast<guint64>(2 * MB), nullptr);
        else if (!isMediaSource() && !isMediaStreamPlayer())
            g_object_set(element, "download", TRUE, nullptr);

        // Disable download buffering for WebM because often the needed duration is stored at the
        // end of the file, so a seek on HTTP source is needed and some servers mishandle the
        // correspondin range request. See also: https://bugs.webkit.org/show_bug.cgi?id=221622
        g_signal_connect(element, "element-added", G_CALLBACK(+[](GstBin*, GstElement* element, gpointer data) {
            auto name = GMallocString::unsafeAdoptFromUTF8(gst_element_get_name(element));
            if (!startsWith(name.span(), "typefind"_s))
                return;
            g_signal_connect(element, "have-type", G_CALLBACK(+[](GstElement*, unsigned, GstCaps* caps, gpointer userData) {
                auto player = reinterpret_cast<MediaPlayerPrivateGStreamer*>(userData);
                player->determineContainerTypeFromCaps(caps);
                if (player->m_containerType != ContainerType::WebM)
                    return;
                g_object_set(player->m_urisourceBin.get(), "download", FALSE, nullptr);
            }), data);
        }), this);
    }

    // Collect processing time metrics for video decoders and converters.
    if ((classifiers.contains("Converter"_s) || classifiers.contains("Decoder"_s)) && classifiers.contains("Video"_s) && !classifiers.contains("Parser"_s) && !classifiers.contains("Sink"_s))
        webkitGstTraceProcessingTimeForElement(element);

    // This will set the multiqueue size to the default value.
    if (startsWith(name.span(), "uridecodebin"_s))
        g_object_set(element, "buffer-size", 2 * MB, nullptr);

    if (classifiers.contains("Decoder"_s)) {
        if (classifiers.contains("Video"_s))
            configureVideoDecoder(element);
        else if (classifiers.contains("Audio"_s))
            configureAudioDecoder(element);
        return;
    }

    if (isMediaStreamPlayer())
        return;

    if (startsWith(name.span(), "downloadbuffer"_s)) {
        configureDownloadBuffer(element);
        return;
    }

    if (equal(unsafeSpan(G_OBJECT_TYPE_NAME(G_OBJECT(element))), "GstQueue2"_s))
        g_object_set(G_OBJECT(element), "high-watermark", 0.10, nullptr);
}

void MediaPlayerPrivateGStreamer::configureElementPlatformQuirks(GstElement* element)
{
    GST_DEBUG_OBJECT(pipeline(), "Element set-up for %s", GST_ELEMENT_NAME(element));

    OptionSet<ElementRuntimeCharacteristics> characteristics;
    if (isMediaStreamPlayer())
        characteristics.add({ ElementRuntimeCharacteristics::IsMediaStream });
    if (hasVideo())
        characteristics.add({ ElementRuntimeCharacteristics::HasVideo });
    if (hasAudio())
        characteristics.add({ ElementRuntimeCharacteristics::HasAudio });
    if (m_isLiveStream.value_or(false))
        characteristics.add({ ElementRuntimeCharacteristics::IsLiveStream });

    GStreamerQuirksManager::singleton().configureElement(element, WTF::move(characteristics));
}

void MediaPlayerPrivateGStreamer::configureDownloadBuffer(GstElement* element)
{
    auto name = GMallocString::unsafeAdoptFromUTF8(gst_element_get_name(element));
    RELEASE_ASSERT(startsWith(name.span(), "downloadbuffer"_s));

    m_downloadBuffer = element;
    g_signal_connect_swapped(element, "notify::temp-location", G_CALLBACK(downloadBufferFileCreatedCallback), this);

    // Set the GstDownloadBuffer size to our preferred value controls the thresholds for buffering events.
    auto cacheSizeBytesStr = StringView::fromLatin1(std::getenv("WPE_SHELL_MEDIA_DISK_CACHE_SIZE_BYTES"));
    auto cacheSizeBytes = parseInteger<unsigned long>(cacheSizeBytesStr).value_or(100 * KB);
    auto cacheSizeNSecStr = StringView::fromLatin1(std::getenv("WPE_SHELL_MEDIA_DISK_CACHE_SIZE_NSEC"));
    auto cacheSizeNSec = parseInteger<unsigned long long>(cacheSizeNSecStr).value_or(5000000000);
    g_object_set(element, "max-size-bytes", cacheSizeBytes, "max-size-time", cacheSizeNSec, nullptr);

    GUniqueOutPtr<char> oldDownloadTemplate;
    g_object_get(element, "temp-template", &oldDownloadTemplate.outPtr(), nullptr);

#if PLATFORM(WPE)
    auto mediaDiskCachePath = GMallocString::unsafeAdoptFromUTF8(g_strdup(std::getenv("WPE_SHELL_MEDIA_DISK_CACHE_PATH")));
    if (mediaDiskCachePath.isEmpty())
        mediaDiskCachePath = gBuildFilename(G_DIR_SEPARATOR_S, "var", "tmp");
#else
    auto mediaDiskCachePath = gBuildFilename(G_DIR_SEPARATOR_S, "var", "tmp");
#endif

    auto newDownloadTemplate = gBuildFilename(G_DIR_SEPARATOR_S, mediaDiskCachePath, "WebKit-Media-XXXXXX");
    g_object_set(element, "temp-template", newDownloadTemplate.utf8(), nullptr);
    GST_DEBUG_OBJECT(pipeline(), "Reconfigured file download template from '%s' to '%s'", oldDownloadTemplate.get(), newDownloadTemplate.utf8());

    auto newDownloadPrefixPath = makeStringByReplacingAll(newDownloadTemplate.span(), "XXXXXX"_s, ""_s);
    purgeOldDownloadFiles(newDownloadPrefixPath);
}

void MediaPlayerPrivateGStreamer::downloadBufferFileCreatedCallback(MediaPlayerPrivateGStreamer* player)
{
    ASSERT(player->m_downloadBuffer);

    g_signal_handlers_disconnect_by_func(player->m_downloadBuffer.get(), reinterpret_cast<gpointer>(downloadBufferFileCreatedCallback), player);

    GUniqueOutPtr<char> downloadFileChars;
    g_object_get(player->m_downloadBuffer.get(), "temp-location", &downloadFileChars.outPtr(), nullptr);
    auto downloadFile = GMallocString::unsafeAdoptFromUTF8(WTF::move(downloadFileChars));

    if (!FileSystem::deleteFile(String(downloadFile.span()).impl())) [[unlikely]] {
        GST_WARNING("Couldn't unlink media temporary file %s after creation", downloadFile.utf8());
        return;
    }

    GST_DEBUG_OBJECT(player->pipeline(), "Unlinked media temporary file %s after creation", downloadFile.utf8());
}

void MediaPlayerPrivateGStreamer::purgeOldDownloadFiles(const String& downloadFilePrefixPath)
{
    if (downloadFilePrefixPath.isEmpty())
        return;

    auto templateDirectory = FileSystem::parentPath(downloadFilePrefixPath.impl());
    auto templatePrefix = FileSystem::pathFileName(downloadFilePrefixPath.impl());
    for (auto& fileName : FileSystem::listDirectory(templateDirectory)) {
        if (!startsWith(fileName, templatePrefix))
            continue;

        auto filePath = FileSystem::pathByAppendingComponent(templateDirectory, fileName);
        if (!FileSystem::deleteFile(filePath)) [[unlikely]] {
            GST_WARNING("Couldn't unlink legacy media temporary file: %s", filePath);
            continue;
        }

        GST_TRACE("Unlinked legacy media temporary file: %s", filePath);
    }
}

void MediaPlayerPrivateGStreamer::finishSeek()
{
    GST_DEBUG_OBJECT(pipeline(), "[Seek] seeked to %s", toString(m_seekTarget.time));
#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::SeekDone,
        toString(m_seekTarget.time));
#endif
    m_isSeeking = false;
    invalidateCachedPosition();
    if (m_timeOfOverlappingSeek != m_seekTarget.time && m_timeOfOverlappingSeek.isValid()) {
        if (!prepareSeek(SeekTarget { m_timeOfOverlappingSeek })) {
            if (auto seekPromise = std::exchange(m_seekPromise, std::nullopt))
                seekPromise->reject(PlatformMediaError::Cancelled);
        }
        m_timeOfOverlappingSeek = MediaTime::invalidTime();
        return;
    }
    m_timeOfOverlappingSeek = MediaTime::invalidTime();

    // The pipeline can still have a pending state. In this case a position query will fail.
    // Right now we can use m_seekTarget as a fallback.
    m_canFallBackToLastFinishedSeekPosition = true;
    if (auto seekPromise = std::exchange(m_seekPromise, std::nullopt))
        seekPromise->resolve(m_seekTarget.time);

    // Complete a data flow suspension that was deferred because of this seek.
    suspendDataFlowIfNeeded();
}

void MediaPlayerPrivateGStreamer::didPreroll()
{
    // This ensures that the stats reset detection doesn't depend on the webpage voluntarily asking
    // for a stats update. This avoids missing the detection if the stats are updated when playback
    // took so long after seek that the new stats are now higher than the pre-seek ones.
    updateVideoSinkStatistics();

    // A flush seek completes on GST_MESSAGE_ASYNC_DONE (re-preroll), which may not be followed by a
    // GST_MESSAGE_STATE_CHANGED reaching updateStates() — the only other place finishSeek() runs.
    // Complete the seek here so its promise resolves. Skip while the seek is still pending (not yet
    // committed via doSeek()).
    if (m_isSeeking && !m_isSeekPending)
        finishSeek();
}

void MediaPlayerPrivateGStreamer::updateStates()
{
    if (!m_pipeline || m_didErrorOccur)
        return;

    MediaPlayer::NetworkState oldNetworkState = m_networkState;
    MediaPlayer::ReadyState oldReadyState = m_readyState;
    GstState pending, state;
    bool stateReallyChanged = false;
    RefPtr player = m_player.get();

    GstStateChangeReturn getStateResult = gst_element_get_state(m_pipeline.get(), &state, &pending, 250 * GST_NSECOND);
    if (state != m_currentState) {
        m_oldState = m_currentState;
        m_currentState = state;
        stateReallyChanged = true;
    }

    // updateBufferingStatus() must have been called at some point before updateStates() and have set m_wasBuffering, m_isBuffering,
    // m_previousBufferingPercentage and m_bufferingPercentage. We take decisions here based on their values.

    auto& quirksManager = GStreamerQuirksManager::singleton();
    auto eosState = quirksManager.eosMediaPlayerState();

    bool shouldUpdatePlaybackState = false;
    switch (getStateResult) {
    case GST_STATE_CHANGE_SUCCESS: {
        GST_DEBUG_OBJECT(pipeline(), "State: %s, pending: %s", gst_state_get_name(m_currentState), gst_state_get_name(pending));

        // Do nothing if on EOS and state changed to READY to avoid recreating the player
        // on HTMLMediaElement and properly generate the video 'ended' event.
        if (m_isEndReached && m_currentState == GST_STATE_READY && eosState != GST_STATE_READY)
            break;

        m_shouldResetPipeline = m_currentState <= GST_STATE_READY;

        // Update ready and network states.
        switch (m_currentState) {
        case GST_STATE_NULL:
            m_readyState = MediaPlayer::ReadyState::HaveNothing;
            m_networkState = MediaPlayer::NetworkState::Empty;
            break;
        case GST_STATE_READY:
            if (m_isEndReached && eosState == GST_STATE_READY) {
                m_readyState = isMediaStreamPlayer() ? MediaPlayer::ReadyState::HaveCurrentData : MediaPlayer::ReadyState::HaveEnoughData;
                m_networkState = MediaPlayer::NetworkState::Loaded;
            } else {
                m_readyState = MediaPlayer::ReadyState::HaveMetadata;
                m_networkState = MediaPlayer::NetworkState::Empty;
            }
            break;
        case GST_STATE_PAUSED:
            [[fallthrough]];
        case GST_STATE_PLAYING: {
            bool isLooping = player && player->isLooping();
            if (m_wasBuffering) {
                GST_TRACE("[Buffering] m_isBuffering: %s --> %s", boolForPrinting(m_wasBuffering), boolForPrinting(m_isBuffering));

                if (!m_isBuffering) {
                    GST_INFO_OBJECT(pipeline(), "[Buffering] Complete.");
                    m_readyState = MediaPlayer::ReadyState::HaveEnoughData;
                    m_networkState = m_didDownloadFinish ? MediaPlayer::NetworkState::Idle : MediaPlayer::NetworkState::Loading;
                } else {
                    m_readyState = MediaPlayer::ReadyState::HaveCurrentData;
                    m_networkState = MediaPlayer::NetworkState::Loading;
                }
            } else if (m_didDownloadFinish || isLooping) {
                m_readyState = MediaPlayer::ReadyState::HaveEnoughData;
                m_networkState = MediaPlayer::NetworkState::Loaded;
            } else if (!isMediaStreamPlayer() && !m_isLegacyPlaybin && m_readyState < MediaPlayer::ReadyState::HaveFutureData) {
                // playbin3 download buffering support is not as flexible as in playbin2, so we
                // need to manually dispatch ready/network state changes sequentially here.
                m_readyState = MediaPlayer::ReadyState::HaveFutureData;
                m_networkState = MediaPlayer::NetworkState::Loading;
                maybeNotifyClientOfReadyAndNetworkChanges(oldNetworkState, oldReadyState);
                oldReadyState = MediaPlayer::ReadyState::HaveFutureData;
                oldNetworkState = MediaPlayer::NetworkState::Loading;
            } else {
                m_readyState = MediaPlayer::ReadyState::HaveFutureData;
                m_networkState = MediaPlayer::NetworkState::Loading;
            }

            break;
        }
        default:
            ASSERT_NOT_REACHED();
            break;
        }

        bool shouldPauseForBuffering = false;
        // Sync states where needed.
        if (m_currentState == GST_STATE_PAUSED) {
            if (!m_areVolumeAndMuteInitialized) {
                notifyPlayerOfVolumeChange();
                notifyPlayerOfMute();
                m_areVolumeAndMuteInitialized = true;
            }

            if ((m_wasBuffering && !m_isBuffering && !m_isPaused && m_playbackRatePausedState != PlaybackRatePausedState::ManuallyPaused && m_playbackRate)
                || m_playbackRatePausedState == PlaybackRatePausedState::ShouldMoveToPlaying) {
                m_playbackRatePausedState = PlaybackRatePausedState::Playing;
                GST_INFO_OBJECT(pipeline(), "[Buffering] Restarting playback (because of buffering or resuming from zero playback rate)");
                changePipelineState(GST_STATE_PLAYING);
            }
        } else if (m_currentState == GST_STATE_PLAYING) {
            m_isPaused = false;

            shouldPauseForBuffering = (!m_wasBuffering && m_isBuffering && !m_isLiveStream.value_or(false));
            if (!m_playbackRate) {
                GST_INFO_OBJECT(pipeline(), "[Buffering] Pausing stream because of zero playback rate.");
                m_playbackRatePausedState = PlaybackRatePausedState::RatePaused;
                changePipelineState(GST_STATE_PAUSED);
            } else if (shouldPauseForBuffering) {
                GST_INFO_OBJECT(pipeline(), "[Buffering] Pausing stream for buffering.");
                m_playbackRatePausedState = PlaybackRatePausedState::BufferingPaused;
                changePipelineState(GST_STATE_PAUSED);
            }
        } else
            m_isPaused = true;

        GST_DEBUG_OBJECT(pipeline(), "Old state: %s, new state: %s (requested: %s)", gst_state_get_name(m_oldState), gst_state_get_name(m_currentState), gst_state_get_name(m_requestedState));
        if (m_requestedState == GST_STATE_PAUSED && m_currentState == GST_STATE_PAUSED) {
            shouldUpdatePlaybackState = true;
            GST_INFO_OBJECT(pipeline(), "Requested state change to %s was completed", gst_state_get_name(m_currentState));
        }

        if (player && player->isLooping() && m_oldState == GST_STATE_PAUSED && m_currentState == GST_STATE_PLAYING) {
            GST_DEBUG_OBJECT(pipeline(), "Starting a new iteration of a looping media, clearing EOS flag.");
            m_isEndReached = false;
            if (std::exchange(m_isLoopIterationDeferred, false))
                queueLoopIteration();
        }

        if (m_oldState == GST_STATE_PAUSED && m_currentState == GST_STATE_PLAYING && !m_loopWrapRunningTimes.isEmpty())
            scheduleLoopWrap();

        if (isSeamlessSeekingEnabled() && !m_initialSegmentSeekDone && stateReallyChanged
            && m_oldState < GST_STATE_PAUSED && m_currentState == GST_STATE_PAUSED) {
            GST_DEBUG_OBJECT(pipeline(), "Priming segment mode at preroll with a flushing segment seek");
            primeInitialSegmentSeek();
        }

        // Emit play state change notification only when going to PLAYING so that
        // the media element gets a chance to enable its page sleep disabler.
        // Emitting this notification in more cases triggers unwanted code paths
        // and test timeouts.
        if (stateReallyChanged && (m_oldState != m_currentState) && (m_oldState == GST_STATE_PAUSED && m_currentState == GST_STATE_PLAYING) && !shouldPauseForBuffering
            && !m_isSeeking) {
            GST_INFO_OBJECT(pipeline(), "Playback state changed from %s to %s. Notifying the media player client", gst_state_get_name(m_oldState), gst_state_get_name(m_currentState));
            shouldUpdatePlaybackState = true;
        }

        break;
    }
    case GST_STATE_CHANGE_ASYNC:
        GST_DEBUG_OBJECT(pipeline(), "Async: State: %s, pending: %s", gst_state_get_name(m_currentState), gst_state_get_name(pending));
        // Change in progress.

        if (m_currentState == GST_STATE_PAUSED && m_isBuffering) {
            // If we are buffering, we could miss HaveCurrentData state if buffering finished before the transition completes.
            GST_DEBUG_OBJECT(pipeline(), "Async: [Buffering] still buffering, so force HaveCurrentData.");
            m_readyState = MediaPlayer::ReadyState::HaveCurrentData;
            m_networkState = MediaPlayer::NetworkState::Loading;
        }

        // Delay the m_isBuffering change by returning it to its previous value. Without this, the false --> true change
        // would go unnoticed by the code that should trigger a pause.
        if (!m_wasBuffering && m_isBuffering && !m_isPaused && m_playbackRate) {
            GST_TRACE_OBJECT(pipeline(), "[Buffering] Delaying m_isBuffering %s --> %s to force the proper change from not buffering to buffering when the async state change completes.", boolForPrinting(m_wasBuffering), boolForPrinting(m_isBuffering));
            m_isBuffering = m_wasBuffering;
            m_bufferingPercentage = m_previousBufferingPercentage;
        }

        break;
    case GST_STATE_CHANGE_FAILURE:
        GST_DEBUG_OBJECT(pipeline(), "Failure: State: %s, pending: %s", gst_state_get_name(m_currentState), gst_state_get_name(pending));
        // Change failed.
        return;
    case GST_STATE_CHANGE_NO_PREROLL:
        GST_DEBUG_OBJECT(pipeline(), "No preroll: State: %s, pending: %s", gst_state_get_name(m_currentState), gst_state_get_name(pending));

        // Live pipelines go in PAUSED without prerolling.
        m_isLiveStream = true;
        updateDownloadBufferingFlag();

        if (m_currentState == GST_STATE_READY)
            m_readyState = MediaPlayer::ReadyState::HaveNothing;
        else if (m_currentState == GST_STATE_PAUSED)
            m_isPaused = true;
        else if (m_currentState == GST_STATE_PLAYING)
            m_isPaused = false;

        if (!m_isPaused && m_playbackRate)
            changePipelineState(GST_STATE_PLAYING);

        m_networkState = MediaPlayer::NetworkState::Loading;

        if (!isMediaStreamPlayer() && m_isLiveStream.value_or(false) && m_readyState < MediaPlayer::ReadyState::HaveEnoughData
            && m_currentState >= GST_STATE_PAUSED) {
            GST_DEBUG_OBJECT(pipeline(), "live stream reached %s", gst_state_get_name(m_currentState));
            m_readyState = MediaPlayer::ReadyState::HaveEnoughData;
            if (player)
                player->readyStateChanged();
        }
        break;
    default:
        GST_DEBUG_OBJECT(pipeline(), "Else : %d", getStateResult);
        break;
    }

    m_requestedState = GST_STATE_VOID_PENDING;

    if (player && shouldUpdatePlaybackState)
        player->playbackStateChanged();

    maybeNotifyClientOfReadyAndNetworkChanges(oldNetworkState, oldReadyState);

    if (getStateResult == GST_STATE_CHANGE_SUCCESS && m_currentState >= GST_STATE_PAUSED) {
        updatePlaybackRate();
        if (player && m_isSeekPending) {
            GST_DEBUG_OBJECT(pipeline(), "[Seek] committing pending seek to %s", toString(m_seekTarget.time));
            m_isSeekPending = false;
            m_isSeeking = doSeek(m_seekTarget, player->rate());
            if (!m_isSeeking) {
                invalidateCachedPosition();
                GST_DEBUG_OBJECT(pipeline(), "[Seek] seeking to %s failed", toString(m_seekTarget.time));
            }
        } else if (m_isSeeking && !(state == GST_STATE_PLAYING && pending == GST_STATE_PAUSED))
            finishSeek();
    }

    if (m_ongoingReturnFromSuspendedState != GST_STATE_VOID_PENDING && getStateResult == GST_STATE_CHANGE_SUCCESS && m_currentState == m_ongoingReturnFromSuspendedState) {
        m_ongoingReturnFromSuspendedState = GST_STATE_VOID_PENDING;
        if (m_positionToResume.isValid()) {
            auto resumedPosition = std::exchange(m_positionToResume, MediaTime::invalidTime());
            GST_DEBUG_OBJECT(pipeline(), "State successfully resumed to %s, now seeking back to position %f", gst_state_get_name(m_currentState), resumedPosition.toDouble());
            doSeek(SeekTarget { resumedPosition }, m_playbackRate);
        }
    }

    // Complete a data flow suspension that was deferred until the pipeline was paused and prerolled.
    suspendDataFlowIfNeeded();
}

void MediaPlayerPrivateGStreamer::mediaLocationChanged(GstMessage* message)
{
    const GstStructure* structure = gst_message_get_structure(message);
    if (!structure)
        return;

    // This structure can contain:
    // - both a new-location string and embedded locations structure
    // - or only a new-location string.
    m_mediaLocations.reset(gst_structure_copy(structure));
    const GValue* locations = gst_structure_get_value(m_mediaLocations.get(), "locations");

    if (locations)
        m_mediaLocationCurrentIndex = static_cast<int>(gst_value_list_get_size(locations)) - 1;

    loadNextLocation();
}

bool MediaPlayerPrivateGStreamer::loadNextLocation()
{
    if (!m_mediaLocations)
        return false;

    const GValue* locations = gst_structure_get_value(m_mediaLocations.get(), "locations");
    UTF8CStringView newLocation;

    if (!locations) {
        // Fallback on new-location string.
        newLocation = gstStructureGetString(m_mediaLocations.get(), "new-location"_s);
        if (!newLocation)
            return false;
    }

    if (newLocation.isEmpty()) {
        if (m_mediaLocationCurrentIndex < 0) {
            m_mediaLocations.reset();
            return false;
        }

        const GValue* location = gst_value_list_get_value(locations, m_mediaLocationCurrentIndex);
        const GstStructure* structure = gst_value_get_structure(location);

        if (!structure) {
            m_mediaLocationCurrentIndex--;
            return false;
        }

        newLocation = gstStructureGetString(structure, "new-location"_s);
    }

    if (!newLocation.isEmpty()) {
        // Found a candidate. new-location is not always an absolute url
        // though. We need to take the base of the current url and
        // append the value of new-location to it.
        URL baseURL = gst_uri_is_valid(newLocation.utf8()) ? URL() : m_url;
        URL newURL = URL(baseURL, StringImpl::create(newLocation.span()).get());

        GUniqueOutPtr<gchar> playbinURLStr;
        g_object_get(m_pipeline.get(), "current-uri", &playbinURLStr.outPtr(), nullptr);
        URL playbinURL { String(byteCast<char8_t>(unsafeSpan(playbinURLStr.get()))).releaseImpl() };

        if (playbinURL == newURL) {
            GST_DEBUG_OBJECT(pipeline(), "Playbin already handled redirection.");

            m_url = playbinURL;

            return true;
        }

        GST_DEBUG_OBJECT(pipeline(), "Setting pipeline to READY state before loading new url.");
        changePipelineState(GST_STATE_READY);
        auto securityOrigin = SecurityOrigin::create(m_url);
        if (securityOrigin->canRequest(newURL, originAccessPatternsForWebProcessOrEmpty())) {
            GST_INFO_OBJECT(pipeline(), "New media url: %s", newURL.string());

            RefPtr player = m_player.get();

            // Reset player states.
            m_networkState = MediaPlayer::NetworkState::Loading;
            m_readyState = MediaPlayer::ReadyState::HaveNothing;
            if (player) {
                player->networkStateChanged();
                player->readyStateChanged();
            }

            // Reset pipeline state.
            m_shouldResetPipeline = true;

            GstState state;
            gst_element_get_state(m_pipeline.get(), &state, nullptr, 0);
            if (state <= GST_STATE_READY) {
                // Set the new uri and start playing.
                setPlaybinURL(newURL);
                changePipelineState(GST_STATE_PLAYING);
                return true;
            }
        } else
            GST_INFO_OBJECT(pipeline(), "Not allowed to load new media location: %s", newURL.string());
    }
    m_mediaLocationCurrentIndex--;
    return false;
}

bool MediaPlayerPrivateGStreamer::ended() const
{
    return m_isEndReached;
}

void MediaPlayerPrivateGStreamer::recalculateDurationIfNeeded() const
{
    // From the HTMLMediaElement spec.
    // If an "infinite" stream ends for some reason, then the duration would change from positive Infinity to the time
    // of the last frame or sample in the stream, and the durationchange event would be fired.

    MediaTime now = currentTime();
    MediaTime currentDuration = duration();

    auto cacheNewDuration = [&](const MediaTime& now) {
        if (now == currentDuration)
            return;
        GST_DEBUG_OBJECT(pipeline(), "HTMLMediaElement duration previously infinite or unknown (e.g. live stream or unknown duration), setting it to current position.");
        m_cachedDuration = now;
        if (RefPtr player = m_player.get())
            player->durationChanged();
    };
    if (!currentDuration.isFinite() || (currentDuration.isValid() && currentDuration < now)) {
        cacheNewDuration(now);
        return;
    }

    auto isPipelineWaitingPreroll = this->isPipelineWaitingPreroll();
    if (m_isEndReached && m_playbackRate > 0 && !isPipelineWaitingPreroll) {
        GstClockTime gstreamerPosition = gstreamerPositionFromSinks();
        if (GST_CLOCK_TIME_IS_VALID(gstreamerPosition)) {
            now = MediaTime(gstreamerPosition, GST_SECOND);
            if (now > currentDuration) {
                cacheNewDuration(now);
                return;
            }
        }
    }

}

void MediaPlayerPrivateGStreamer::didEnd()
{
    RefPtr player = m_player.get();
    if (!player) [[unlikely]]
        return;

    invalidateCachedPosition();
    GST_INFO_OBJECT(pipeline(), "Playback ended");
    m_isEndReached = true;
    recalculateDurationIfNeeded();

    // Reaching EOS mid-seek means updateStates() won't call finishSeek(), leaving the
    // seek promise (and the "seeked" event) hanging. Complete it here.
    if (m_isSeeking)
        finishSeek();

    if (!isMediaStreamPlayer()) {
        // Synchronize position and duration values to not confuse the
        // HTMLMediaElement. In some cases like reverse playback the
        // position is not always reported as 0 for instance.
        if (!m_isSeeking) {
            setCachedPosition(m_playbackRate > 0 ? duration() : MediaTime::zeroTime());
            GST_DEBUG("Position adjusted: %s", currentTime().toString());
        }
    }

    // Now that playback has ended it's NOT a safe time to send a SELECT_STREAMS event. In fact, as of GStreamer 1.16,
    // playbin3 will crash on a GStreamer assertion (combine->sinkpad being unexpectedly null) if we try. Instead, wait
    // until we get the initial STREAMS_SELECTED message one more time.
    m_waitingForStreamsSelectedEvent = true;

    if (!player->isLooping() && !isMediaSource()) {
        m_isPaused = true;

        // Some platforms require the EOS'd pipeline to remain in PAUSED state. This was added in
        // https://commits.webkit.org/270766@main. In https://bugs.webkit.org/show_bug.cgi?id=310895
        // the behaviour was made tweakable using the Quirks system. All quirks excepted the
        // Qualcomm quirk keep the behavior of pausing the pipeline at EOS.
        auto& quirksManager = GStreamerQuirksManager::singleton();
        auto eosState = quirksManager.eosMediaPlayerState();
        GST_DEBUG_OBJECT(pipeline(), "Setting EOS state to %s", gst_state_get_name(eosState));
        changePipelineState(eosState);

        m_didDownloadFinish = false;
        configureMediaStreamAudioTracks();
    }

    timeChanged();
#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::EndOfStream);
#endif
}

void MediaPlayerPrivateGStreamer::maybeNotifyClientOfReadyAndNetworkChanges(MediaPlayerEnums::NetworkState oldNetworkState, MediaPlayerEnums::ReadyState oldReadyState)
{
    RefPtr player = m_player;
    if (!player)
        return;

    if (m_networkState != oldNetworkState) {
        GST_DEBUG_OBJECT(pipeline(), "Network state changed from %s to %s", convertEnumerationToString(oldNetworkState), convertEnumerationToString(m_networkState));
        player->networkStateChanged();
    }

    if (m_readyState != oldReadyState) {
        GST_DEBUG_OBJECT(pipeline(), "Ready state changed from %s to %s", convertEnumerationToString(oldReadyState), convertEnumerationToString(m_readyState));
        player->readyStateChanged();
    }
}

void MediaPlayerPrivateGStreamer::getSupportedTypes(HashSet<String>& types)
{
    GStreamerRegistryScanner::getSupportedDecodingTypes(types);
}

MediaPlayer::SupportsType MediaPlayerPrivateGStreamer::supportsType(const MediaEngineSupportParameters& parameters)
{
    MediaPlayer::SupportsType result = MediaPlayer::SupportsType::IsNotSupported;
#if ENABLE(MEDIA_SOURCE)
    // MediaPlayerPrivateGStreamerMSE is in charge of mediasource playback, not us.
    if (parameters.platformType == PlatformMediaDecodingType::MediaSource)
        return result;
#endif

    if (parameters.platformType == PlatformMediaDecodingType::MediaStream) {
#if ENABLE(MEDIA_STREAM)
        return MediaPlayer::SupportsType::IsSupported;
#else
        return result;
#endif
    }

    if (!parameters.type)
        return result;

    // This player doesn't support pictures rendering.
    if (parameters.type->essence().startsWith("image"_s))
        return result;

#if USE(EXTERNAL_HOLEPUNCH)
    HashSet<String> externalHolePunchTypes;
    MediaPlayerPrivateHolePunch::getSupportedTypes(externalHolePunchTypes);
    if (externalHolePunchTypes.contains(parameters.type->essence()))
        return result;
#endif

    if (!ensureGStreamerInitialized())
        return result;

    GST_DEBUG("Checking mime-type \"%s\"", parameters.type->serialize());

    registerWebKitGStreamerElements();

    auto& gstRegistryScanner = GStreamerRegistryScanner::singleton();
    result = gstRegistryScanner.isMIMETypeSupported(GStreamerRegistryScanner::Configuration::Decoding, *parameters.type, parameters.contentTypesRequiringHardwareSupport);

    GST_DEBUG("Supported: %s", convertEnumerationToString(result));
    return result;
}

bool isMediaDiskCacheDisabled()
{
    static bool result = false;
#if PLATFORM(WPE)
    static std::once_flag once;
    std::call_once(once, []() {
        auto shouldDisableMediaDiskCache = StringView::fromLatin1(std::getenv("WPE_SHELL_DISABLE_MEDIA_DISK_CACHE"));
        if (!shouldDisableMediaDiskCache.isEmpty()) {
            result = shouldDisableMediaDiskCache == "1"_s || equalLettersIgnoringASCIICase(shouldDisableMediaDiskCache, "true"_s)
                || equalLettersIgnoringASCIICase(shouldDisableMediaDiskCache, "t"_s);
        }
    });
#endif
    GST_DEBUG("Should disable media disk cache: %s", boolForPrinting(result));
    return result;
}

void MediaPlayerPrivateGStreamer::updateDownloadBufferingFlag()
{
    if (!m_pipeline)
        return;

    unsigned flags;
    g_object_get(m_pipeline.get(), "flags", &flags, nullptr);

    unsigned flagDownload = getGstPlayFlag("download");

    auto disableDownloading = [&] {
        GST_INFO_OBJECT(m_pipeline.get(), "Disabling on-disk buffering");
        g_object_set(m_pipeline.get(), "flags", flags & ~flagDownload, nullptr);
        m_fillTimer.stop();
    };

    RefPtr player = m_player.get();
    if (player && player->isLooping()) {
        // See also: https://gitlab.freedesktop.org/gstreamer/gstreamer/-/issues/3129
        GST_DEBUG_OBJECT(pipeline(), "Media is looping. Disabling deadlock-prone on-disk buffering");
        disableDownloading();
        return;
    }

    if (m_url.protocolIsBlob()) {
        GST_DEBUG_OBJECT(pipeline(), "Blob URI detected. Disabling on-disk buffering");
        disableDownloading();
        return;
    }

    if (m_url.protocolIsData()) {
        GST_DEBUG_OBJECT(pipeline(), "Data URI detected. Disabling on-disk buffering");
        disableDownloading();
        return;
    }

    // We don't want to stop downloading if we already started it.
    if (flags & flagDownload && m_readyState > MediaPlayer::ReadyState::HaveNothing && !m_shouldResetPipeline) {
        GST_DEBUG_OBJECT(pipeline(), "Download already started, not starting again");
        return;
    }

    bool diskCacheDisabled = isMediaDiskCacheDisabled();
    GST_DEBUG_OBJECT(pipeline(), "Media on-disk cache is %s", (diskCacheDisabled) ? "disabled" : "enabled");

    bool shouldDownload = !m_isLiveStream.value_or(false) && m_preload == MediaPlayer::Preload::Auto && !diskCacheDisabled;
    if (shouldDownload) {
        GST_INFO_OBJECT(pipeline(), "Enabling on-disk buffering");
        g_object_set(m_pipeline.get(), "flags", flags | flagDownload, nullptr);
        m_fillTimer.startRepeating(200_ms);
    } else
        disableDownloading();
}

void MediaPlayerPrivateGStreamer::setPlaybackFlags(bool isMediaStream)
{
    unsigned hasAudio = getGstPlayFlag("audio");
    unsigned hasVideo = getGstPlayFlag("video");
    unsigned hasText = getGstPlayFlag("text");
    unsigned hasNativeVideo = getGstPlayFlag("native-video");
    unsigned hasNativeAudio = getGstPlayFlag("native-audio");
    unsigned hasSoftwareColorBalance = getGstPlayFlag("soft-colorbalance");
    unsigned hasDeinterlace = getGstPlayFlag("deinterlace");

    unsigned flags = 0;
    g_object_get(pipeline(), "flags", &flags, nullptr);
    GST_TRACE_OBJECT(pipeline(), "default flags %x", flags);
    flags = flags & ~hasText;
    flags = flags & ~hasNativeAudio;
    flags = flags & ~hasNativeVideo;
    flags = flags & ~hasSoftwareColorBalance;
    flags = flags & ~hasDeinterlace;

    if (isMediaStream)
        flags = flags & ~getGstPlayFlag("buffering");

    unsigned additionalFlags = GStreamerQuirksManager::singleton().getAdditionalPlaybinFlags();
    hasText &= additionalFlags;
    hasSoftwareColorBalance &= additionalFlags;
    hasNativeVideo &= additionalFlags;
    hasNativeAudio &= additionalFlags;

    if (!m_isUsingFallbackVideoSink) {
        GST_INFO_OBJECT(pipeline(), "Hardware-accelerated video rendering is enabled, so enabling native-video as well");
        hasNativeVideo = getGstPlayFlag("native-video");
        hasSoftwareColorBalance = 0;
        hasDeinterlace = 0;
    }

    GST_INFO_OBJECT(pipeline(), "text %s, audio %s (native %s), video %s (native %s, software color balance %s, deinterlace: %s)", boolForPrinting(hasText),
        boolForPrinting(hasAudio), boolForPrinting(hasNativeAudio), boolForPrinting(hasVideo), boolForPrinting(hasNativeVideo),
        boolForPrinting(hasSoftwareColorBalance), boolForPrinting(hasDeinterlace));
    flags |= hasText | hasAudio | hasVideo | hasNativeVideo | hasNativeAudio | hasSoftwareColorBalance | hasDeinterlace;
    g_object_set(pipeline(), "flags", flags, nullptr);
    GST_DEBUG_OBJECT(pipeline(), "Current pipeline flags 0x%x", flags);

    if (m_shouldPreservePitch && hasAudio && hasNativeAudio) {
        GST_WARNING_OBJECT(pipeline(), "can't preserve pitch with native audio");
        setPreservesPitch(false);
    }
}

void MediaPlayerPrivateGStreamer::createGSTPlayBin(const URL& url)
{
    RefPtr player = m_player.get();
    if (!player)
        return;

    GST_INFO("Creating pipeline for %s player", player->isVideoPlayer() ? "video" : "audio");

    // MSE, Blob and Mediastream require playbin3. Regular playback uses playbin3 if GStreamer >=
    // 1.28.0 is detected, unless the WEBKIT_GST_USE_PLAYBIN2 environment variable is set to 1.
    ASCIILiteral playbinName = "playbin3"_s;
    auto usePlaybin2Override = StringView::fromLatin1(g_getenv("WEBKIT_GST_USE_PLAYBIN2"));
    auto usePlaybin2 = usePlaybin2Override ? parseInteger<unsigned>(usePlaybin2Override) : std::nullopt;
    bool isMediaStream = url.protocolIs("mediastream"_s);
    bool isBlob = url.protocolIsBlob();
    if ((usePlaybin2.value_or(0) || !gst_check_version(1, 28, 0)) && !isMediaSource() && !isMediaStream && !isBlob)
        playbinName = "playbin"_s;

    ASSERT(!m_pipeline);

    auto elementId = player->elementId();
    if (elementId.isEmpty())
        elementId = "media-player"_s;

    ASCIILiteral type = isMediaSource() ? "mse"_s : isMediaStream ? "mediastream"_s : isBlob ? "blob"_s : "regular"_s;

    m_isLegacyPlaybin = playbinName == "playbin"_s;

    static Atomic<uint32_t> pipelineId;

    // Keep track of the original pipeline name because the MediaElement might be renamed, leading to the pipeline being renamed as well.
    m_originalPipelineName = makeString(type, '-', elementId, '-', pipelineId.exchangeAdd(1));
    m_pipeline = makeGStreamerElement(playbinName, m_originalPipelineName);
    if (!m_pipeline) {
        GST_WARNING("%s not found, make sure to install gst-plugins-base", playbinName.characters());
        loadingFailed(MediaPlayer::NetworkState::FormatError, MediaPlayer::ReadyState::HaveNothing, true);
        return;
    }

#if !RELEASE_LOG_DISABLED && !defined(GST_DISABLE_GST_DEBUG)
    auto identifier = makeString(LOGIDENTIFIER.objectIdentifier);
    GST_INFO_OBJECT(m_pipeline.get(), "WebCore logs identifier for this pipeline is: %s", identifier.convertToASCIIUppercase());
#endif
    registerActivePipeline(m_pipeline, m_originalPipelineName);

    if (isMediaStream) {
        GRefPtr clock = adoptGRef(gst_system_clock_obtain());
        gst_pipeline_use_clock(GST_PIPELINE(m_pipeline.get()), clock.get());
        gst_element_set_base_time(m_pipeline.get(), 0);
        gst_element_set_start_time(m_pipeline.get(), GST_CLOCK_TIME_NONE);
    }

    auto streamVolume = GST_STREAM_VOLUME(m_pipeline.get());

    // We don't set the initial volume because we trust the sink to keep it for us. See
    // https://bugs.webkit.org/show_bug.cgi?id=118974 for more information.
    if (!player->platformVolumeConfigurationRequired()) {
        GST_DEBUG_OBJECT(pipeline(), "Setting stream volume to %f", player->volume());
        gst_stream_volume_set_volume(streamVolume, GST_STREAM_VOLUME_FORMAT_LINEAR, static_cast<double>(player->volume()));
    } else
        GST_DEBUG_OBJECT(pipeline(), "Not setting stream volume, trusting system one");

    m_isMuted = player->muted();
    GST_DEBUG_OBJECT(pipeline(), "Setting stream muted %s", boolForPrinting(m_isMuted));
    g_object_set(streamVolume, "mute", static_cast<gboolean>(m_isMuted), nullptr);

    g_signal_connect_swapped(streamVolume, "notify::volume", G_CALLBACK(volumeChangedCallback), this);
    g_signal_connect_swapped(streamVolume, "notify::mute", G_CALLBACK(muteChangedCallback), this);

    GST_INFO_OBJECT(pipeline(), "Using legacy playbin element: %s", boolForPrinting(m_isLegacyPlaybin));

    // Let also other listeners subscribe to (application) messages in this bus.
    GRefPtr bus = adoptGRef(gst_pipeline_get_bus(GST_PIPELINE(m_pipeline.get())));
    gst_bus_enable_sync_message_emission(bus.get());
    connectSimpleBusMessageCallback(m_pipeline.get(), [weakThis = ThreadSafeWeakPtr { *this }](GstMessage* message) {
        RefPtr player = weakThis.get();
        if (!player)
            return;
        player->handleMessage(message);
    });

    g_signal_connect_swapped(bus.get(), "sync-message::need-context", G_CALLBACK(+[](MediaPlayerPrivateGStreamer* player, GstMessage* message) {
        player->handleNeedContextMessage(message);
    }), this);

    g_signal_connect_swapped(bus.get(), "message::segment-done", G_CALLBACK(+[](MediaPlayerPrivateGStreamer* player, GstMessage*) {
        callOnMainThread([weakThis = ThreadSafeWeakPtr { *player }] {
            if (RefPtr self = weakThis)
                self->handleSegmentDone();
        });
    }), this);

    g_signal_connect_swapped(bus.get(), "sync-message::stream-collection", G_CALLBACK(+[](MediaPlayerPrivateGStreamer* player, GstMessage* message) {
        player->handleStreamCollectionMessage(message);
    }), this);

    g_object_set(m_pipeline.get(), "mute", static_cast<gboolean>(player->muted()), nullptr);

    // From GStreamer 1.22.0, uridecodebin3 is created in playbin3's _init(), so "element-setup" isn't called with it.
    if (!m_isLegacyPlaybin && gst_check_version(1, 22, 0)) {
        if (GRefPtr uriDecodeBin3 = adoptGRef(gst_bin_get_by_name(GST_BIN_CAST(m_pipeline.get()), "uridecodebin3")))
            configureElement(uriDecodeBin3.get());
    }

    g_signal_connect(GST_BIN_CAST(m_pipeline.get()), "element-setup", G_CALLBACK(+[](GstBin*, GstElement* element, MediaPlayerPrivateGStreamer* player) {
        player->configureElement(element);
    }), this);

    g_signal_connect_swapped(m_pipeline.get(), "source-setup", G_CALLBACK(sourceSetupCallback), this);

    if (auto* textCombiner = webkitTextCombinerNew())
        g_object_set(m_pipeline.get(), "text-stream-combiner", textCombiner, nullptr);

    m_textSink = webkitTextSinkNew(*this);
    ASSERT(m_textSink);

    g_object_set(m_pipeline.get(), "text-sink", m_textSink.get(), nullptr);

    if (!m_audioSink)
        m_audioSink = createAudioSink();

    g_object_set(m_pipeline.get(), "audio-sink", m_audioSink.get(), "video-sink", createVideoSink(), nullptr);
    installAudioSinkLoopProbe();

    setPlaybackFlags(isMediaStream);

    if (m_shouldPreservePitch && !isMediaStream && !GStreamerQuirksManager::singleton().needsCustomInstantRateChange()) {
        if (auto* scale = makeGStreamerElement("scaletempo"_s))
            g_object_set(m_pipeline.get(), "audio-filter", scale, nullptr);
    }

    managePlayerSuspend();
#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportDrmInfo(getDrm());
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Create);
#endif
}

void MediaPlayerPrivateGStreamer::setupCodecProbe(GstElement* element)
{
    GRefPtr sinkPad = adoptGRef(gst_element_get_static_pad(element, "sink"));
    auto probe = PadProbeHandle<MediaPlayerPrivateGStreamer>::create(*this, WTF::move(sinkPad), GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, [](const auto& player, const auto& pad, auto info) -> GstPadProbeReturn {
        auto* event = gst_pad_probe_info_get_event(info);
        if (GST_EVENT_TYPE(event) != GST_EVENT_CAPS)
            return GST_PAD_PROBE_OK;

        GstCaps* caps;
        gst_event_parse_caps(event, &caps);
        auto codec = GMallocString::unsafeAdoptFromUTF8(gst_codec_utils_caps_get_mime_codec(caps));
        if (!codec)
            return GST_PAD_PROBE_REMOVE;

        std::optional<TrackID> streamId(getStreamIdFromPad(pad));
        if (!streamId) [[unlikely]] {
            // FIXME: This is a workaround for https://bugs.webkit.org/show_bug.cgi?id=256428.
            GST_WARNING_OBJECT(player->pipeline(), "Caps event received before stream-start. This shouldn't happen!");
            return GST_PAD_PROBE_REMOVE;
        }

        GST_INFO_OBJECT(player->pipeline(), "Setting codec for stream %" PRIu64 " to %s", streamId.value(), codec.utf8());
        {
            Locker locker { player->m_codecsLock };
            player->m_codecs.add(streamId.value(), String(codec.span()));
        }
        return GST_PAD_PROBE_REMOVE;
    });
    {
        Locker locker { m_decoderConfigurationLock };
        m_codecProbes.append(WTF::move(probe));
    }
}

void MediaPlayerPrivateGStreamer::configureAudioDecoder(GstElement* decoder)
{
    // GstAudioDecoder raises a fatal error on EOS when it only received stream headers.
    GRefPtr sinkPad = adoptGRef(gst_element_get_static_pad(decoder, "sink"));
    gst_pad_add_probe(sinkPad.get(), static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM), [](GstPad* pad, GstPadProbeInfo* info, gpointer) -> GstPadProbeReturn {
        if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER)
            return GST_BUFFER_FLAG_IS_SET(GST_PAD_PROBE_INFO_BUFFER(info), GST_BUFFER_FLAG_HEADER) ? GST_PAD_PROBE_OK : GST_PAD_PROBE_REMOVE;

        auto* event = gst_pad_probe_info_get_event(info);
        if (GST_EVENT_TYPE(event) != GST_EVENT_EOS)
            return GST_PAD_PROBE_OK;

        GRefPtr element = adoptGRef(gst_pad_get_parent_element(pad));
        if (!element) [[unlikely]]
            return GST_PAD_PROBE_OK;

        GRefPtr srcPad = adoptGRef(gst_element_get_static_pad(element.get(), "src"));
        if (!srcPad)
            return GST_PAD_PROBE_OK;

        gst_pad_push_event(srcPad.get(), gst_event_ref(event));
        return GST_PAD_PROBE_DROP;
    }, nullptr, nullptr);

    setupCodecProbe(decoder);

    if (isMediaStreamPlayer())
        configureMediaStreamAudioDecoder(decoder);
}

void MediaPlayerPrivateGStreamer::configureVideoDecoder(GstElement* decoder)
{
    auto name = GMallocString::unsafeAdoptFromUTF8(gst_element_get_name(decoder));
    if (startsWith(name.span(), "v4l2"_s))
        m_videoDecoderPlatform = GstVideoDecoderPlatform::Video4Linux;
    else if (startsWith(name.span(), "imxvpudec"_s))
        m_videoDecoderPlatform = GstVideoDecoderPlatform::ImxVPU;
    else if (startsWith(name.span(), "omx"_s))
        m_videoDecoderPlatform = GstVideoDecoderPlatform::OpenMAX;
    else if (gstElementFactoryEquals(decoder, "qtic2vdec"_s) || startsWith(name.span(), "c2vdec"_s))
        m_videoDecoderPlatform = GstVideoDecoderPlatform::Qualcomm;

    if (gstElementMatchesFactoryAndHasProperty(decoder, "avdec*"_s, "max-threads"_s)) {
        // Set the decoder maximum number of threads to a low, fixed value, not depending on the
        // platform. This also helps with processing metrics gathering. When using the default value
        // the decoder introduces artificial processing latency reflecting the maximum number of threads.
        g_object_set(decoder, "max-threads", 2, nullptr);
    } else {
        // WebKitMediaSrc is emitting still-frame events to work around stalls caused by avdec_* decoders.
        // It does so regardless of the decoder we are actually using (see details in the comment there).
        // For any other decoder, we need to attach a probe dropping these events.
        GRefPtr sinkPad = adoptGRef(gst_element_get_static_pad(decoder, "sink"));
        gst_pad_add_probe(sinkPad.get(), GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, [](GstPad*, GstPadProbeInfo* info, gpointer) -> GstPadProbeReturn {
            if (gst_video_event_parse_still_frame(gst_pad_probe_info_get_event(info), nullptr))
                return GST_PAD_PROBE_DROP;
            return GST_PAD_PROBE_OK;
        }, nullptr, nullptr);
    }

    if (gstObjectHasProperty(decoder, "max-errors"_s))
        g_object_set(decoder, "max-errors", 0, nullptr);

    setupCodecProbe(decoder);

    if (!isMediaStreamPlayer())
        return;

    configureMediaStreamVideoDecoder(decoder);
}

bool MediaPlayerPrivateGStreamer::didPassCORSAccessCheck() const
{
    if (WEBKIT_IS_WEB_SRC(m_source.get()))
        return webKitSrcPassedCORSAccessCheck(WEBKIT_WEB_SRC_CAST(m_source.get()));
    return false;
}

bool MediaPlayerPrivateGStreamer::canSaveMediaData() const
{
    if (m_isLiveStream.value_or(false))
        return false;

    if (m_url.protocolIsFile())
        return true;

    if (m_url.protocolIsInHTTPFamily())
        return true;

    return false;
}

void MediaPlayerPrivateGStreamer::eosTimerFired()
{
    GST_DEBUG_OBJECT(pipeline(), "In PAUSED for too long. Releasing pipeline resources.");
    tearDown(true);
#if ENABLE(MEDIA_TELEMETRY)
    MediaTelemetryReport::singleton().reportPlaybackState(MediaTelemetryReport::AVPipelineState::Destroy);
#endif
}

void MediaPlayerPrivateGStreamer::acceleratedRenderingStateChanged()
{
    RefPtr player = m_player.get();
    m_canRenderingBeAccelerated = player && player->acceleratedCompositingEnabled();
}

bool MediaPlayerPrivateGStreamer::performTaskAtTime(Function<void(const MediaTime&)>&& task, const MediaTime& time)
{
    ASSERT(isMainThread());

    // Ignore the cases when the time isn't marching on or the position is unknown.
    MediaTime currentTime = playbackPosition();
    if (!m_pipeline || m_didErrorOccur || m_isSeeking || m_isPaused || !m_playbackRate)
        return false;

    std::optional<Function<void()>> taskToSchedule;
    {
        DataMutexLocker taskAtMediaTimeScheduler { m_TaskAtMediaTimeSchedulerDataMutex };
        taskAtMediaTimeScheduler->setTask([weakThis = ThreadSafeWeakPtr { *this }, task = WTF::move(task)]() mutable {
            if (RefPtr protectedThis = weakThis.get())
                task(protectedThis->currentTime());
        }, time, m_playbackRate >= 0 ? TaskAtMediaTimeScheduler::Forward : TaskAtMediaTimeScheduler::Backward);
        taskToSchedule = taskAtMediaTimeScheduler->checkTaskForScheduling(currentTime);
    }

    // Dispatch the task if the time is already reached. Dispatching instead of directly running the
    // task prevents infinite recursion in case the task calls performTaskAtTime() internally.
    if (taskToSchedule)
        RunLoop::mainSingleton().dispatch(WTF::move(taskToSchedule.value()));

    return true;
}

void MediaPlayerPrivateGStreamer::isLoopingChanged()
{
#ifndef GST_DISABLE_GST_DEBUG
    RefPtr player = m_player.get();
    GST_DEBUG_OBJECT(m_pipeline.get(), "Looping attribute changed to: %s", player ? boolForPrinting(player->isLooping()) : nullptr);
#endif
}

#if USE(COORDINATED_GRAPHICS)
void MediaPlayerPrivateGStreamer::setPlatformLayerBufferProxy(Ref<CoordinatedPlatformLayerBufferProxy>&& proxy)
{
    m_contentsBufferProxy = WTF::move(proxy);
    // Push any pending frame if needed.
    if (isHolePunchRenderingEnabled())
        pushNextHolePunchBuffer(IsInitialBuffer::Yes);
    else
        pushTextureToCompositor(IsDuplicateSample::Yes, IsInitialBuffer::Yes);
}

RefPtr<CoordinatedPlatformLayerBufferProxy> MediaPlayerPrivateGStreamer::platformLayerBufferProxy() const
{
    return m_contentsBufferProxy;
}

void MediaPlayerPrivateGStreamer::pushTextureToCompositor(IsDuplicateSample isDuplicateSample, IsInitialBuffer isInitialBuffer)
{
    Locker sampleLocker { m_sampleMutex };
    if (!GST_IS_SAMPLE(m_sample.get()) || !gst_sample_get_buffer(m_sample.get()))
        return;

    // The GL video appsink reports the sample following a preroll with the same buffer, so don't
    // account for this scenario, this is important for rvfc, ensuring timestamps in metadata
    // increase monotonically during playback.
    if (isDuplicateSample == IsDuplicateSample::No)
        ++m_sampleCount;

    RefPtr proxy = m_contentsBufferProxy;
    if (!proxy || !proxy->isValid())
        return;

    if (!m_videoInfo)
        m_videoInfo = VideoFrameGStreamer::infoFromCaps(GRefPtr(gst_sample_get_caps(m_sample.get())));

    VideoFrameGStreamer::CreateOptions options;
    options.info = m_videoInfo;
    auto frame = VideoFrameGStreamer::createWrappedSample(m_sample, options);

    sk_sp<GrContextThreadSafeProxy> context = proxy->threadSafeGrContext();
    if (!context)
        return;

    auto buffer = CoordinatedPlatformLayerBufferVideo::create(WTF::move(frame), m_videoDecoderPlatform, !m_isUsingFallbackVideoSink, m_videoSourceOrientation, context);
    if (isInitialBuffer == IsInitialBuffer::Yes)
        proxy->setInitialDisplayBuffer(WTF::move(buffer));
    else
        proxy->setDisplayBuffer(WTF::move(buffer));
}
#endif // USE(COORDINATED_GRAPHICS)

void MediaPlayerPrivateGStreamer::repaint()
{
    if (ASSERT_ENABLED) {
        Locker sampleLocker { m_sampleMutex };
        ASSERT(m_sample);
    }
    ASSERT(isMainThread());

    if (RefPtr player = m_player.get())
        player->repaint();

    Locker locker { m_drawLock };
    m_drawCondition.notifyOne();
}

ImageOrientation MediaPlayerPrivateGStreamer::getVideoOrientation(const GstTagList* tagList)
{
    ASSERT(tagList);
    GUniqueOutPtr<gchar> tagChars;
    if (!gst_tag_list_get_string(tagList, GST_TAG_IMAGE_ORIENTATION, &tagChars.outPtr())) {
        GST_DEBUG_OBJECT(pipeline(), "No image_orientation tag, applying no rotation.");
        return ImageOrientation::Orientation::None;
    }

    auto tag = GMallocString::unsafeAdoptFromUTF8(WTF::move(tagChars));
    GST_DEBUG_OBJECT(pipeline(), "Found image_orientation tag: %s", tag.utf8());
    if (tag == "flip-rotate-0"_s)
        return ImageOrientation::Orientation::OriginTopRight;
    if (tag == "rotate-180"_s)
        return ImageOrientation::Orientation::OriginBottomRight;
    if (tag == "flip-rotate-180"_s)
        return ImageOrientation::Orientation::OriginBottomLeft;
    if (tag == "flip-rotate-270"_s)
        return ImageOrientation::Orientation::OriginLeftTop;
    if (tag == "rotate-90"_s)
        return ImageOrientation::Orientation::OriginRightTop;
    if (tag == "flip-rotate-90"_s)
        return ImageOrientation::Orientation::OriginRightBottom;
    if (tag == "rotate-270"_s)
        return ImageOrientation::Orientation::OriginLeftBottom;

    // Default rotation.
    return ImageOrientation::Orientation::None;
}

void MediaPlayerPrivateGStreamer::updateVideoOrientation(const GstTagList* tagList)
{
    GST_DEBUG_OBJECT(pipeline(), "Updating orientation from %" GST_PTR_FORMAT, tagList);
    auto sizeActuallyChanged = setVideoSourceOrientation(getVideoOrientation(tagList));

    if (!sizeActuallyChanged)
        return;

    if (m_videoSizeFromCaps.isEmpty())
        return;

    m_videoSize = m_videoSizeFromCaps;
    GST_DEBUG_OBJECT(pipeline(), "Size from caps: %dx%d", m_videoSizeFromCaps.width(), m_videoSizeFromCaps.height());

    // If the video is tagged as rotated 90 or 270 degrees, swap width and height.
    if (m_videoSourceOrientation.usesWidthAsHeight())
        m_videoSize = m_videoSize.transposedSize();

    GST_DEBUG_OBJECT(pipeline(), "Enqueuing and waiting for main-thread task to call sizeChanged() for new size %fx%f ...", m_videoSize.width(), m_videoSize.height());
    [[maybe_unused]] bool sizeChangedProcessed = m_sinkTaskQueue.enqueueTaskAndWait<AbortableTaskQueue::Void>([weakThis = ThreadSafeWeakPtr { *this }, this] {
        RefPtr self = weakThis.get();
        if (!self)
            return AbortableTaskQueue::Void();
        RefPtr player = m_player.get();
        if (!player)
            return AbortableTaskQueue::Void();

        player->sizeChanged();
        return AbortableTaskQueue::Void();
    }).has_value();
    GST_DEBUG_OBJECT(pipeline(), "Finished waiting for main-thread task to call sizeChanged()... %s", sizeChangedProcessed ? "sizeChanged() was called." : "task queue aborted by flush");
}

bool MediaPlayerPrivateGStreamer::updateVideoSizeAndOrientationFromStream(GstStream* stream)
{
    ASSERT(!m_isLegacyPlaybin);
    GRefPtr caps = adoptGRef(gst_stream_get_caps(stream));
    GRefPtr tags = adoptGRef(gst_stream_get_tags(stream));

    return updateVideoSizeAndOrientationFromCapsAndTags(caps, tags);
}

bool MediaPlayerPrivateGStreamer::updateVideoSizeAndOrientationFromCapsAndTags(const GRefPtr<GstCaps>& caps, const GRefPtr<GstTagList>& tags)
{
    // TODO: handle possible clean aperture data. See https://bugzilla.gnome.org/show_bug.cgi?id=596571
    // TODO: handle possible transformation matrix. See https://bugzilla.gnome.org/show_bug.cgi?id=596326
    int pixelAspectRatioNumerator, pixelAspectRatioDenominator, stride;
    double frameRate;
    GstVideoFormat format;
    PlatformVideoColorSpace colorSpace;
    IntSize originalSize;
    if (!getVideoSizeAndFormatFromCaps(caps.get(), originalSize, format, pixelAspectRatioNumerator, pixelAspectRatioDenominator, stride, frameRate, colorSpace)) {
        GST_WARNING("Failed to get size and format from caps: %" GST_PTR_FORMAT, caps.get());
        return false;
    }

    m_videoSizeFromCaps = originalSize;

    auto orientation = ImageOrientation::Orientation::None;
    if (tags) {
        orientation = getVideoOrientation(tags.get()).orientation();
        setVideoSourceOrientation(orientation);
    }

    // If the video is tagged as rotated 90 or 270 degrees, swap width and height.
    if (m_videoSourceOrientation.usesWidthAsHeight())
        originalSize = originalSize.transposedSize();

    auto scopeExit = makeScopeExit([&] {
        if (RefPtr player = m_player.get()) {
            GST_DEBUG_OBJECT(pipeline(), "Notifying sizeChanged event to upper layer");
            player->sizeChanged();
        }
    });

    GST_DEBUG_OBJECT(pipeline(), "Original video size: %dx%d, orientation: %u", originalSize.width(), originalSize.height(), static_cast<unsigned>(orientation));
    GST_DEBUG_OBJECT(pipeline(), "Applying pixel aspect ratio: %d/%d", pixelAspectRatioNumerator, pixelAspectRatioDenominator);

    auto computedSize = getDisplaySize(originalSize, pixelAspectRatioNumerator, pixelAspectRatioDenominator);
    if (!computedSize.has_value()) {
        GST_WARNING_OBJECT(pipeline(), "Failed to get the size after applying the display aspect-ratio");
        return false;
    }

    GST_DEBUG_OBJECT(pipeline(), "Saving natural size: %u" "x%u", computedSize.value().width(), computedSize.value().height());
    m_videoSize = FloatSize(computedSize.value().width(), computedSize.value().height());
    return true;
}

bool MediaPlayerPrivateGStreamer::updateVideoSizeAndOrientationFromCaps(GstCaps* caps)
{
    ASSERT(isMainThread());

    GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_videoSink.get(), "sink"));
    ASSERT(pad);
    GRefPtr tagsEvent = adoptGRef(gst_pad_get_sticky_event(pad.get(), GST_EVENT_TAG, 0));
    GstTagList* tagList = nullptr;
    if (tagsEvent)
        gst_event_parse_tag(tagsEvent.get(), &tagList);

    return updateVideoSizeAndOrientationFromCapsAndTags(GRefPtr(caps), GRefPtr(tagList));
}

void MediaPlayerPrivateGStreamer::setCachedPosition(const MediaTime& cachedPosition) const
{
    m_cachedPosition = cachedPosition;
    m_isCachedPositionValid = true;
}

void MediaPlayerPrivateGStreamer::invalidateCachedPosition() const
{
    m_isCachedPositionValid = false;
}

void MediaPlayerPrivateGStreamer::invalidateCachedPositionOnNextIteration() const
{
    RunLoop::mainSingleton().dispatch([weakThis = ThreadSafeWeakPtr { *this }, this] {
        RefPtr player = weakThis.get();
        if (!player)
            return;
        invalidateCachedPosition();
    });
}

bool MediaPlayerPrivateGStreamer::isSeamlessSeekingEnabled() const
{
    RefPtr player = m_player.get();
    if (!player) [[unlikely]]
        return false;

    // Seamless seeking makes more sense for videos, in order to avoid a frame flushing when looping
    // back to the beginning of the media.
    if (!player->isVideoPlayer())
        return false;

    // The GStreamer oggdemux element doesn't handle segment seeks.
    if (m_containerType == ContainerType::Ogg) {
        GST_DEBUG_OBJECT(m_pipeline.get(), "Seamless seeking not supported for media muxed in Ogg container");
        return false;
    }

    return player->isLooping() && m_isSegmentSeekAllowed;
}

void MediaPlayerPrivateGStreamer::triggerRepaint(GRefPtr<GstSample>&& sample)
{
    ASSERT(!isMainThread());

    GstBuffer* buffer = gst_sample_get_buffer(sample.get());
    RELEASE_ASSERT(buffer);
    if (buffer && GST_BUFFER_PTS_IS_VALID(buffer)) {
        // Heuristic to avoid asking for playbackPosition() from a non-main thread.
        MediaTime currentTime = MediaTime(gst_segment_to_stream_time(gst_sample_get_segment(sample.get()), GST_FORMAT_TIME, GST_BUFFER_PTS(buffer)), GST_SECOND);
        DataMutexLocker taskAtMediaTimeScheduler { m_TaskAtMediaTimeSchedulerDataMutex };
        if (auto task = taskAtMediaTimeScheduler->checkTaskForScheduling(currentTime))
            RunLoop::mainSingleton().dispatch(WTF::move(task.value()));
    }

    bool shouldTriggerResize;
    IsDuplicateSample isDuplicateSample = IsDuplicateSample::No;
    {
        Locker sampleLocker { m_sampleMutex };
        shouldTriggerResize = !m_sample;
        if (!shouldTriggerResize) {
            auto previousBuffer = gst_sample_get_buffer(m_sample.get());
            // We're omitting a !previousBuffer assert here because on some embedded platforms the buffer can't be deep copied by flushCurrentBuffer().
            isDuplicateSample = buffer == previousBuffer ? IsDuplicateSample::Yes : IsDuplicateSample::No;
        }
        // m_videoInfo must describe the video information about m_sample, so update both in tandem.
        auto* caps = gst_sample_get_caps(sample.get());
        if (caps && (!m_videoInfo || !m_sample || caps != gst_sample_get_caps(m_sample.get())))
            m_videoInfo = VideoFrameGStreamer::infoFromCaps(GRefPtr(caps));
        m_sample = WTF::move(sample);
    }

    if (shouldTriggerResize) {
        GST_DEBUG_OBJECT(pipeline(), "First sample reached the sink, triggering video dimensions update");
        GRefPtr<GstCaps> caps;
        {
            Locker sampleLocker { m_sampleMutex };
            caps = gst_sample_get_caps(m_sample.get());
            if (!caps) {
                GST_ERROR_OBJECT(pipeline(), "Received sample without caps: %" GST_PTR_FORMAT, m_sample.get());
                return;
            }
        }
        RunLoop::mainSingleton().dispatch([weakThis = ThreadSafeWeakPtr { *this }, this, caps = WTF::move(caps)] {
            RefPtr self = weakThis.get();
            if (!self)
                return;
            RefPtr player = m_player.get();

            auto oldSize = m_videoSize;
            auto isSizeKnown = updateVideoSizeAndOrientationFromCaps(caps.get());
            if (!m_isLegacyPlaybin && oldSize.isZero() && isSizeKnown && m_readyState < MediaPlayer::ReadyState::HaveMetadata) {
                m_readyState = MediaPlayer::ReadyState::HaveMetadata;
                if (player)
                    player->readyStateChanged();
            }

            // Live streams start without pre-rolling, that means they can reach PAUSED while sinks
            // still haven't received a sample to render. So we need to notify the media element in
            // such cases only after pre-rolling has completed. Otherwise the media element might
            // emit a play event too early, before pre-rolling has been completed.
            if (m_isLiveStream.value_or(false) && m_readyState < MediaPlayer::ReadyState::HaveEnoughData) {
                m_readyState = MediaPlayer::ReadyState::HaveEnoughData;
                if (player)
                    player->readyStateChanged();
            }
        });
    }

    if (!m_canRenderingBeAccelerated) {
        Locker locker { m_drawLock };
        if (m_isBeingDestroyed)
            return;
        m_drawTimer.startOneShot(0_s);
        m_drawCondition.wait(m_drawLock);
        return;
    }

#if USE(COORDINATED_GRAPHICS)
    pushTextureToCompositor(isDuplicateSample);
#endif
}

void MediaPlayerPrivateGStreamer::cancelRepaint(bool destroying)
{
    // The goal of this function is to release the GStreamer thread from m_drawCondition in triggerRepaint() in non-AC case,
    // to avoid a deadlock if the player gets paused while waiting for drawing (see https://bugs.webkit.org/show_bug.cgi?id=170003):
    // the main thread is waiting for the GStreamer thread to pause, but the GStreamer thread is locked waiting for the
    // main thread to draw. This deadlock doesn't happen when using AC because the sample is processed (not painted) in the compositor
    // thread, so the main thread can request the pause and wait if the GStreamer thread is waiting for the compositor thread.
    //
    // This function is also used when destroying the player (destroying parameter is true), to release the gstreamer thread from
    // m_drawCondition and to ensure that new triggerRepaint calls won't wait on m_drawCondition.
    if (m_isUsingFallbackVideoSink) {
        Locker locker { m_drawLock };
        m_drawTimer.stop();
        m_isBeingDestroyed = destroying;
        m_drawCondition.notifyOne();
    }
}

void MediaPlayerPrivateGStreamer::repaintCancelledCallback(MediaPlayerPrivateGStreamer* player)
{
    player->cancelRepaint();
}

#if USE(GSTREAMER_GL)
void MediaPlayerPrivateGStreamer::flushCurrentBuffer()
{
    Locker sampleLocker { m_sampleMutex };

    if (m_sample && gst_sample_get_buffer(m_sample.get())) {
        // Allocate a new copy of the sample which has to be released. The copy is necessary so that
        // the video dimensions can still be fetched and also for canvas rendering. The release is
        // necessary because the sample might have been allocated by a hardware decoder and memory
        // might have to be reclaimed by a non-sysmem buffer pool.
        const GstStructure* info = gst_sample_get_info(m_sample.get());
        GRefPtr buffer = adoptGRef(gst_buffer_copy_deep(gst_sample_get_buffer(m_sample.get())));
        if (!buffer)
            GST_DEBUG_OBJECT(pipeline(), "Buffer couldn't be deep-copied on this platform, setting null buffer on the sample instead");
        m_sample = adoptGRef(gst_sample_new(buffer.get(), gst_sample_get_caps(m_sample.get()),
            gst_sample_get_segment(m_sample.get()), info ? gst_structure_copy(info) : nullptr));
    }

#if USE(COORDINATED_GRAPHICS)
    RefPtr proxy = m_contentsBufferProxy;
    if (!proxy)
        return;

    auto shouldWait = m_videoDecoderPlatform == GstVideoDecoderPlatform::Video4Linux ? CoordinatedPlatformLayerBufferProxy::ShouldWait::Yes : CoordinatedPlatformLayerBufferProxy::ShouldWait::No;
    GST_DEBUG_OBJECT(pipeline(), "Flushing video sample %s", shouldWait == CoordinatedPlatformLayerBufferProxy::ShouldWait::Yes ? "synchronously" : "");
    proxy->dropCurrentBufferWhilePreservingTexture(shouldWait);
#endif
}
#endif

void MediaPlayerPrivateGStreamer::setViewportVisibility(ViewportVisibility visibility)
{
    bool isVisible;
    switch (visibility) {
    case ViewportVisibility::NotVisible:
        isVisible = false;
        break;
    case ViewportVisibility::IntersectingViewport:
    case ViewportVisibility::VisibleInViewport:
    case ViewportVisibility::VisibleInFullscreen:
    case ViewportVisibility::VisibleInPictureInPicture:
        isVisible = true;
        break;
    }

    GST_DEBUG_OBJECT(pipeline(), "Player is now %svisible in the viewport", isVisible ? "" : "not ");

    if (isMediaStreamPlayer() || isVisible == m_isVisibleInViewport)
        return;

    m_isVisibleInViewport = isVisible;
    managePlayerSuspend();
}

void MediaPlayerPrivateGStreamer::managePlayerSuspend()
{
    if (!m_pipeline || isMediaStreamPlayer())
        return;

    RefPtr player = m_player.get();

    // Some layout tests (webgl) expect playback of invisible videos to not be suspended, so allow
    // this using an environment variable, set from the webkitpy glib port sub-classes.
    static bool allowPlaybackOfInvisibleVideos = false;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [&] {
        allowPlaybackOfInvisibleVideos = UTF8CStringView::unsafeFromUTF8(g_getenv("WEBKIT_GST_ALLOW_PLAYBACK_OF_INVISIBLE_VIDEOS")) == "1"_s;
    });

    bool muted = isMuted();
    bool shouldBeSuspended = (player && player->isVideoPlayer()) && muted && !m_isVisibleInViewport && !allowPlaybackOfInvisibleVideos;
    GST_INFO_OBJECT(m_pipeline.get(), "%s %s player %svisible in viewport", muted ? "Muted" : "Un-muted", (player && player->isVideoPlayer()) ? "video" : "audio", m_isVisibleInViewport ? "" : "not ");

    if (shouldBeSuspended && !isSuspended()) {
        GstState currentState, pendingState;
        gst_element_get_state(m_pipeline.get(), &currentState, &pendingState, 0);
        GstState actualState = pendingState != GST_STATE_VOID_PENDING ? pendingState : currentState;
        m_isSuspended = true;
        auto targetState = suspendTargetState();
        // Suspending must never raise the state: an MSE pipeline still in GST_STATE_NULL has no URI yet,
        // so setting it to GST_STATE_PAUSED fails and breaks the later preroll.
        if (actualState <= targetState) {
            GST_DEBUG_OBJECT(pipeline(), "Pipeline is in %s state, no need to suspend playback.", gst_state_get_name(actualState));
            return;
        }
        m_stateToResume = actualState;
        if (targetState < GST_STATE_PAUSED)
            m_positionToResume = playbackPosition();
        GST_DEBUG_OBJECT(pipeline(), "Media element is muted and not visible in viewport, setting pipeline state to %s. Will resume afterwards to %s state.", gst_state_get_name(targetState),
            gst_state_get_name(m_stateToResume));
        gst_element_set_state(m_pipeline.get(), targetState);
        gst_element_get_state(m_pipeline.get(), &currentState, &pendingState, 0);
        GST_DEBUG_OBJECT(pipeline(), "Pipeline is now in %s state with %s pending", gst_state_get_name(currentState), gst_state_get_name(pendingState));
        m_isPipelinePlaying = false;
    } else if (!shouldBeSuspended && isSuspended()) {
        m_isSuspended = false;

        if (m_stateToResume == GST_STATE_VOID_PENDING)
            return;

        GstState resumeState = GST_STATE_VOID_PENDING;
        std::swap(m_stateToResume, resumeState);
        GST_DEBUG_OBJECT(pipeline(), "Element is either unmuted or in viewport again, resuming playback via state change to %s.",
            gst_state_get_name(resumeState));
        m_ongoingReturnFromSuspendedState = resumeState;
        changePipelineState(resumeState);
    }
}

void MediaPlayerPrivateGStreamer::setPresentationSize(const IntSize& size)
{
    m_size = size;
}

void MediaPlayerPrivateGStreamer::paint(GraphicsContext& context, const FloatRect& rect)
{
    if (context.paintingDisabled())
        return;

    if (!m_pageIsVisible || isSuspended())
        return;

    // Keep a reference to the sample to avoid keeping the sampleMutex locked, which would be prone
    // to deadlocks if triggerRepaint is called while the video frame converter is blocked on its
    // state change.
    GRefPtr<GstSample> sample;
    std::optional<VideoFrameGStreamer::Info> videoInfo;
    {
        Locker sampleLocker { m_sampleMutex };
        if (!GST_IS_SAMPLE(m_sample.get()))
            return;

        sample = m_sample;
        videoInfo = m_videoInfo;
    }

    if (!GST_IS_BUFFER(gst_sample_get_buffer(sample.get()))) {
        GST_DEBUG_OBJECT(pipeline(), "Cancelling attempt to render sample without buffer");
        return;
    }

    auto caps = gst_sample_get_caps(sample.get());
    auto presentationSize = getVideoResolutionFromCaps(caps);
    if (!presentationSize)
        return;

    Ref frame = VideoFrameGStreamer::create(WTF::move(sample), { IntSize(*presentationSize), WTF::move(videoInfo) });
    context.drawVideoFrame(frame, rect, ShouldDiscardAlpha::No, { m_videoSourceOrientation });
}

ColorSpace MediaPlayerPrivateGStreamer::colorSpace()
{
    return ColorSpace::SRGB();
}

RefPtr<VideoFrame> MediaPlayerPrivateGStreamer::videoFrameForCurrentTime()
{
    Locker sampleLocker { m_sampleMutex };

    if (!GST_IS_SAMPLE(m_sample.get()))
        return nullptr;

    auto frame = VideoFrameGStreamer::createWrappedSample(m_sample);
    auto contentHint = frame->contentHint();
    if (contentHint != VideoFrameContentHint::Canvas && contentHint != VideoFrameContentHint::WebRTC)
        return frame;

    GRefPtr<GstSample> convertedSample;
    if (contentHint == VideoFrameContentHint::WebRTC) {
        auto colorSpace = frame->nativeColorSpace();
        convertedSample = frame->convert(GST_VIDEO_FORMAT_I420, frame->presentationSize(), colorSpace);
    } else
        convertedSample = frame->downloadSample(GST_VIDEO_FORMAT_BGRA);

    if (!convertedSample)
        return nullptr;

    auto size = getVideoResolutionFromCaps(gst_sample_get_caps(m_sample.get())).value_or(FloatSize { 0, 0 });
    return VideoFrameGStreamer::create(WTF::move(convertedSample), { IntSize(size) });
}

bool MediaPlayerPrivateGStreamer::setVideoSourceOrientation(ImageOrientation orientation)
{
    if (m_videoSourceOrientation == orientation)
        return false;

    m_videoSourceOrientation = orientation;
    return true;
}

bool MediaPlayerPrivateGStreamer::supportsFullscreen() const
{
    return true;
}

MediaPlayer::MovieLoadType MediaPlayerPrivateGStreamer::movieLoadType() const
{
    if (m_readyState == MediaPlayer::ReadyState::HaveNothing)
        return MediaPlayer::MovieLoadType::Unknown;

    if (m_isLiveStream.value_or(false))
        return MediaPlayer::MovieLoadType::LiveStream;

    return MediaPlayer::MovieLoadType::Download;
}

#if USE(GSTREAMER_GL)
GstElement* MediaPlayerPrivateGStreamer::createVideoSinkGL()
{
    auto disableGLSink = UTF8CStringView::unsafeFromUTF8(g_getenv("WEBKIT_GST_DISABLE_GL_SINK"));
    if (disableGLSink == "1"_s) {
        GST_INFO("Disabling hardware-accelerated rendering per user request.");
        return nullptr;
    }

    auto desiredVideoSink = UTF8CStringView::unsafeFromUTF8(g_getenv("WEBKIT_GST_CUSTOM_VIDEO_SINK"));
    if (desiredVideoSink)
        return makeGStreamerElement(desiredVideoSink);

    if (!webKitGLVideoSinkProbePlatform()) {
        g_warning("WebKit wasn't able to find the GL video sink dependencies. Hardware-accelerated zero-copy video rendering can't be enabled without this plugin.");
        return nullptr;
    }

    GstElement* sink = gst_element_factory_make("webkitglvideosink", nullptr);
    ASSERT(sink);
    webKitGLVideoSinkSetMediaPlayerPrivate(WEBKIT_GL_VIDEO_SINK(sink), this);

    return sink;
}
#endif // USE(GSTREAMER_GL)

bool MediaPlayerPrivateGStreamer::isHolePunchRenderingEnabled() const
{
    if (m_quirksManagerForTesting)
        return m_quirksManagerForTesting->supportsVideoHolePunchRendering();

#if ENABLE(MEDIA_STREAM)
    if (m_streamPrivate) {
        auto* videoTrack = m_streamPrivate->activeVideoTrack();
        if (!videoTrack)
            return false;

        return videoTrack->deviceType() != CaptureDevice::DeviceType::Canvas && GStreamerQuirksManager::singleton().supportsVideoHolePunchRendering();
    }
#endif

    auto& quirksManager = GStreamerQuirksManager::singleton();
    return quirksManager.supportsVideoHolePunchRendering();
}

GstElement* MediaPlayerPrivateGStreamer::createHolePunchVideoSink()
{
    if (!isHolePunchRenderingEnabled())
        return nullptr;

    auto player = m_player.get();
    if (!player)
        return nullptr;

    GstElement* sink = nullptr;
    if (m_quirksManagerForTesting)
        sink = m_quirksManagerForTesting->createHolePunchVideoSink(m_isLegacyPlaybin, player.get());
    else
        sink = GStreamerQuirksManager::singleton().createHolePunchVideoSink(m_isLegacyPlaybin, player.get());

    // Configure sink before it allocates resources.
    if (sink)
        configureElement(sink);
    return sink;
}

void MediaPlayerPrivateGStreamer::pushNextHolePunchBuffer(IsInitialBuffer isInitialBuffer)
{
    ASSERT(isHolePunchRenderingEnabled());
#if USE(COORDINATED_GRAPHICS)
    RefPtr proxy = m_contentsBufferProxy;
    if (!proxy)
        return;

    auto buffer = CoordinatedPlatformLayerBufferHolePunch::create(m_size, m_videoSink.get(), m_quirksManagerForTesting ? m_quirksManagerForTesting.copyRef() : protect(&GStreamerQuirksManager::singleton()));
    if (isInitialBuffer == IsInitialBuffer::Yes)
        proxy->setInitialDisplayBuffer(WTF::move(buffer));
    else
        proxy->setDisplayBuffer(WTF::move(buffer));
#else
    UNUSED_PARAM(isInitialBuffer);
#endif
}

bool MediaPlayerPrivateGStreamer::shouldIgnoreIntrinsicSize()
{
    return isHolePunchRenderingEnabled();
}

GstElement* MediaPlayerPrivateGStreamer::createVideoSink()
{
    acceleratedRenderingStateChanged();

    // Ensure the sink has the some additional properties configured, such as max-lateness and qos.
    auto exit = makeScopeExit([this] {
        if (!m_videoSink || isMediaStreamPlayer())
            return;

        auto sink = gstElementFindInnermostSink(m_videoSink.get());

        if (gstObjectHasProperty(sink.get(), "qos")) [[likely]]
            g_object_set(sink.get(), "qos", TRUE, nullptr);

        if (gstObjectHasProperty(sink.get(), "max-lateness"_s)) {
            uint64_t maxLateness = 100 * GST_MSECOND;
            g_object_set(sink.get(), "max-lateness", maxLateness, nullptr);
        } else {
            GST_WARNING_OBJECT(pipeline(), "video sink does not have max-lateness property. This could result in A/V "
                "desynchronization if it does not discard buffers that are arriving late (for example quality changes "
                "decoding something again that has already been played)");
        }
    });

    RefPtr player = m_player.get();
    if (player && !player->isVideoPlayer()) {
        m_videoSink = makeGStreamerElement("fakevideosink"_s);
        if (!m_videoSink) {
            GST_DEBUG_OBJECT(m_pipeline.get(), "Falling back to fakesink for video rendering");
            m_videoSink = gst_element_factory_make("fakesink", nullptr);
            g_object_set(m_videoSink.get(), "sync", TRUE, nullptr);
        }
        installVideoSinkStatsProbe(m_videoSink);
        player->renderingModeChanged();

        return m_videoSink.get();
    }

    if (isHolePunchRenderingEnabled()) {
        m_videoSink = createHolePunchVideoSink();
        installVideoSinkStatsProbe(m_videoSink);
        // Do not check the m_videoSink value. The nullptr case will trigger auto-plugging in playbin.
        pushNextHolePunchBuffer();
        return m_videoSink.get();
    }

#if USE(GSTREAMER_GL)
    if (!m_videoSink && m_canRenderingBeAccelerated)
        m_videoSink = createVideoSinkGL();
#endif

    if (!m_videoSink) {
        m_isUsingFallbackVideoSink = true;
        m_videoSink = webkitVideoSinkNew();
        g_signal_connect_swapped(m_videoSink.get(), "repaint-requested", G_CALLBACK(+[](MediaPlayerPrivateGStreamer* player, GstSample* sample) {
            player->triggerRepaint(GRefPtr<GstSample>(sample));
        }), this);
        g_signal_connect_swapped(m_videoSink.get(), "repaint-cancelled", G_CALLBACK(repaintCancelledCallback), this);

        GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_videoSink.get(), "sink"));
        g_signal_connect(pad.get(), "notify::caps", G_CALLBACK(+[](GstPad* videoSinkPad, GParamSpec*, MediaPlayerPrivateGStreamer* player) {
            player->videoSinkCapsChanged(videoSinkPad);
        }), this);
    }

    installVideoSinkStatsProbe(m_videoSink);

    return m_videoSink.get();
}

// We ask for the videoSink as parameter as an extra safety measure to avoid bugs in case this
// method is called before m_videoSink is assigned.
void MediaPlayerPrivateGStreamer::installVideoSinkStatsProbe(const GRefPtr<GstElement>& videoSink)
{
    ASSERT(isMainThread());

    // May be null if initialization was deferred to the playbin auto-plugging stage in the holepunch case.
    if (!videoSink)
        return;

    DataMutexLocker<VideoSinkStats> videoSinkStats { m_videoSinkStatsDataMutex };
    if (videoSinkStats->videoSink)
        uninstallVideoSinkStatsProbe();
    videoSinkStats->videoSink = videoSink;
    GRefPtr<GstPad> videoSinkPad = adoptGRef(gst_element_get_static_pad(videoSinkStats->videoSink.get(), "sink"));
    videoSinkStats->videoSinkStatsProbeId = gst_pad_add_probe(videoSinkPad.get(),
        static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_EVENT_FLUSH | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM),
        (GstPadProbeCallback)(+[](GstPad*, GstPadProbeInfo* info, MediaPlayerPrivateGStreamer* player) {
        GstEvent* event = gst_pad_probe_info_get_event(info);
        if (!event || !(event->type == GST_EVENT_FLUSH_START || event->type == GST_EVENT_SEGMENT))
            return GST_PAD_PROBE_OK;
        GST_TRACE("videoSinkStatsProbe: %" GST_PTR_FORMAT, event);
        player->updateVideoSinkStatistics();
        player->handleSinkEvent(event);
        return GST_PAD_PROBE_OK;
    }), this, nullptr);
    videoSinkStats->isProbeInstalled = true;
}

void MediaPlayerPrivateGStreamer::handleSinkEvent(GstEvent* event)
{
    if (GST_EVENT_TYPE(event) != GST_EVENT_SEGMENT)
        return;

    const GstSegment* segment;
    gst_event_parse_segment(event, &segment);
    callOnMainThread([weakThis = ThreadSafeWeakPtr { *this }, seqnum = gst_event_get_seqnum(event), runningTime = segment->base] {
        if (RefPtr self = weakThis)
            self->segmentReachedSink(seqnum, runningTime);
    });
}

void MediaPlayerPrivateGStreamer::installAudioSinkLoopProbe()
{
    m_audioSinkLoopProbe = nullptr;
    if (!m_audioSink)
        return;

    GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_audioSink.get(), "sink"));
    if (!pad)
        return;

    m_audioSinkLoopProbe = PadProbeHandle<MediaPlayerPrivateGStreamer>::create(*this, WTF::move(pad), GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, [](const auto& player, const auto&, auto info) -> GstPadProbeReturn {
        player->handleSinkEvent(gst_pad_probe_info_get_event(info));
        return GST_PAD_PROBE_OK;
    });
}

void MediaPlayerPrivateGStreamer::uninstallVideoSinkStatsProbe()
{
    ASSERT(isMainThread());

    DataMutexLocker<VideoSinkStats> videoSinkStats { m_videoSinkStatsDataMutex };
    if (!videoSinkStats->isProbeInstalled || !videoSinkStats->videoSink)
        return;
    GRefPtr<GstPad> videoSinkPad = adoptGRef(gst_element_get_static_pad(m_videoSink.get(), "sink"));
    gst_pad_remove_probe(videoSinkPad.get(), videoSinkStats->videoSinkStatsProbeId);
    videoSinkStats->isProbeInstalled = false;
    videoSinkStats->videoSink.clear();
}

bool MediaPlayerPrivateGStreamer::updateVideoSinkStatistics()
{
    // This method can be called from the main thread or from a non-main thread.
    // The locker guarantees that videoSink won't be cleared, because all the methods that can clear
    // or set it are locked by the DataMutex. The locker also protects the video frame counters.
    DataMutexLocker videoSinkStats { m_videoSinkStatsDataMutex };

    if (!videoSinkStats->videoSink)
        return false;

    GUniqueOutPtr<GstStructure> stats;
    g_object_get(m_videoSink.get(), "stats", &stats.outPtr(), nullptr);
    if (!stats)
        return false;

    // The total-* stats might not be available until https://gitlab.freedesktop.org/gstreamer/gstreamer/-/merge_requests/12704
    // lands, so we have code in place to fall back to the partial versions in that case.
    // Still, the codepath to compute deltas is needed anyway, because the video sink (and its stats) can be
    // recreated if the player goes to suspend and the whole pipeline is destroyed and recreated.
    // We don't want to be asking for the total and partial families of fields every time, so we cache
    // the support (or lack of it) in supportsLifetimeStats tri-state boolean.
    std::optional<uint64_t> decodedVideoFrames;
    std::optional<uint64_t> droppedVideoFrames;

    // Force this branch the first time we don't know if the total-* fields are supported.
    if (videoSinkStats->supportsLifetimeStats.value_or(true)) {
        decodedVideoFrames = gstStructureGet<uint64_t>(stats.get(), "total-rendered"_s);
        droppedVideoFrames = gstStructureGet<uint64_t>(stats.get(), "total-dropped"_s);
        videoSinkStats->supportsLifetimeStats = decodedVideoFrames.has_value();
    }

    // Default to partial stats if the support for totals is not conclusive.
    if (!videoSinkStats->supportsLifetimeStats.value_or(false)) {
        decodedVideoFrames = gstStructureGet<uint64_t>(stats.get(), "rendered"_s);
        droppedVideoFrames = gstStructureGet<uint64_t>(stats.get(), "dropped"_s);
    }

    if (!decodedVideoFrames || !droppedVideoFrames) {
        GST_DEBUG("No stats available on video sink");
        return false;
    }

    bool isUsingTotals = videoSinkStats->supportsLifetimeStats.value_or(false);
    bool isResetDetected = false;
    uint64_t previousTotals = videoSinkStats->totalDecodedVideoFrames + videoSinkStats->totalDroppedVideoFrames;
    // Caching is required so that metrics queries performed after EOS still return valid values, and to
    // avoid resetting the count after seek/flush/pause/etc when using an old implementation of basesink
    // that doesn't support lifetime stat counters.
    // In this complex case we need to measure differences and account for stats reset.

    // Seek/flush/pause has reset the count if the figure is now lower.
    if (*decodedVideoFrames < videoSinkStats->decodedVideoFrames) {
        isResetDetected = true;
        videoSinkStats->decodedVideoFrames = 0;
    }
    videoSinkStats->totalDecodedVideoFrames += *decodedVideoFrames - videoSinkStats->decodedVideoFrames;
    videoSinkStats->decodedVideoFrames = *decodedVideoFrames;
    if (*droppedVideoFrames < videoSinkStats->droppedVideoFrames)
        videoSinkStats->droppedVideoFrames = 0;
    videoSinkStats->totalDroppedVideoFrames += *droppedVideoFrames - videoSinkStats->droppedVideoFrames;
    videoSinkStats->droppedVideoFrames = *droppedVideoFrames;

    // Don't log the same message multiple times.
    if (videoSinkStats->totalDecodedVideoFrames + videoSinkStats->totalDroppedVideoFrames != previousTotals
        || isResetDetected) {
        GST_TRACE("Total frames decoded: %" PRIu64 ", total dropped frames: %" PRIu64 ", computed from %s%s",
            videoSinkStats->totalDecodedVideoFrames, videoSinkStats->totalDroppedVideoFrames,
            isUsingTotals ? "totals" : "partials", isResetDetected ? " (count reset detected)" : "");
    }

    return true;
}

void MediaPlayerPrivateGStreamer::resetVideoSinkStatistics()
{
    DataMutexLocker videoSinkStats { m_videoSinkStatsDataMutex };
    if (!videoSinkStats->isResetAllowed)
        return;

    GST_DEBUG("Resetting statistics on load()");
    videoSinkStats->totalDecodedVideoFrames = 0;
    videoSinkStats->decodedVideoFrames = 0;
    videoSinkStats->totalDroppedVideoFrames = 0;
    videoSinkStats->droppedVideoFrames = 0;
}

std::optional<VideoPlaybackQualityMetrics> MediaPlayerPrivateGStreamer::videoPlaybackQualityMetrics()
{
    if (!m_isEndReached && !updateVideoSinkStatistics())
        return std::nullopt;

    DataMutexLocker<VideoSinkStats> videoSinkStats { m_videoSinkStatsDataMutex };
    uint32_t corruptedVideoFrames = 0;
    double totalFrameDelay = 0;
    uint32_t displayCompositedVideoFrames = 0;
    return VideoPlaybackQualityMetrics {
        static_cast<uint32_t>(videoSinkStats->totalDecodedVideoFrames + videoSinkStats->totalDroppedVideoFrames),
        static_cast<uint32_t>(videoSinkStats->totalDroppedVideoFrames),
        corruptedVideoFrames,
        totalFrameDelay,
        displayCompositedVideoFrames,
    };
}

unsigned MediaPlayerPrivateGStreamer::decodedFrameCount() const
{
    return const_cast<MediaPlayerPrivateGStreamer*>(this)->videoPlaybackQualityMetrics().value_or(VideoPlaybackQualityMetrics()).totalVideoFrames;
}

unsigned MediaPlayerPrivateGStreamer::droppedFrameCount() const
{
    return const_cast<MediaPlayerPrivateGStreamer*>(this)->videoPlaybackQualityMetrics().value_or(VideoPlaybackQualityMetrics()).droppedVideoFrames;
}

#if ENABLE(ENCRYPTED_MEDIA)
InitData MediaPlayerPrivateGStreamer::parseInitDataFromProtectionMessage(GstMessage* message)
{
    ASSERT(!isMainThread());

    Locker locker { m_protectionMutex };
    ProtectionSystemEvents protectionSystemEvents(message);
    GST_TRACE_OBJECT(pipeline(), "found %zu protection events, %zu decryptors available", protectionSystemEvents.events().size(), protectionSystemEvents.availableSystems().size());

    String systemId;
    SharedBufferBuilder payloadBuilder;
    for (auto& event : protectionSystemEvents.events()) {
        const char* eventKeySystemId = nullptr;
        GstBuffer* data = nullptr;
        gst_event_parse_protection(event.get(), &eventKeySystemId, &data, nullptr);

        // FIXME: There is some confusion here about how to detect the
        // correct "initialization data type", if the system ID is
        // GST_PROTECTION_UNSPECIFIED_SYSTEM_ID, then we know it came
        // from WebM. If the system id is specified with one of the
        // defined ClearKey / Playready / Widevine / etc UUIDs, then
        // we know it's MP4. For the latter case, it does not matter
        // which of the UUIDs it is, so we just overwrite it. This is
        // a quirk of how GStreamer provides protection events, and
        // it's not very robust, so be careful here!
        systemId = GStreamerEMEUtilities::uuidToKeySystem(UTF8CStringView::unsafeFromUTF8(eventKeySystemId));
        InitData initData { systemId, data };
        payloadBuilder.append(*initData.payload());
        m_handledProtectionEvents.add(GST_EVENT_SEQNUM(event.get()));
    }

    return { systemId, payloadBuilder.takeBufferAsContiguous() };
}

bool MediaPlayerPrivateGStreamer::waitForCDMAttachment()
{
    if (isMainThread()) {
        GST_ERROR_OBJECT(pipeline(), "can't block the main thread waiting for a CDM instance");
        ASSERT_NOT_REACHED();
        return false;
    }

    GST_INFO_OBJECT(pipeline(), "waiting for a CDM instance");

    bool didCDMAttach = false;
    {
        Locker cdmAttachmentLocker { m_cdmAttachmentLock };
        didCDMAttach = m_cdmAttachmentCondition.waitFor(m_cdmAttachmentLock, 4_s, [this]() {
            assertIsHeld(m_cdmAttachmentLock);
            return isCDMAttached();
        });
    }

    return didCDMAttach;
}

void MediaPlayerPrivateGStreamer::initializationDataEncountered(InitData&& initData)
{
    if (!initData.payload() || !initData.payload()->size()) {
        GST_DEBUG("initializationDataEncountered No payload");
        return;
    }

    RunLoop::mainSingleton().dispatch([weakThis = ThreadSafeWeakPtr { *this }, initData = WTF::move(initData)] {
        RefPtr self = weakThis.get();
        if (!self)
            return;
        RefPtr player = self->m_player.get();

        GST_DEBUG("scheduling initializationDataEncountered %s event of size %zu", initData.payloadContainerType(),
            initData.payload()->size());
        GST_MEMDUMP("init datas", initData.payload()->makeContiguous()->span().data(), initData.payload()->size());
        if (player)
            player->initializationDataEncountered(initData.payloadContainerType(), initData.payload()->tryCreateArrayBuffer());
    });
}

void MediaPlayerPrivateGStreamer::cdmInstanceAttached(CDMInstance& instance)
{
    ASSERT(isMainThread());

    if (m_cdmInstance == &instance)
        return;

    if (!m_pipeline) {
        GST_ERROR("no pipeline yet");
        ASSERT_NOT_REACHED();
        return;
    }

    m_cdmInstance = reinterpret_cast<CDMInstanceProxy*>(&instance);
    RELEASE_ASSERT(m_cdmInstance);
    m_cdmInstance->setPlayer(m_player.get());

    if (!m_cdmContext) {
        m_cdmContext = adoptGRef(gst_context_new("drm-cdm-proxy", TRUE));
        GstStructure* contextStructure = gst_context_writable_structure(m_cdmContext.get());
        gst_structure_set(contextStructure, "cdm-proxy", G_TYPE_POINTER, m_cdmInstance->proxy().get(), nullptr);
    }
    gst_element_set_context(GST_ELEMENT(m_pipeline.get()), m_cdmContext.get());

    GST_DEBUG_OBJECT(m_pipeline.get(), "CDM proxy instance %p dispatched as context", m_cdmInstance->proxy().get());

    Locker cdmAttachmentLocker { m_cdmAttachmentLock };
    // We must notify all waiters, since several demuxers can be simultaneously waiting for a CDM.
    m_cdmAttachmentCondition.notifyAll();
}

void MediaPlayerPrivateGStreamer::cdmInstanceDetached(CDMInstance& instance)
{
    UNUSED_PARAM(instance);
    ASSERT(isMainThread());
    ASSERT(m_pipeline);

    if (!m_cdmInstance)
        return;

    ASSERT(m_cdmInstance == &instance);
    GST_DEBUG_OBJECT(m_pipeline.get(), "detaching CDM instance %p, setting empty context", m_cdmInstance.get());
    m_cdmInstance = nullptr;
    m_cdmContext = nullptr;
    GRefPtr emptyContext = adoptGRef(gst_context_new("drm-cdm-proxy", TRUE));
    gst_element_set_context(GST_ELEMENT(m_pipeline.get()), emptyContext.get());
}

void MediaPlayerPrivateGStreamer::attemptToDecryptWithInstance([[maybe_unused]] CDMInstance& instance)
{
    ASSERT(m_cdmInstance == &instance);
    GST_TRACE("instance %p, current stored %p", &instance, m_cdmInstance.get());
    attemptToDecryptWithLocalInstance();
}

void MediaPlayerPrivateGStreamer::attemptToDecryptWithLocalInstance()
{
    [[maybe_unused]] bool wasEventHandled = gst_element_send_event(pipeline(), gst_event_new_custom(GST_EVENT_CUSTOM_DOWNSTREAM_OOB, gst_structure_new_empty("attempt-to-decrypt")));
    GST_DEBUG("attempting to decrypt, event handled %s", boolForPrinting(wasEventHandled));
}

void MediaPlayerPrivateGStreamer::handleProtectionEvent(GstEvent* event)
{
    {
        Locker locker { m_protectionMutex };
        if (m_handledProtectionEvents.contains(GST_EVENT_SEQNUM(event))) {
            GST_DEBUG_OBJECT(pipeline(), "event %u already handled", GST_EVENT_SEQNUM(event));
            return;
        }
    }
    GST_DEBUG_OBJECT(pipeline(), "handling event %u from MSE", GST_EVENT_SEQNUM(event));
    const char* eventKeySystemUUID = nullptr;
    GstBuffer* initData = nullptr;
    gst_event_parse_protection(event, &eventKeySystemUUID, &initData, nullptr);
    initializationDataEncountered({ GStreamerEMEUtilities::uuidToKeySystem(UTF8CStringView::unsafeFromUTF8(eventKeySystemUUID)), initData });
}

bool MediaPlayerPrivateGStreamer::waitingForKey() const
{
    if (!m_pipeline || !m_cdmInstance)
        return false;

    return m_cdmInstance->isWaitingForKey();
}
#endif

bool MediaPlayerPrivateGStreamer::supportsKeySystem(const String& keySystem, [[maybe_unused]] const String& mimeType)
{
    bool result = false;

#if ENABLE(ENCRYPTED_MEDIA)
    result = GStreamerEMEUtilities::isClearKeyKeySystem(keySystem);
#endif

    GST_DEBUG("checking for KeySystem support with %s and type %s: %s", keySystem, mimeType, boolForPrinting(result));
    return result;
}

#if !RELEASE_LOG_DISABLED
WTFLogChannel& MediaPlayerPrivateGStreamer::logChannel() const
{
    return WebCore::LogMedia;
}
#endif

std::optional<VideoFrameMetadata> MediaPlayerPrivateGStreamer::videoFrameMetadata()
{
    Locker sampleLocker { m_sampleMutex };
    if (!GST_IS_SAMPLE(m_sample.get()))
        return { };

    if (m_sampleCount == m_lastVideoFrameMetadataSampleCount)
        return { };

    auto buffer = gst_sample_get_buffer(m_sample.get());
    if (!GST_IS_BUFFER(buffer))
        return { };

    m_lastVideoFrameMetadataSampleCount = m_sampleCount;

    auto metadata = webkitGstBufferGetVideoFrameMetadata(buffer);
    auto size = naturalSize();
    metadata.width = size.width();
    metadata.height = size.height();
    metadata.presentedFrames = m_sampleCount;

    if (GST_BUFFER_PTS_IS_VALID(buffer)) {
        if (isMediaStreamPlayer())
            metadata.mediaTime = currentTime().toDouble();
        else {
            auto segment = gst_sample_get_segment(m_sample.get());
            RELEASE_ASSERT(segment);
            uint64_t streamTime;
            if (int sign = gst_segment_to_stream_time_full(segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer), &streamTime))
                metadata.mediaTime = sign * fromGstClockTime(streamTime).toDouble();
        }
    }

    // FIXME: presentationTime and expectedDisplayTime might not always have the same value, we should try getting more precise values.
    metadata.presentationTime = MonotonicTime::now().secondsSinceEpoch().seconds();
    metadata.expectedDisplayTime = metadata.presentationTime;

    return metadata;
}

static bool areAllSinksPlayingForBin(GstBin* bin)
{
    for (auto* element : GstIteratorAdaptor<GstElement>(gst_bin_iterate_sinks(bin))) {
        if (GST_IS_BIN(element) && !areAllSinksPlayingForBin(GST_BIN_CAST(element))) {
            GST_WARNING_OBJECT(element, "Unexpectedly not in PLAYING state");
            return false;
        }

        GstState state, pending;
        GstClockTime timeout = 0;
        if (GST_STATE_RETURN(element) == GST_STATE_CHANGE_ASYNC)
            timeout = GST_CLOCK_TIME_NONE;
        gst_element_get_state(element, &state, &pending, timeout);
        if (state != GST_STATE_PLAYING && pending != GST_STATE_PLAYING) {
            GST_WARNING_OBJECT(element, "Unexpectedly not in PLAYING state");
            return false;
        }
    }
    return true;
}

void MediaPlayerPrivateGStreamer::checkPlayingConsistency()
{
    if (!pipeline())
        return;

    // Do not check "playing consistency" for mediastream cases, because the pipeline can reach a
    // state where a track was added, then removed and added again and then the audio sink would be
    // in a PAUSED-to-PAUSED transition until it has received a new buffer.
    if (isMediaStreamPlayer())
        return;

    GstState state, pending;
    gst_element_get_state(pipeline(), &state, &pending, 0);
    if (state == GST_STATE_PLAYING && pending == GST_STATE_VOID_PENDING) {
        if (!areAllSinksPlayingForBin(GST_BIN(pipeline()))) {
            if (!m_didTryToRecoverPlayingState) {
                GST_WARNING_OBJECT(pipeline(), "Playbin is in PLAYING state but some sinks aren't, trying to recover.");
                ASSERT_NOT_REACHED_WITH_MESSAGE("Playbin is in PLAYING state but some sinks aren't. This should not happen.");
                m_didTryToRecoverPlayingState = true;
                gst_element_set_state(pipeline(), GST_STATE_PAUSED);
                gst_element_set_state(pipeline(), GST_STATE_PLAYING);
            }
        } else
            m_didTryToRecoverPlayingState = false;
    }
}

void MediaPlayerPrivateGStreamer::audioOutputDeviceChanged()
{
#if ENABLE(MEDIA_STREAM)
    RefPtr player = m_player.get();
    if (!player)
        return;

    auto* sink = audioSink();
    if (!sink) {
        GST_DEBUG_OBJECT(pipeline(), "No audio sink, skipping audio output device change.");
        return;
    }

    auto deviceId = player->audioOutputDeviceId();
    bool changed = false;

    if (deviceId.isEmpty()) {
        // No device set, route back to the default output device.
        changed = gstApplyAudioSinkDevice(sink, { }, { });
    } else {
        auto [resolvedId, device] = gstResolveAudioOutputDevice(deviceId);
        if (device) {
            auto deviceName = GMallocString::unsafeAdoptFromUTF8(gst_device_get_display_name(device.get()));
            GST_DEBUG_OBJECT(pipeline(), "Switching to %s<%p>, output '%s'.", GST_OBJECT_NAME(device.get()), device.get(), deviceName.utf8());
            changed = gstApplyAudioSinkDevice(sink, device, resolvedId);
        } else
            GST_WARNING_OBJECT(pipeline(), "Could not obtain GstDevice for '%s'.", resolvedId);
    }

    GST_DEBUG_OBJECT(pipeline(), "%s to audio output device '%s'.", changed ? "Changed" : "Could not change", deviceId);
#endif
}

String MediaPlayerPrivateGStreamer::codecForStreamId(TrackID streamId)
{
    Locker locker { m_codecsLock };
    if (!m_codecs.contains(streamId)) [[unlikely]]
        return emptyString();

    return m_codecs.get(streamId);
}

void MediaPlayerPrivateGStreamer::resetDataFlowSuspension()
{
    // The pipeline or its source starts from scratch, so nothing is flushed anymore. If the buffering policy
    // still asks to purge resources, suspend again once that's possible.
    m_dataFlowSuspended = false;
    m_dataFlowSuspendedCurrentTime = MediaTime::invalidTime();
    m_dataFlowSuspendedSource = nullptr;
    m_isDataFlowSuspensionPending = isPurgeableBufferingPolicy(m_bufferingPolicy);
}

void MediaPlayerPrivateGStreamer::suspendDataFlowIfNeeded()
{
    if (!m_isDataFlowSuspensionPending || m_dataFlowSuspended || !canSuspendDataFlow())
        return;

    m_isDataFlowSuspensionPending = false;
    suspendDataFlow();
}

bool MediaPlayerPrivateGStreamer::isPipelineReadyForDataFlowSuspension() const
{
    // Only suspend once the pipeline has prerolled and no seek is in flight. A flush in the middle of a state
    // change or a seek would race with it. Live pipelines (NO_PREROLL) have no position to restore and are
    // never suspended.
    if (!m_pipeline || m_didErrorOccur || m_isSeeking || m_isSeekPending || m_isEndReached)
        return false;

    GstState currentState, pendingState;
    if (gst_element_get_state(m_pipeline.get(), &currentState, &pendingState, 0) != GST_STATE_CHANGE_SUCCESS)
        return false;
    return currentState == GST_STATE_PAUSED && pendingState == GST_STATE_VOID_PENDING;
}

bool MediaPlayerPrivateGStreamer::canSuspendDataFlow() const
{
    // Only suspend a player that its client paused: a pipeline paused for buffering or a zero rate is
    // still playing for the client. The data flow is stopped and restarted by sending FLUSH_START and
    // FLUSH_STOP to the source with gst_element_send_event(), which only GstBaseSrc handles that way.
    // That also leaves out MediaStream sources, which can't restore a position anyway.
    if (!m_isPausedByClient || isMediaStreamPlayer() || !m_source || !GST_IS_BASE_SRC(m_source.get()))
        return false;
    return isPipelineReadyForDataFlowSuspension();
}

void MediaPlayerPrivateGStreamer::suspendDataFlow()
{
    ASSERT(m_source && GST_IS_BASE_SRC(m_source.get()));

    // Save the position now, while the pipeline is prerolled. Position queries fail after the flush.
    m_dataFlowSuspendedCurrentTime = currentTime();
    GST_INFO_OBJECT(pipeline(), "Suspending data flow at %s", makeUTF8CString(toString(m_dataFlowSuspendedCurrentTime)));

    // FIXME: When a downloadbuffer or a ring-buffer queue2 feeds the demuxer in pull mode (the default for
    // http(s) with a known length and for blob URLs when preload is auto), they don't forward FLUSH_START,
    // so the decoders and sinks keep their buffers and no memory is released.
    m_dataFlowSuspendedSource = m_source;
    gst_element_send_event(m_source.get(), gst_event_new_flush_start());
    m_dataFlowSuspended = true;
}

void MediaPlayerPrivateGStreamer::resumeDataFlow(RestorePosition restorePosition)
{
    if (!m_dataFlowSuspended)
        return;

    m_dataFlowSuspended = false;
    auto position = std::exchange(m_dataFlowSuspendedCurrentTime, MediaTime::invalidTime());
    auto suspendedSource = std::exchange(m_dataFlowSuspendedSource, nullptr);

    // Only send FLUSH_STOP to the source that got FLUSH_START, and only while it's still flushing. An unmatched
    // FLUSH_STOP makes GstBaseSrc take the stream lock, which its running streaming thread can be holding.
    if (suspendedSource && suspendedSource.get() == m_source.get() && GST_PAD_IS_FLUSHING(GST_BASE_SRC_PAD(suspendedSource.get()))) {
        GST_INFO_OBJECT(pipeline(), "Resuming data flow");
        gst_element_send_event(suspendedSource.get(), gst_event_new_flush_stop(false));
    }

    if (restorePosition == RestorePosition::No || !position.isValid())
        return;

    // The flush dropped everything downstream of the source, and the source would carry on from its read
    // position, so restore the playback position with a flushing seek. It has to come after the FLUSH_STOP:
    // a seek is dropped at the first pad that is still flushing.
    GST_INFO_OBJECT(pipeline(), "Restoring position %s after resuming data flow", makeUTF8CString(toString(position)));
    if (!doSeek(SeekTarget { position }, m_playbackRate))
        GST_WARNING_OBJECT(pipeline(), "Failed to restore position %s after resuming data flow", makeUTF8CString(toString(position)));
}

#if ENABLE(MEDIA_TELEMETRY)
MediaTelemetryReport::DrmType MediaPlayerPrivateGStreamer::getDrm() const
{
#if ENABLE(ENCRYPTED_MEDIA)
    if (!m_pipeline)
        return MediaTelemetryReport::DrmType::None;

    GRefPtr<GstContext> drmCdmInstanceContext = adoptGRef(gst_element_get_context(GST_ELEMENT(m_pipeline.get()), "drm-cdm-instance"));
    if (!drmCdmInstanceContext)
        return MediaTelemetryReport::DrmType::None;

    const GstStructure* drmCdmInstanceStructure = gst_context_get_structure(drmCdmInstanceContext.get());
    if (!drmCdmInstanceStructure)
        return MediaTelemetryReport::DrmType::None;

    const GValue* drmCdmInstanceValue = gst_structure_get_value(drmCdmInstanceStructure, "cdm-instance");
    if (!drmCdmInstanceValue)
        return MediaTelemetryReport::DrmType::None;

    const CDMInstance* drmCdmInstance = static_cast<const CDMInstance*>(g_value_get_pointer(drmCdmInstanceValue));
    if (!drmCdmInstance)
        return MediaTelemetryReport::DrmType::None;

    String keySystem = drmCdmInstance->keySystem();
    if (GStreamerEMEUtilities::isPlayReadyKeySystem(keySystem))
        return MediaTelemetryReport::DrmType::PlayReady;
    if (GStreamerEMEUtilities::isWidevineKeySystem(keySystem))
        return MediaTelemetryReport::DrmType::Widevine;
    return MediaTelemetryReport::DrmType::Unknown;
#endif // ENABLE(ENCRYPTED_MEDIA)
    return MediaTelemetryReport::DrmType::None;
}
#endif // ENABLE(MEDIA_TELEMETRY)

#undef GST_CAT_DEFAULT

} // namespace WebCore

#endif //  ENABLE(VIDEO) && USE(GSTREAMER)
