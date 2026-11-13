/*
 * Copyright (C) 2007, 2009 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Collabora Ltd. All rights reserved.
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2009 Gustavo Noronha Silva <gns@gnome.org>
 * Copyright (C) 2009, 2010, 2011, 2012, 2013, 2016, 2017, 2018, 2019, 2020, 2021 Igalia S.L
 * Copyright (C) 2015 Sebastian Dröge <sebastian@centricular.com>
 * Copyright (C) 2015, 2016, 2017, 2018, 2019, 2020, 2021 Metrological Group B.V.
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
#include "MediaPlayerPrivateGStreamerMSE.h"

#if ENABLE(VIDEO) && USE(GSTREAMER) && ENABLE(MEDIA_SOURCE)

#include "AudioTrackPrivateGStreamer.h"
#include "GStreamerCommon.h"
#include "GStreamerRegistryScannerMSE.h"
#include "InbandTextTrackPrivateGStreamer.h"
#include "MediaPlayer.h"
#include "MediaSourcePrivateClient.h"
#include "MediaSourceTrackGStreamer.h"
#include "SourceBufferPrivateGStreamer.h"
#include "VideoTrackPrivateGStreamer.h"
#include "WebKitMediaSourceGStreamer.h"

#include <wtf/Condition.h>
#include <wtf/HashSet.h>
#include <wtf/NativePromise.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/StringPrintStream.h>
#include <wtf/URL.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/AtomStringHash.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>

#ifndef GST_DISABLE_GST_DEBUG
static ASCIILiteral dumpReadyState(WebCore::MediaPlayer::ReadyState readyState)
{
    switch (readyState) {
    case WebCore::MediaPlayer::ReadyState::HaveNothing: return "HaveNothing"_s;
    case WebCore::MediaPlayer::ReadyState::HaveMetadata: return "HaveMetadata"_s;
    case WebCore::MediaPlayer::ReadyState::HaveCurrentData: return "HaveCurrentData"_s;
    case WebCore::MediaPlayer::ReadyState::HaveFutureData: return "HaveFutureData"_s;
    case WebCore::MediaPlayer::ReadyState::HaveEnoughData: return "HaveEnoughData"_s;
    default: return "(unknown)"_s;
    }
}
#endif // GST_DISABLE_GST_DEBUG

GST_DEBUG_CATEGORY_STATIC(webkit_mse_player_debug);
#define GST_CAT_DEFAULT webkit_mse_player_debug

namespace WebCore {

class MediaPlayerFactoryGStreamerMSE final : public MediaPlayerFactory {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(MediaPlayerFactoryGStreamerMSE);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(MediaPlayerFactoryGStreamerMSE);
private:
    MediaPlayerEnums::MediaEngineIdentifier identifier() const final { return MediaPlayerEnums::MediaEngineIdentifier::GStreamerMSE; };

    Ref<MediaPlayerPrivateInterface> createMediaEnginePlayer(MediaPlayer& player) const final
    {
        return adoptRef(*new MediaPlayerPrivateGStreamerMSE(player));
    }

    void getSupportedTypes(HashSet<String>& types) const final
    {
        return MediaPlayerPrivateGStreamerMSE::getSupportedTypes(types);
    }

    MediaPlayer::SupportsType supportsTypeAndCodecs(const MediaEngineSupportParameters& parameters) const final
    {
        return MediaPlayerPrivateGStreamerMSE::supportsType(parameters);
    }

    bool supportsKeySystem(const String& keySystem, const String& mimeType) const final
    {
        return MediaPlayerPrivateGStreamerMSE::supportsKeySystem(keySystem, mimeType);
    }
};

void MediaPlayerPrivateGStreamerMSE::registerMediaEngine(MediaEngineRegistrar registrar)
{
    GST_DEBUG_CATEGORY_INIT(webkit_mse_player_debug, "webkitmseplayer", 0, "WebKit MSE media player");
    registrar(makeUnique<MediaPlayerFactoryGStreamerMSE>());
}

MediaPlayerPrivateGStreamerMSE::MediaPlayerPrivateGStreamerMSE(MediaPlayer& player)
    : MediaPlayerPrivateGStreamer(player)
{
    GST_TRACE("creating the player (%p)", this);
}

MediaPlayerPrivateGStreamerMSE::~MediaPlayerPrivateGStreamerMSE()
{
    GST_TRACE("destroying the player (%p)", this);

    // We need to call tearDown() here instead of just relying that it will be called by the
    // superclass because it will call the willSetPipelineToNull() overridden method. If we
    // just relied in the call done by the superclass, the virtual method would already be
    // deinitialized by C++ and the superclass willSetPipelineToNull() implementation would
    // be called instead, defeating the purpose of the virtual method override.
    // The second tearDown() call done by the superclass destructor is harmless, as there are
    // a number of checks in place to avoid operating on empty attributes.
    tearDown(true);
}

void MediaPlayerPrivateGStreamerMSE::willSetPipelineToNull()
{
    // The next pipeline gets a new WebKitMediaSrc, whose streaming tasks aren't stopped.
    m_shouldResumeStreamingAfterSeek = false;

    if (m_source) {
        // Stop the source element first to ensure streaming threads are stopped before
        // transitioning the pipeline to GST_STATE_NULL, avoiding decryptor hangs caused by
        // HDCP related issues.
        GST_DEBUG_OBJECT(m_pipeline.get(), "Reset source to READY before pipeline destruction");
        gst_element_set_state(m_source.get(), GST_STATE_READY);
    }
}

void MediaPlayerPrivateGStreamerMSE::load(const String&)
{
    // This media engine only supports MediaSource URLs.
    m_networkState = MediaPlayer::NetworkState::FormatError;
    if (auto player = m_player.get())
        player->networkStateChanged();
}

void MediaPlayerPrivateGStreamerMSE::load(const URL& url, const LoadOptions&, MediaSourcePrivateClient& mediaSource)
{
    auto urlString = makeString("mediasource"_s, isEmpty(url.string()) ? "blob://"_s : String { url.string() });
    GST_DEBUG("Loading %s", urlString);
    if (RefPtr mediaSourcePrivate = downcast<MediaSourcePrivateGStreamer>(mediaSource.mediaSourcePrivate())) {
        mediaSourcePrivate->setPlayer(this);
        m_mediaSourcePrivate = WTF::move(mediaSourcePrivate);
        mediaSource.reOpen();
    } else
        m_mediaSourcePrivate = MediaSourcePrivateGStreamer::open(mediaSource, *this);

    MediaPlayerPrivateGStreamer::load(urlString);
}

void MediaPlayerPrivateGStreamerMSE::play()
{
    GST_INFO_OBJECT(pipeline(), "Play requested");
    if (!pipeline())
        rebuildPipeline();
    m_isPaused = false;
    if (!m_playbackRate && m_playbackRatePausedState == PlaybackRatePausedState::ManuallyPaused)
        m_playbackRatePausedState = PlaybackRatePausedState::RatePaused;
    updateStates();
}

void MediaPlayerPrivateGStreamerMSE::pause()
{
    GST_INFO_OBJECT(pipeline(), "Pause requested");
    if (m_playbackRatePausedState == PlaybackRatePausedState::ManuallyPaused) {
        GST_DEBUG_OBJECT(pipeline(), "Player is paused already.");
        return;
    }

    m_isPaused = true;
    m_playbackRatePausedState = PlaybackRatePausedState::ManuallyPaused;
    updateStates();

    // HTMLMediaElement::pauseInternal() synchronously schedules the pause event right after pausing
    // the player, so without a playbackStateChanged notification here we would still observe an
    // active sleep disabler right after receiving the pause event on JS side.
    RefPtr player = m_player.get();
    if (!player) [[unlikely]]
        return;
    player->playbackStateChanged();
}

void MediaPlayerPrivateGStreamerMSE::willSeekToTarget(const MediaTime& time)
{
    MediaPlayerPrivateInterface::willSeekToTarget(time);
    // Don't consider the stream as EOS anymore after a seek.
    m_isEndReached = false;
}

void MediaPlayerPrivateGStreamerMSE::checkPlayingConsistency()
{
    MediaPlayerPrivateGStreamer::checkPlayingConsistency();

    if (!m_playbackStateChangedNotificationPending)
        return;

    m_playbackStateChangedNotificationPending = false;
    RefPtr player = m_player.get();
    if (!player) [[unlikely]]
        return;

    GstState state, pendingState;
    gst_element_get_state(pipeline(), &state, &pendingState, 0);
    if (pendingState != GST_STATE_VOID_PENDING)
        return;

    if ((state == GST_STATE_PLAYING && m_playbackRatePausedState == PlaybackRatePausedState::Playing) || (state == GST_STATE_PAUSED && m_playbackRatePausedState == PlaybackRatePausedState::ManuallyPaused)) {
        GST_DEBUG_OBJECT(pipeline(), "Notifying MediaPlayer of pipeline state change to %s", gst_state_get_name(state));
        player->playbackStateChanged();
    }
}

#ifndef GST_DISABLE_GST_DEBUG
void MediaPlayerPrivateGStreamerMSE::setShouldDisableSleep(bool shouldDisableSleep)
{
    // This method is useful only for logging purpose. The actual sleep disabler is managed by HTMLMediaElement.
    GST_DEBUG_OBJECT(pipeline(), "%s display sleep.", shouldDisableSleep ? "Disabling" : "Enabling");
}
#endif

void MediaPlayerPrivateGStreamerMSE::mirrorEnabledVideoTrackIfNeeded(const VideoTrackPrivateGStreamer& originalVideoTrackPrivate)
{
    if (!isMediaSource())
        return;

    for (auto& pair : m_videoTracks) {
        auto& track = pair.value.get();
        if (track.id() == originalVideoTrackPrivate.id() && &track != &originalVideoTrackPrivate) {
            GST_DEBUG_OBJECT(m_pipeline.get(), "Mirrored selected state (%s) from element track %p %" PRIu64
                " to player track %p %" PRIu64, boolForPrinting(track.selected()), &originalVideoTrackPrivate,
                originalVideoTrackPrivate.id(), &track, track.id());
            track.setSelected(originalVideoTrackPrivate.selected());
            break;
        }
    }
}

MediaTime MediaPlayerPrivateGStreamerMSE::duration() const
{
    if (!m_pipeline || m_didErrorOccur) [[unlikely]]
        return MediaTime();

    return m_mediaTimeDuration.isValid() ? m_mediaTimeDuration : MediaTime::zeroTime();
}

Ref<MediaTimePromise> MediaPlayerPrivateGStreamerMSE::seekToTarget(const SeekTarget& target)
{
    m_seekPromise.emplace(PlatformMediaError::Cancelled);
    if (!m_pipeline)
        rebuildPipeline();

    // The seek below restores the position, and the streaming tasks are restarted once it's done (see doSeek()).
    if (m_dataFlowSuspended)
        resumeDataFlow(RestorePosition::No);

    GST_INFO_OBJECT(pipeline(), "Requested seek to %s", makeUTF8CString(target.time.toString()));
    if (!doSeek(target, m_playbackRate)) {
        resumeStreamingIfNeeded();
        m_seekPromise->reject(PlatformMediaError::Cancelled);
    }
    return *m_seekPromise;
}

bool MediaPlayerPrivateGStreamerMSE::doSeek(const SeekTarget& target, float rate, bool isSegment)
{
    RefPtr player = m_player.get();
    if (!player || !m_source)
        return false;

    // This method should only be called outside of MediaPlayerPrivateGStreamerMSE by MediaPlayerPrivateGStreamer::setRate().

    // Note: An important difference between seek with WebKitMediaSrc and regular playback is that seeking before
    // pre-roll (e.g. to start playback at a non-zero position) is supported in WebKitMediaSrc but not in regular
    // playback. This is relevant in MSE because pre-roll may never occur if the JS code never appends a range starting
    // at zero, creating a chicken and egg problem.

    // GStreamer doesn't support zero as a valid playback rate. Instead, that is implemented in WebKit by pausing
    // the pipeline.
    if (rate <= 0)
        rate = 1.0;

    m_seekTarget = target;
    m_isSeeking = true;
    m_isWaitingForPreroll = true;
    m_isEndReached = false;

    auto flag = (player->isLooping() && isSegment) ? GST_SEEK_FLAG_SEGMENT : GST_SEEK_FLAG_FLUSH;
    if (paused() && !m_isEndReached && player->isLooping()) {
        GST_DEBUG_OBJECT(pipeline(), "Segment non-flushing seek attempt not supported on a paused pipeline, enabling flush");
        m_isSegmentSeekAllowed = false;
        flag = GST_SEEK_FLAG_FLUSH;
    }
    auto seekFlags = static_cast<GstSeekFlags>(flag | GST_SEEK_FLAG_ACCURATE);
    auto seekStart = toGstClockTime(target.time);
    int64_t seekStop = 0;

    // Important: In order to ensure correct propagation whether pre-roll has happened or not, we send the seek directly
    // to the source element, rather than letting playbin do the routing.
    RELEASE_ASSERT(m_source);
    {
        // Take the STATE_LOCK of the __pipeline__.
        //
        // gst_element_send_event() [which is called by gst_element_seek()] already takes the STATE_LOCK of the element
        // in order to delay any state change attempts from other threads while the event is travelling the pipeline.
        //
        // Normally that would happen to both the pipeline and then recursively to the elements inside as they handle
        // the seek event, but since we're sending the event directly to the source element we need to take the
        // STATE_LOCK on the pipeline ourselves.
        auto locker = GstStateLocker(pipeline());
        gst_element_seek(m_source.get(), rate, GST_FORMAT_TIME, seekFlags,
            GST_SEEK_TYPE_SET, seekStart, GST_SEEK_TYPE_NONE, seekStop);
    }

    if (!isSegment && player->isLooping()) {
        GST_DEBUG_OBJECT(m_pipeline.get(), "Resuming segment playback");
        seekFlags = static_cast<GstSeekFlags>(GST_SEEK_FLAG_SEGMENT | GST_SEEK_FLAG_ACCURATE);
        gst_element_send_event(m_pipeline.get(), gst_event_new_seek(rate, GST_FORMAT_TIME, seekFlags, GST_SEEK_TYPE_SET, seekStart, GST_SEEK_TYPE_SET, seekStop));
    }

    invalidateCachedPosition();

    // Notify MediaSource and have new frames enqueued (when they're available).
    // Seek should only continue once the seekToTarget completionhandler has run.
    if (!m_mediaSourcePrivate)
        return false;
    m_mediaSourcePrivate->waitForTarget(target)->whenSettled(RunLoop::currentSingleton(), [this, weakThis = ThreadSafeWeakPtr { *this }, target, rate, isSegment](auto&& result) {
        RefPtr self = weakThis.get();
        if (!self || !result)
            return;

        // A fast seek snapped to a sync sample, so seek the pipeline again to that time.
        if ((target.negativeThreshold || target.positiveThreshold) && *result != target.time) {
            doSeek(SeekTarget { *result }, rate, isSegment);
            return;
        }

        propagateReadyStateToPlayer();

        // FIXME: Should m_mediaSourcePrivate run on its own WorkQueue (e.g. if MSE in a worker is enabled)
        // this should be changed for the async version of reenqueueMediaForTime.
        if (m_mediaSourcePrivate) {
            // When this seek resumes a suspended data flow, restart the streaming tasks only once the
            // SourceBuffers have re-enqueued the samples for the target. See resumeDataFlow().
            m_mediaSourcePrivate->reenqueueMediaForTime(*result)->whenSettled(RunLoop::mainSingleton(), [weakThis](auto&&) {
                if (RefPtr self = weakThis)
                    self->resumeStreamingIfNeeded();
            });
        } else
            resumeStreamingIfNeeded();

        auto player = m_player.get();
        if (player && !hasVideo() && m_audioSink) {
            gboolean audioSinkPerformsAsyncStateChanges = true;

            auto sink = gstElementFindInnermostSink(m_audioSink.get());
            if (gstObjectHasProperty(sink.get(), "async"))
                g_object_get(sink.get(), "async", &audioSinkPerformsAsyncStateChanges, nullptr);
            if (!audioSinkPerformsAsyncStateChanges) {
                // If audio-only pipeline's sink is not performing async state changes
                // we must simulate preroll right away as otherwise nothing will trigger it.

                // Post this on HTML media element queue so it will be executed
                // synchonously with media events (e.g. seeking). This will ensure
                // that HTML element attributes (like HTMLmedia.seeking) are not reseted
                // before app receives "seeking" event
                player->queueTaskOnEventLoop([this, weakThis = ThreadSafeWeakPtr { *this }] {
                    RefPtr self = weakThis.get();
                    if (!self)
                        return;
                    bool mustPreventPositionReset = m_isWaitingForPreroll && m_isSeeking;
                    if (mustPreventPositionReset)
                        m_cachedPosition = currentTime();
                    didPreroll();
                    if (mustPreventPositionReset) {
                        propagateReadyStateToPlayer();
                        invalidateCachedPosition();
                    }
                });
            }
        }
    });
    return true;
}

void MediaPlayerPrivateGStreamerMSE::setNetworkState(MediaPlayer::NetworkState networkState)
{
    if (networkState == m_mediaSourceNetworkState)
        return;

    m_mediaSourceNetworkState = networkState;
    m_networkState = networkState;
    updateStates();
    if (auto player = m_player.get())
        player->networkStateChanged();
}

void MediaPlayerPrivateGStreamerMSE::readyStateFromMediaSourceChanged()
{
    assertIsMainThread();
    // Something important to bear in mind is that the readyState we get here comes from MediaSource.
    // From MediaSource perspective, as long as the sample for currentTime exists in the sample map, we are >= HaveCurrentData.
    // This is NOT true from the player perspective though, because there needs to pass some time since we have the first frame
    // (>=HaveCurrentData for MediaSource) and we have decoded it and sent it to the sink/compositor (>=HaveCurrentData in HTMLMediaElement).
    // The way we implement this is by keeping track of the MediaSource readyState internally in m_mediaSourceReadyState but not
    // spreading states >= HaveCurrentData to the player until prerolled.
    RefPtr mediaSourcePrivate = m_mediaSourcePrivate;
    auto mediaSourceReadyState = mediaSourcePrivate ? mediaSourcePrivate->mediaPlayerReadyState() : MediaPlayer::ReadyState::HaveNothing;
    if (mediaSourceReadyState == m_mediaSourceReadyState)
        return;

    GST_DEBUG("MediaSource called setReadyState(%p): %s -> %s Current player state: %s Waiting for preroll: %s", this
        , dumpReadyState(m_mediaSourceReadyState).characters(), dumpReadyState(mediaSourceReadyState).characters()
        , dumpReadyState(m_readyState).characters(), boolForPrinting(m_isWaitingForPreroll));
    m_mediaSourceReadyState = mediaSourceReadyState;

    if (mediaSourceReadyState < MediaPlayer::ReadyState::HaveCurrentData || !hasVideo() || !m_isWaitingForPreroll)
        propagateReadyStateToPlayer();
}

void MediaPlayerPrivateGStreamerMSE::propagateReadyStateToPlayer()
{
    ASSERT(m_mediaSourceReadyState < MediaPlayer::ReadyState::HaveCurrentData || !hasVideo() || !m_isWaitingForPreroll || m_isSeeking);
    if (m_readyState == m_mediaSourceReadyState)
        return;
    GST_DEBUG("Propagating MediaSource readyState %s to player ready state (currently %s)",
        dumpReadyState(m_mediaSourceReadyState).characters(), dumpReadyState(m_readyState).characters());

    m_readyState = m_mediaSourceReadyState;
    updateStates(); // Set the pipeline to PLAYING or PAUSED if necessary.
    RefPtr player = m_player.get();
    if (player)
        player->readyStateChanged();

    // The readyState change may be a result of monitorSourceBuffers() finding that currentTime == duration, which
    // should cause the video to be marked as ended. Let's have the player check that.
    if (player && currentTime() == duration())
        player->timeChanged();
}

void MediaPlayerPrivateGStreamerMSE::mediaSourceHasRetrievedAllData()
{
    setNetworkState(MediaPlayer::NetworkState::Loaded);
}

void MediaPlayerPrivateGStreamerMSE::didPreroll()
{
    ASSERT(GST_STATE(m_pipeline.get()) >= GST_STATE_PAUSED);

    updateVideoSinkStatistics();

    // There are three circumstances in which a preroll can occur:
    // a) At the begining of playback. This is the point where we propagate >=HaveCurrentData to the player.
    // b) At the end of a seek. We emit the "seeked" event as well.
    // c) At the end of a flush (forced quality change). These should not produce either of these outcomes.
    // We identify (a) and (b) by setting m_isWaitingForPreroll = true at the initialization of the player and
    // at the beginning of a seek.
    GST_DEBUG_OBJECT(pipeline(), "Pipeline prerolled. currentMediaTime = %s", currentTime().toString());
    if (!m_isWaitingForPreroll) {
        GST_DEBUG_OBJECT(pipeline(), "Preroll was consequence of a flush, nothing to do at this level.");
        return;
    }
    m_isWaitingForPreroll = false;

    // The order of these sections is important. In the case of a seek, the "seeked" event must be emitted
    // before the "playing" event (which is emitted on HAVE_ENOUGH_DATA). Therefore, we take care of them in
    // that order.

    if (m_isSeeking) {
        m_isSeeking = false;
        m_canFallBackToLastFinishedSeekPosition = true;
        invalidateCachedPosition();
        GST_DEBUG("Seek complete because of preroll. currentMediaTime = %s", currentTime().toString());
        if (auto seekPromise = std::exchange(m_seekPromise, std::nullopt))
            seekPromise->resolve(currentTime());

        // Complete a data flow suspension that was deferred because of this seek.
        suspendDataFlowIfNeeded();
    }

    propagateReadyStateToPlayer();
}

void MediaPlayerPrivateGStreamerMSE::didEnd()
{
    bool wasSeeking = m_isSeeking;
    MediaPlayerPrivateGStreamer::didEnd();
    // A seek sent just before EOS, or the loop seek sent from within didEnd(), still needs this pipeline.
    if (wasSeeking || m_isSeeking)
        return;
    tearDown(false);
}

const PlatformTimeRanges& MediaPlayerPrivateGStreamerMSE::buffered() const
{
    // While a MediaSource is attached, the HTMLMediaElement retrieves the buffered ranges directly
    // from it rather than from the MediaPlayer. This can still be reached after the MediaSource has
    // been detached (for example after a fatal media error) and before the player is destroyed.
    return PlatformTimeRanges::emptyRanges();
}

void MediaPlayerPrivateGStreamerMSE::sourceSetup(GstElement* sourceElement)
{
    ASSERT(WEBKIT_IS_MEDIA_SRC(sourceElement));
    GST_DEBUG_OBJECT(pipeline(), "Source %p setup (old was: %p)", sourceElement, m_source.get());
    webKitMediaSrcSetPlayer(WEBKIT_MEDIA_SRC(sourceElement), ThreadSafeWeakPtr { *this });
    m_source = sourceElement;

    if (m_mediaSourcePrivate && m_mediaSourcePrivate->hasAllTracks()) {
        emitStreams(m_tracks);
    }
}

size_t MediaPlayerPrivateGStreamerMSE::extraMemoryCost() const
{
    return 0;
}

void MediaPlayerPrivateGStreamerMSE::updateStates()
{
    bool isWaitingPreroll = isPipelineWaitingPreroll();
    bool shouldUpdatePlaybackState = false;
    bool shouldBePlaying = (!m_isPaused && readyState() >= MediaPlayer::ReadyState::HaveFutureData && m_playbackRatePausedState != PlaybackRatePausedState::RatePaused)
        || m_playbackRatePausedState == PlaybackRatePausedState::ShouldMoveToPlaying;
    GST_DEBUG_OBJECT(pipeline(), "shouldBePlaying = %s, m_isPipelinePlaying = %s, is waiting preroll = %s", boolForPrinting(shouldBePlaying),
        boolForPrinting(m_isPipelinePlaying), boolForPrinting(isWaitingPreroll));
    if (!isWaitingPreroll && shouldBePlaying && !m_isPipelinePlaying) {
        auto result = changePipelineState(GST_STATE_PLAYING);
        if (result == ChangePipelineStateResult::Failed)
            GST_ERROR_OBJECT(pipeline(), "Setting the pipeline to PLAYING failed");
        else if (result == ChangePipelineStateResult::Ok || result == ChangePipelineStateResult::SavedUntilResume) {
            m_playbackRatePausedState = PlaybackRatePausedState::Playing;
            shouldUpdatePlaybackState = true;
        }
    } else if (!isWaitingPreroll && !shouldBePlaying && m_isPipelinePlaying) {
        auto result = changePipelineState(GST_STATE_PAUSED);
        if (result == ChangePipelineStateResult::Failed)
            GST_ERROR_OBJECT(pipeline(), "Setting the pipeline to PAUSED failed");

        shouldUpdatePlaybackState = result == ChangePipelineStateResult::Ok;
    }

    // Complete a data flow suspension that was deferred until the pipeline was paused and prerolled.
    suspendDataFlowIfNeeded();

    if (!shouldUpdatePlaybackState)
        return;

    m_playbackStateChangedNotificationPending = shouldUpdatePlaybackState;
}

bool MediaPlayerPrivateGStreamerMSE::isTimeBuffered(const MediaTime &time) const
{

    bool result = m_mediaSourcePrivate && m_mediaSourcePrivate->buffered().contain(time);
    GST_DEBUG("Time %s buffered? %s", toString(time), boolForPrinting(result));
    return result;
}

void MediaPlayerPrivateGStreamerMSE::durationChanged()
{
    ASSERT(isMainThread());

    MediaTime previousDuration = m_mediaTimeDuration;
    m_mediaTimeDuration = m_mediaSourcePrivate ? m_mediaSourcePrivate->duration() : MediaTime::invalidTime();

    GST_TRACE("previous=%s, new=%s", toString(previousDuration), toString(m_mediaTimeDuration));

    // Avoid emiting durationchanged in the case where the previous duration was 0 because that case is already handled
    // by the HTMLMediaElement.
    if (m_mediaTimeDuration != previousDuration && m_mediaTimeDuration.isValid() && previousDuration.isValid()) {
        if (auto player = m_player.get())
            player->durationChanged();
    }
}

void MediaPlayerPrivateGStreamerMSE::setInitialVideoSize(const FloatSize& videoSize)
{
    ASSERT(isMainThread());

    // We set the size of the video only for the first initialization segment.
    // This is intentional: Normally the video size depends on the frames arriving
    // at the sink in the playback pipeline, not in the append pipeline; but we still
    // want to report an initial size for HAVE_METADATA (first initialization segment).

    if (!m_videoSize.isEmpty())
        return;

    GST_DEBUG("Setting initial video size: %gx%g", videoSize.width(), videoSize.height());
    m_videoSize = videoSize;
}

bool MediaPlayerPrivateGStreamerMSE::canSuspendDataFlow() const
{
    // In this class, m_isPaused tracks the play() and pause() requests of the client.
    return m_isPaused && m_source && !m_isWaitingForPreroll && !m_shouldResumeStreamingAfterSeek && isPipelineReadyForDataFlowSuspension();
}

void MediaPlayerPrivateGStreamerMSE::suspendDataFlow()
{
    ASSERT(webKitMediaSrc());

    // Save the position now, while the pipeline is prerolled.
    m_dataFlowSuspendedCurrentTime = currentTime();
    GST_INFO_OBJECT(pipeline(), "Suspending data flow at %s: flushing all WebKitMediaSrc streams and stopping their streaming tasks", makeUTF8CString(toString(m_dataFlowSuspendedCurrentTime)));
    webKitMediaSrcFlushAndSuspend(webKitMediaSrc());
    m_dataFlowSuspended = true;
}

void MediaPlayerPrivateGStreamerMSE::resumeDataFlow(RestorePosition restorePosition)
{
    if (!m_dataFlowSuspended)
        return;

    m_dataFlowSuspended = false;
    auto position = std::exchange(m_dataFlowSuspendedCurrentTime, MediaTime::invalidTime());

    // The streaming tasks stay stopped until a seek has reset the streams in WebKitMediaSrc (clearing what
    // the SourceBuffers enqueued while suspended and setting the segment start to the target) and the
    // SourceBuffers have re-enqueued the samples for the target. Restarting them earlier would push stale
    // samples with the segment of the suspend flush. doSeek() restarts them.
    m_shouldResumeStreamingAfterSeek = true;

    // seekToTarget() does the seek itself.
    if (restorePosition == RestorePosition::No)
        return;

    if (!position.isValid())
        position = currentTime();
    GST_INFO_OBJECT(pipeline(), "Resuming data flow, restoring position %s", makeUTF8CString(toString(position)));
    if (!doSeek(SeekTarget { position }, m_playbackRate))
        resumeStreamingIfNeeded();
}

void MediaPlayerPrivateGStreamerMSE::resumeStreamingIfNeeded()
{
    if (!std::exchange(m_shouldResumeStreamingAfterSeek, false))
        return;

    if (auto* source = webKitMediaSrc()) {
        GST_INFO_OBJECT(pipeline(), "Restarting the WebKitMediaSrc streaming tasks");
        webKitMediaSrcResume(source);
    }
}

void MediaPlayerPrivateGStreamerMSE::startSource(const Vector<RefPtr<MediaSourceTrackGStreamer>>& tracks)
{
    emitStreams(tracks);
}

void MediaPlayerPrivateGStreamerMSE::emitStreams(const Vector<RefPtr<MediaSourceTrackGStreamer>>& tracks)
{
    Vector<RefPtr<MediaSourceTrackGStreamer>> uniqueTracks(ReserveCapacityTag { }, tracks.size());
    Vector<RefPtr<MediaSourceTrackGStreamer>> playbackTracks(ReserveCapacityTag { }, tracks.size());

    for (const auto& track : tracks) {
        if (!uniqueTracks.containsIf([&track](const auto& current) { return track->id() == current->id(); })) {
            uniqueTracks.append(track);

            if (track->type() != GStreamerTrackType::Text)
                playbackTracks.append(track);
            else
                GST_DEBUG("Ignoring text track with id %" PRIu64, track->id());
        }
    }

    uniqueTracks.shrinkToFit();
    playbackTracks.shrinkToFit();

    m_tracks = uniqueTracks;
    webKitMediaSrcEmitStreams(WEBKIT_MEDIA_SRC(m_source.get()), playbackTracks);
}

void MediaPlayerPrivateGStreamerMSE::rebuildPipeline()
{
    if (pipeline())
        return;

    if (!m_mediaSourcePrivate || !m_mediaSourcePrivate->hasAllTracks()) [[unlikely]] {
        GST_ERROR("Not all tracks are ready, aborting rebuild.");
        ASSERT_NOT_REACHED();
        return;
    }

    GST_DEBUG("Re-building the pipeline");
    m_isEndReached = false;

    {
        DataMutexLocker<VideoSinkStats> videoSinkStats { m_videoSinkStatsDataMutex };
        GST_DEBUG("Disabling videosink stats resetting on load()");
        videoSinkStats->isResetAllowed = false;
    }

    // This isn't a regular load(). In this specific case, the stats shouldn't be reset, since we're
    // technically still playing the same video from the perspective of the webpage.
    MediaPlayerPrivateGStreamer::load(m_url.string());

    {
        DataMutexLocker<VideoSinkStats> videoSinkStats { m_videoSinkStatsDataMutex };
        GST_DEBUG("Reenabling videosink stats resetting on load()");
        videoSinkStats->isResetAllowed = true;
    }

    changePipelineState(GST_STATE_PAUSED);
}

void MediaPlayerPrivateGStreamerMSE::getSupportedTypes(HashSet<String>& types)
{
    GStreamerRegistryScannerMSE::getSupportedDecodingTypes(types);
}

MediaPlayer::SupportsType MediaPlayerPrivateGStreamerMSE::supportsType(const MediaEngineSupportParameters& parameters)
{
    MediaPlayer::SupportsType result = MediaPlayer::SupportsType::IsNotSupported;
    if (parameters.platformType != PlatformMediaDecodingType::MediaSource)
        return result;

    if (!ensureGStreamerInitialized())
        return result;

    // YouTube TV provides empty types for some videos and we want to be selected as best media engine for them.
    if (!parameters.type) {
        result = MediaPlayer::SupportsType::MayBeSupported;
        GST_DEBUG("Empty mime-type supported: %s", convertEnumerationToString(result));
        return result;
    }

    registerWebKitGStreamerElements();

    GST_DEBUG("Checking mime-type \"%s\"", parameters.type->serialize());
    auto& gstRegistryScanner = GStreamerRegistryScannerMSE::singleton();
    result = gstRegistryScanner.isMIMETypeSupported(GStreamerRegistryScanner::Configuration::Decoding, *parameters.type, parameters.contentTypesRequiringHardwareSupport);

    GST_DEBUG("Supported: %s", convertEnumerationToString(result));
    return result;
}

MediaTime MediaPlayerPrivateGStreamerMSE::maxTimeSeekable() const
{
    if (m_didErrorOccur) [[unlikely]]
        return MediaTime::zeroTime();

    GST_DEBUG("maxTimeSeekable");
    MediaTime result = duration();
    // Infinite duration means live stream.
    if (result.isPositiveInfinite()) {
        MediaTime maxBufferedTime = buffered().maximumBufferedTime();
        // Return the highest end time reported by the buffered attribute.
        result = maxBufferedTime.isValid() ? maxBufferedTime : MediaTime::zeroTime();
    }

    return result;
}

bool MediaPlayerPrivateGStreamerMSE::timeIsProgressing() const
{
    if (!m_mediaSourcePrivate)
        return false;

    bool isPaused = paused();
    const auto currentTime = this->currentTime();
    bool hasFutureTime = m_mediaSourcePrivate->hasFutureTime(currentTime);
    bool isProgressing = !isPaused && hasFutureTime;
    GST_DEBUG_OBJECT(pipeline(), "Is paused: %s, has future time for %f: %s, time is progressing: %s", boolForPrinting(isPaused), currentTime.toDouble(), boolForPrinting(hasFutureTime), boolForPrinting(isProgressing));
    return isProgressing;
}

void MediaPlayerPrivateGStreamerMSE::notifyActiveSourceBuffersChanged()
{
    if (auto player = m_player.get())
        player->activeSourceBuffersChanged();
}

void MediaPlayerPrivateGStreamerMSE::characteristicsFromMediaSourceChanged()
{
    assertIsMainThread();
    if (RefPtr player = m_player.get())
        player->characteristicChanged();
}

void MediaPlayerPrivateGStreamerMSE::seekableRangesFromMediaSourceChanged()
{
    assertIsMainThread();
    if (RefPtr player = m_player.get())
        player->seekableTimeRangesChanged();
}

#undef GST_CAT_DEFAULT

} // namespace WebCore.

#endif // ENABLE(VIDEO) && USE(GSTREAMER) && ENABLE(MEDIA_SOURCE)
