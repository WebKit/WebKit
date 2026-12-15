/*
 * Copyright (C) 2018 Metrological Group B.V.
 * Copyright (C) 2020 Igalia S.L.
 * Author: Thibault Saunier <tsaunier@igalia.com>
 * Author: Alejandro G. Castro <alex@igalia.com>
 * Author: Philippe Normand <philn@igalia.com>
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
#include "GStreamerMediaStreamSource.h"

#if ENABLE(VIDEO) && ENABLE(MEDIA_STREAM) && USE(GSTREAMER)

#include "AudioTrackPrivateMediaStream.h"
#include "GStreamerAudioData.h"
#include "GStreamerCommon.h"
#include "GUniquePtrGStreamer.h"
#include "MediaStreamPrivate.h"
#include "VideoFrameGStreamer.h"
#include "VideoFrameMetadataGStreamer.h"
#include "VideoTrackPrivateMediaStream.h"
#include <wtf/CheckedRef.h>
#include <wtf/HashMap.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/glib/GMallocString.h>

#if USE(GSTREAMER_WEBRTC)
#include "RealtimeIncomingAudioSourceGStreamer.h"
#include "RealtimeIncomingVideoSourceGStreamer.h"
#endif

#include <gst/app/gstappsrc.h>
#include <gst/base/gstbasesrc.h>
#include <gst/base/gstflowcombiner.h>
#include <wtf/UUID.h>
#include <wtf/glib/GThreadSafeWeakPtr.h>
#include <wtf/glib/WTFGType.h>
#include <wtf/text/MakeString.h>

#if USE(LIBWEBRTC)
#include "RealtimeIncomingVideoSource.h"
#endif

using namespace WebCore;

static GstStaticPadTemplate videoSrcTemplate = GST_STATIC_PAD_TEMPLATE("video_src%u", GST_PAD_SRC, GST_PAD_SOMETIMES,
    GST_STATIC_CAPS("video/x-raw;video/x-h264;video/x-vp8;video/x-vp9;video/x-av1"));

static GstStaticPadTemplate audioSrcTemplate = GST_STATIC_PAD_TEMPLATE("audio_src%u", GST_PAD_SRC, GST_PAD_SOMETIMES,
    GST_STATIC_CAPS("audio/x-raw;audio/x-opus;audio/G722;audio/x-alaw;audio/x-mulaw"));

GST_DEBUG_CATEGORY_STATIC(webkitMediaStreamSrcDebug);
#define GST_CAT_DEFAULT webkitMediaStreamSrcDebug

[[nodiscard]] GRefPtr<GstTagList> mediaStreamTrackPrivateGetTags(const RefPtr<MediaStreamTrackPrivate>& track)
{
    GRefPtr tagList = adoptGRef(gst_tag_list_new_empty());

    if (!track->label().isEmpty())
        gst_tag_list_add(tagList.get(), GST_TAG_MERGE_APPEND, GST_TAG_TITLE, track->label().utf8().data(), nullptr);

    GST_DEBUG("Track tags: %" GST_PTR_FORMAT, tagList.get());
    return tagList;
}

[[nodiscard]] GRefPtr<GstStream> webkitMediaStreamNew(const RefPtr<MediaStreamTrackPrivate>& track)
{
    if (!track)
        return nullptr;

    GRefPtr<GstCaps> caps;
    GstStreamType type;

    if (track->isAudio()) {
        caps = adoptGRef(gst_static_pad_template_get_caps(&audioSrcTemplate));
        type = GST_STREAM_TYPE_AUDIO;
    } else {
        RELEASE_ASSERT((track->isVideo()));
        caps = adoptGRef(gst_static_pad_template_get_caps(&videoSrcTemplate));
        type = GST_STREAM_TYPE_VIDEO;
    }

    auto flags = track->enabled() ? GST_STREAM_FLAG_SELECT : GST_STREAM_FLAG_NONE;
    GRefPtr stream = adoptGRef(gst_stream_new(track->id().utf8().data(), caps.get(), type, flags));
    auto tags = mediaStreamTrackPrivateGetTags(track);
    gst_stream_set_tags(stream.get(), tags.get());
    return stream;
}

static void webkitMediaStreamSrcCharacteristicsChanged(WebKitMediaStreamSrc*);

class WebKitMediaStreamObserver : public MediaStreamPrivateObserver, public RefCounted<WebKitMediaStreamObserver> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(WebKitMediaStreamObserver);
public:
    static Ref<WebKitMediaStreamObserver> create(GstElement* src)
    {
        return adoptRef(*new WebKitMediaStreamObserver(src));
    }

    virtual ~WebKitMediaStreamObserver() { }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    void characteristicsChanged() final
    {
        auto src = m_src.get();
        if (!src)
            return;

        webkitMediaStreamSrcCharacteristicsChanged(WEBKIT_MEDIA_STREAM_SRC_CAST(src.get()));
    }
    void activeStatusChanged() final;

    void didAddTrack(MediaStreamTrackPrivate& track) final
    {
        auto src = m_src.get();
        if (!src)
            return;

        webkitMediaStreamSrcAddTrack(WEBKIT_MEDIA_STREAM_SRC_CAST(src.get()), &track);
    }

    void didRemoveTrack(MediaStreamTrackPrivate&) final;

private:
    WebKitMediaStreamObserver(GstElement* src)
    {
        m_src.reset(src);
    }

    GThreadSafeWeakPtr<GstElement> m_src;
};

static void webkitMediaStreamSrcEnsureStreamCollectionPosted(WebKitMediaStreamSrc*, bool isEmpty = false);


class InternalSource final : public MediaStreamTrackPrivateObserver,
    public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<InternalSource>,
    public RealtimeMediaSourceObserver,
    public RealtimeMediaSource::AudioSampleObserver,
    public RealtimeMediaSource::VideoFrameObserver,
    public CanMakeCheckedPtr<InternalSource> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(InternalSource);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(InternalSource);
public:
    static Ref<InternalSource> create(GstElement* parent, MediaStreamTrackPrivate& track, const String& padName, bool consumerIsVideoPlayer)
    {
        return adoptRef(*new InternalSource(parent, track, padName, consumerIsVideoPlayer));
    }

    void ref() const final { ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr::ref(); }
    void deref() const final { ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr::deref(); }

    void replaceTrack(RefPtr<MediaStreamTrackPrivate>&& newTrack)
    {
        ASSERT(m_track);
        if (newTrack)
            GST_DEBUG_OBJECT(m_src.get(), "Replacing track %s with track %s", m_track->id().utf8().data(), newTrack->id().utf8().data());
        else
            GST_DEBUG_OBJECT(m_src.get(), "Replacing track %s with nothing", m_track->id().utf8().data());
        stopObserving();
        if (!newTrack)
            return;

        ASSERT(m_track->type() == newTrack->type());
        m_track = WTF::move(newTrack);
        startObserving();
    }

    void connectIncomingTrack()
    {
#if USE(GSTREAMER_WEBRTC)
        if (!m_track) {
            GST_WARNING_OBJECT(m_src.get(), "No track found!");
            return;
        }
        auto& trackSource = m_track->source();
        int clientId;
        auto client = GRefPtr<GstElement>(m_src);
        if (trackSource.isIncomingAudioSource()) {
            auto& source = static_cast<RealtimeIncomingAudioSourceGStreamer&>(trackSource);
            if (source.hasClient(client)) {
                GST_DEBUG_OBJECT(m_src.get(), "Incoming audio track already registered.");
                return;
            }
            GST_DEBUG_OBJECT(m_src.get(), "Registering incoming audio track");
            clientId = source.registerClient(WTF::move(client));
        } else {
            RELEASE_ASSERT(trackSource.isIncomingVideoSource());
            auto& source = static_cast<RealtimeIncomingVideoSourceGStreamer&>(trackSource);
            if (source.hasClient(client)) {
                GST_DEBUG_OBJECT(m_src.get(), "Incoming video track already registered.");
                return;
            }
            GST_DEBUG_OBJECT(m_src.get(), "Registering incoming video track");
            clientId = source.registerClient(WTF::move(client));
        }

        m_webrtcSourceClientId = clientId;

        auto incomingSource = static_cast<RealtimeIncomingSourceGStreamer*>(&trackSource);
        GRefPtr srcPad = adoptGRef(gst_element_get_static_pad(m_src.get(), "src"));
        m_incomingPadProbeHandle = PadProbeHandle<RealtimeIncomingSourceGStreamer>::create(*incomingSource, WTF::move(srcPad), static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_EVENT_UPSTREAM | GST_PAD_PROBE_TYPE_QUERY_UPSTREAM), [](const auto& incomingSource, const auto& pad, auto info) -> GstPadProbeReturn {
            GRefPtr src = adoptGRef(gst_pad_get_parent_element(pad.get()));
            if (GST_IS_QUERY(info->data)) {
                switch (GST_QUERY_TYPE(GST_PAD_PROBE_INFO_QUERY(info))) {
                case GST_QUERY_CAPS:
                    return GST_PAD_PROBE_OK;
                default:
                    break;
                }
                GST_DEBUG_OBJECT(src.get(), "Proxying query %" GST_PTR_FORMAT " to appsink peer", GST_PAD_PROBE_INFO_QUERY(info));
            } else
                GST_DEBUG_OBJECT(src.get(), "Proxying event %" GST_PTR_FORMAT " to appsink peer", GST_PAD_PROBE_INFO_EVENT(info));

            if (incomingSource->isIncomingAudioSource()) {
                auto& source = static_cast<RealtimeIncomingAudioSourceGStreamer&>(*incomingSource);
                if (GST_IS_EVENT(info->data))
                    source.handleUpstreamEvent(GRefPtr<GstEvent>(GST_PAD_PROBE_INFO_EVENT(info)));
                else if (source.handleUpstreamQuery(GST_PAD_PROBE_INFO_QUERY(info)))
                    return GST_PAD_PROBE_HANDLED;
            } else if (incomingSource->isIncomingVideoSource()) {
                auto& source = static_cast<RealtimeIncomingVideoSourceGStreamer&>(*incomingSource);
                if (GST_IS_EVENT(info->data))
                    source.handleUpstreamEvent(GRefPtr<GstEvent>(GST_PAD_PROBE_INFO_EVENT(info)));
                else if (source.handleUpstreamQuery(GST_PAD_PROBE_INFO_QUERY(info)))
                    return GST_PAD_PROBE_HANDLED;
            }
            return GST_PAD_PROBE_OK;
        });
#endif
    }

    virtual ~InternalSource()
    {
        GST_DEBUG_OBJECT(m_src.get(), "Disposing internal source");
        cleanUp();
    }

    void cleanUp()
    {
        stopObserving();

        // Flushing unlocks the basesrc in case its hasn't emitted its first buffer yet.
        if (m_src && !m_hasPushedInitialSample)
            flush();

        if (m_src)
            g_signal_handlers_disconnect_matched(m_src.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);

        if (m_stream)
            g_signal_handlers_disconnect_matched(m_stream.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);

#if USE(GSTREAMER_WEBRTC)
        if (!m_webrtcSourceClientId)
            return;

        if (!m_track)
            return;

        m_incomingPadProbeHandle = nullptr;

        auto& trackSource = m_track->source();
        if (trackSource.isIncomingAudioSource()) {
            auto& source = static_cast<RealtimeIncomingAudioSourceGStreamer&>(trackSource);
            source.unregisterClient(*m_webrtcSourceClientId);
        } else if (trackSource.isIncomingVideoSource()) {
            auto& source = static_cast<RealtimeIncomingVideoSourceGStreamer&>(trackSource);
            source.unregisterClient(*m_webrtcSourceClientId);
        }
#endif
        m_isEnded = true;
    }

    const RefPtr<MediaStreamTrackPrivate>& track() const { return m_track; }
    const String& padName() const { return m_padName; }
    GstElement* get() const { return m_src.get(); }

    void startObserving()
    {
        if (m_isObserving)
            return;

        if (!m_track)
            return;

        GST_DEBUG_OBJECT(m_src.get(), "Starting observation of track %s", m_track->id().utf8().data());
        m_track->addObserver(*this);
        if (m_track->isAudio())
            m_track->source().addAudioSampleObserver(*this);
        else if (m_track->isVideo())
            m_track->source().addVideoFrameObserver(*this);
        m_isObserving = true;
    }

    void stopObserving()
    {
        if (!m_isObserving)
            return;

        if (!m_track)
            return;

        GST_DEBUG_OBJECT(m_src.get(), "Stopping observation of track %s", m_track->id().utf8().data());
        m_isObserving = false;

        if (m_track->isAudio())
            m_track->source().removeAudioSampleObserver(*this);
        else if (m_track->isVideo())
            m_track->source().removeVideoFrameObserver(*this);
        m_track->removeObserver(*this);
    }

    void configureAudioTrack(float volume, bool isMuted, bool isPlaying)
    {
        if (!m_track)
            return;
        ASSERT(m_track->isAudio());
        m_audioTrack->setVolume(volume);
        m_audioTrack->setMuted(isMuted);
        m_audioTrack->setEnabled(m_audioTrack->streamTrack().enabled());
        if (isPlaying)
            m_audioTrack->play();
        else
            m_audioTrack->pause();
    }

    bool signalEndOfStream()
    {
        if (!m_src) [[unlikely]]
            return false;

        return gst_app_src_end_of_stream(GST_APP_SRC(m_src.get())) == GST_FLOW_OK;
    }

    bool hasPrerolled()
    {
        // appsrc delays (EOS) events until it has received the caps event.
        GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_src.get(), "src"));
        GRefPtr caps = adoptGRef(gst_pad_get_current_caps(pad.get()));
        return !!caps;
    }

    void pushSample(const GRefPtr<GstSample>& sample, [[maybe_unused]] const ASCIILiteral logMessage)
    {
        ASSERT(m_src);
        if (!m_src || !m_isObserving)
            return;

        GST_TRACE_OBJECT(m_src.get(), "%s", logMessage.characters());

        bool drop = m_enoughData;
        auto buffer = gst_sample_get_buffer(sample.get());

        if (!m_hasPushedInitialTags) {
            GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_src.get(), "src"));
            gst_pad_push_event(pad.get(), gst_event_new_tag(gst_stream_get_tags(m_stream.get())));
            m_hasPushedInitialTags = true;
        }

        if (m_isVideoTrack && drop) {
            auto* caps = gst_sample_get_caps(sample.get());
            drop = doCapsHaveType(caps, "video"_s) || GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
        }

        if (drop) {
            m_needsDiscont = true;
            GST_TRACE_OBJECT(m_src.get(), "%s queue full already... not pushing", m_isVideoTrack ? "Video" : "Audio");
            return;
        }

        if (m_needsDiscont) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DISCONT);
            m_needsDiscont = false;
        }

        m_hasPushedInitialSample = true;
        gst_app_src_push_sample(GST_APP_SRC(m_src.get()), sample.get());

        updateStats(sample.get());
    }

    void trackStarted(MediaStreamTrackPrivate&) final { };
    void trackMutedChanged(MediaStreamTrackPrivate&) final { };
    void trackSettingsChanged(MediaStreamTrackPrivate&) final { };
    void readyStateChanged(MediaStreamTrackPrivate&) final { };

    void dataFlowStarted(MediaStreamTrackPrivate&) final
    {
        connectIncomingTrack();
    }

    void trackEnded(MediaStreamTrackPrivate&) final
    {
        auto parent = m_parent.get();
        if (!parent)
            return;

        GST_INFO_OBJECT(m_src.get(), "Track ended, parent: %" GST_PTR_FORMAT, parent.get());
        sourceStopped();
        m_isEnded = true;
        webkitMediaStreamSrcEnsureStreamCollectionPosted(WEBKIT_MEDIA_STREAM_SRC(parent.get()));
    }

    void sourceStopped() final
    {
        GST_DEBUG_OBJECT(m_src.get(), "Source stopped");
        stopObserving();

        {
            auto locker = GstObjectLocker(m_src.get());
            if (GST_STATE(m_src.get()) < GST_STATE_PAUSED)
                return;
        }

        {
            Locker locker { m_eosLock };
            m_eosPending = true;
            m_eosCondition.waitFor(m_eosLock, 50_ms);
        }
    }

    void trackEnabledChanged(MediaStreamTrackPrivate& track) final
    {
        GST_INFO_OBJECT(m_src.get(), "Track enabled: %s, resetting stream", boolForPrinting(track.enabled()));

        createGstStream();
        if (auto parent = m_parent.get())
            webkitMediaStreamSrcEnsureStreamCollectionPosted(WEBKIT_MEDIA_STREAM_SRC(parent.get()));

        if (track.isVideo()) {
            m_enoughData = false;
            m_needsDiscont = true;
            if (track.enabled())
                flush();
        }
    }

    void videoFrameAvailable(VideoFrame& videoFrame, VideoFrameTimeMetadata) final
    {
        auto parent = m_parent.get();
        if (!parent || !m_isObserving)
            return;

        updateFirstVideoSampleSeenFlag();

        auto videoFrameSize = videoFrame.presentationSize();
        IntSize captureSize(videoFrameSize.width(), videoFrameSize.height());

        auto gstVideoFrame = static_cast<VideoFrameGStreamer*>(&videoFrame);
        GRefPtr<GstSample> sample = gstVideoFrame->sample();

        // Video encoders require a multiple of two frame size. At least x264enc does anyway.
        if (!m_consumerIsVideoPlayer && !m_isIncomingVideoSource && (captureSize.width() % 2 || captureSize.height() % 2)) {
            captureSize.setWidth(roundUpToMultipleOf(2, captureSize.width()));
            captureSize.setHeight(roundUpToMultipleOf(2, captureSize.height()));
            sample = gstVideoFrame->resizedSample(captureSize);
        }

        if (!m_track)
            return;

        const auto& settings = m_track->settings();
        m_configuredSize.setWidth(settings.width());
        m_configuredSize.setHeight(settings.height());

        if (!m_configuredSize.width())
            m_configuredSize.setWidth(captureSize.width());
        if (!m_configuredSize.height())
            m_configuredSize.setHeight(captureSize.height());

        auto videoRotation = videoFrame.rotation();
        if (videoRotation == VideoFrameRotation::Left || videoRotation == VideoFrameRotation::Right)
            m_configuredSize = m_configuredSize.transposedSize();

        bool videoMirrored = videoFrame.isMirrored();
        if (m_videoRotation != videoRotation || m_videoMirrored != videoMirrored) {
            m_videoRotation = videoRotation;
            m_videoMirrored = videoMirrored;

            auto orientation = makeString(videoMirrored ? "flip-"_s : ""_s, "rotate-"_s, m_videoRotation);
            GST_DEBUG_OBJECT(m_src.get(), "Setting orientation tag: %s", orientation.utf8().data());
            GRefPtr tags = adoptGRef(gst_tag_list_make_writable(gst_stream_get_tags(m_stream.get())));
            gst_tag_list_add(tags.get(), GST_TAG_MERGE_REPLACE, GST_TAG_IMAGE_ORIENTATION, orientation.utf8().data(), nullptr);
            gst_stream_set_tags(m_stream.get(), tags.get());
        }

        if (!m_configuredSize.isEmpty() && m_lastKnownSize != m_configuredSize) {
            GST_DEBUG_OBJECT(m_src.get(), "Video size changed from %dx%d to %dx%d", m_lastKnownSize.width(), m_lastKnownSize.height(), m_configuredSize.width(), m_configuredSize.height());
            m_lastKnownSize = m_configuredSize;
        }

        if (m_track->enabled()) {
            pushSample(sample, "Pushing video frame from enabled track"_s);
            return;
        }

        pushBlackFrame(GST_BUFFER_PTS(gst_sample_get_buffer(sample.get())));
    }

    void audioSamplesAvailable(const MediaTime&, const PlatformAudioData& audioData, const AudioStreamDescription&, size_t) final
    {
        auto parent = m_parent.get();
        if (!parent || !m_isObserving)
            return;

        if (!m_track)
            return;

        if (receivedAudioSampleBeforeVideo())
            return;

        const auto& data = static_cast<const GStreamerAudioData&>(audioData);
        GRefPtr<GstSample> sample = data.getSample();
        if (m_track->enabled()) {
            pushSample(sample, "Pushing audio sample from enabled track"_s);
            return;
        }

        pushSilentSample(GST_BUFFER_PTS(gst_sample_get_buffer(sample.get())));
    }

    Lock* eosLocker() { return &m_eosLock; }
    void notifyEOS()
    {
        assertIsHeld(m_eosLock);
        m_eosPending = false;
        m_isEnded = true;
        m_eosCondition.notifyAll();
    }

    bool eosPending() const
    {
        assertIsHeld(m_eosLock);
        return m_eosPending;
    }

    GstStructure* queryAdditionalStats()
    {
        GUniquePtr<GstStructure> stats;
        GRefPtr query = adoptGRef(gst_query_new_custom(GST_QUERY_CUSTOM, gst_structure_new_empty("webkit-video-decoder-stats")));
        GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_src.get(), "src"));
        if (gst_pad_peer_query(pad.get(), query.get()))
            stats.reset(gst_structure_copy(gst_query_get_structure(query.get())));

        if (!stats)
            stats.reset(gst_structure_new_empty("webkit-video-decoder-stats"));

        gst_structure_set(stats.get(), "track-identifier", G_TYPE_STRING, m_track->id().utf8().data(), nullptr);
        return stats.release();
    }

    bool isEnded() const { return m_isEnded; }

    GstStream* stream() const { return m_stream.get(); }

    void updateFirstVideoSampleSeenFlag();
    bool receivedAudioSampleBeforeVideo();

    const GstStructure* stats() const { return m_stats.get(); }

private:
    InternalSource(GstElement* parent, MediaStreamTrackPrivate& track, const String& padName, bool consumerIsVideoPlayer)
        : m_parent(parent)
        , m_track(&track)
        , m_padName(padName)
        , m_consumerIsVideoPlayer(consumerIsVideoPlayer)
    {
        auto& trackSource = m_track->source();
        m_isIncomingVideoSource = trackSource.isIncomingVideoSource();
        m_isVideoTrack = m_track->isVideo();

        ASCIILiteral namePrefix;
        if (trackSource.isIncomingAudioSource() || m_isIncomingVideoSource)
            namePrefix = "incoming-"_s;
        else if (trackSource.isCaptureSource())
            namePrefix = "capture-"_s;

        static uint64_t audioCounter = 0;
        static uint64_t videoCounter = 0;
        String elementName;
        if (track.isAudio()) {
            m_audioTrack = AudioTrackPrivateMediaStream::create(track);
            elementName = makeString(namePrefix, "audiosrc"_s, audioCounter);
            audioCounter++;
        } else {
            RELEASE_ASSERT(m_isVideoTrack);
            m_videoTrack = VideoTrackPrivateMediaStream::create(track);
            elementName = makeString(namePrefix, "videosrc"_s, videoCounter);
            videoCounter++;
        }

        bool isCaptureTrack = track.isCaptureTrack();
        m_src = makeGStreamerElement("appsrc"_s, elementName);

        g_object_set(m_src.get(), "is-live", TRUE, "format", GST_FORMAT_TIME, "min-percent", 100,
            "do-timestamp", isCaptureTrack, "handle-segment-change", TRUE, nullptr);
        if (track.isVideo())
            g_object_set(m_src.get(), "max-bytes", static_cast<guint64>(2 * MB), nullptr);
        gst_base_src_set_automatic_eos(GST_BASE_SRC_CAST(m_src.get()), FALSE);

        static GstAppSrcCallbacks callbacks = {
            // need_data
            [](GstAppSrc*, unsigned, gpointer userData) {
                auto self = reinterpret_cast<InternalSource*>(userData);
                self->m_enoughData = false;
            },
            // enough_data
            [](GstAppSrc*, gpointer userData) {
                auto self = reinterpret_cast<InternalSource*>(userData);
                self->m_enoughData = true;
            },
            nullptr,
            { nullptr }
        };
        gst_app_src_set_callbacks(GST_APP_SRC(m_src.get()), &callbacks, this, nullptr);

        createGstStream();

        // RealtimeMediaSource::source() is usable only from the main thread, so keep track of
        // capture sources separately.
        if (m_track->source().isCaptureSource())
            m_trackSource = &(m_track->source());

        GRefPtr pad = adoptGRef(gst_element_get_static_pad(m_src.get(), "src"));
    #if USE(LIBWEBRTC)
        // The player's key frame requests go to the remote sender, as libwebrtc's own decoders' do.
        if (m_isIncomingVideoSource) {
            m_keyFrameRequestPadProbeHandle = PadProbeHandle<RealtimeIncomingVideoSource>::create(downcast<RealtimeIncomingVideoSource>(trackSource), GRefPtr(pad), GST_PAD_PROBE_TYPE_EVENT_UPSTREAM, [](const auto& source, const auto&, auto info) -> GstPadProbeReturn {
                if (gst_video_event_is_force_key_unit(GST_PAD_PROBE_INFO_EVENT(info)))
                    source->requestKeyFrame();
                return GST_PAD_PROBE_OK;
            });
        }
    #endif
        m_upstreamQueryPadProbeHandle = PadProbeHandle<InternalSource>::create(*this, WTF::move(pad), GST_PAD_PROBE_TYPE_QUERY_UPSTREAM, [](const auto& self, const auto&, auto info) -> GstPadProbeReturn {
            auto query = GST_PAD_PROBE_INFO_QUERY(info);
            switch (GST_QUERY_TYPE(query)) {
    #if GST_CHECK_VERSION(1, 22, 0)
            case GST_QUERY_SELECTABLE:
                gst_query_set_selectable(query, TRUE);
                return GST_PAD_PROBE_HANDLED;
    #endif
            case GST_QUERY_LATENCY: {
                std::pair<GstClockTime, GstClockTime> latency { GST_CLOCK_TIME_NONE, GST_CLOCK_TIME_NONE };
                if (self->m_trackSource)
                    latency = self->m_trackSource->queryCaptureLatency();

                auto [minLatency, maxLatency] = latency;
                GST_DEBUG_OBJECT(self->m_src.get(), "Latency from capture source is min: %" GST_TIME_FORMAT " max: %" GST_TIME_FORMAT, GST_TIME_ARGS(minLatency), GST_TIME_ARGS(maxLatency));
                if (GST_CLOCK_TIME_IS_VALID(minLatency) && GST_CLOCK_TIME_IS_VALID(maxLatency)) {
                    gst_query_set_latency(query, TRUE, minLatency, maxLatency);
                    return GST_PAD_PROBE_HANDLED;
                }
                break;
            }
            case GST_QUERY_CUSTOM: {
                auto structure = gst_query_writable_structure(query);
                if (gst_structure_has_name(structure, "webkit-media-source-stats")) {
                    const auto stats = self->stats();
                    if (!stats)
                        return GST_PAD_PROBE_OK;

                    gstStructureForeach(stats, [&](auto id, const auto* value) {
                        gstStructureIdSetValue(structure, id, value);
                        return true;
                    });
                    return GST_PAD_PROBE_HANDLED;
                }
                break;
            }
            default:
                break;
            }
            return GST_PAD_PROBE_OK;
        });

        if (!trackSource.isIncomingAudioSource() && !trackSource.isIncomingVideoSource())
            return;

        connectIncomingTrack();
    }

    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }

    void flush()
    {
        GST_DEBUG_OBJECT(m_src.get(), "Flushing");
        gst_element_send_event(m_src.get(), gst_event_new_flush_start());
        gst_element_send_event(m_src.get(), gst_event_new_flush_stop(FALSE));
    }

    void pushBlackFrame(GstClockTime timestamp)
    {
        auto width = m_lastKnownSize.width() ? m_lastKnownSize.width() : 320;
        auto height = m_lastKnownSize.height() ? m_lastKnownSize.height() : 240;

        if (!m_track)
            return;

        int frameRateNumerator, frameRateDenominator;
        gst_util_double_to_fraction(m_track->settings().frameRate(), &frameRateNumerator, &frameRateDenominator);

        if (!m_blackFrameCaps)
            m_blackFrameCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "I420", "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr));
        else {
            auto* structure = gst_caps_get_structure(m_blackFrameCaps.get(), 0);
            int currentWidth, currentHeight;
            gst_structure_get(structure, "width", G_TYPE_INT, &currentWidth, "height", G_TYPE_INT, &currentHeight, nullptr);
            if (currentWidth != width || currentHeight != height)
                m_blackFrameCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "I420", "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr));
        }

        GstVideoInfo info;
        gst_video_info_from_caps(&info, m_blackFrameCaps.get());

        VideoFrameTimeMetadata metadata;
        metadata.captureTime = MonotonicTime::now().secondsSinceEpoch();
        GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
        webkitGstBufferAddVideoFrameMetadata(buffer.get(), WTF::move(metadata), m_videoRotation, m_videoMirrored, VideoFrameContentHint::None);
        {
            GstMappedBuffer data(buffer, GST_MAP_WRITE);
            WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN; // GLib port
            auto uOffset = GST_VIDEO_INFO_PLANE_OFFSET(&info, 1);
            WTF_ALLOW_UNSAFE_BUFFER_USAGE_END;
            auto mutableData = data.mutableSpan<uint8_t>();
            memsetSpan(mutableData.subspan(0, uOffset), 0);
            memsetSpan(mutableData.subspan(uOffset, mutableData.size() - uOffset), 128);
        }
        gst_buffer_add_video_meta_full(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_INFO_FORMAT(&info), GST_VIDEO_INFO_WIDTH(&info),
            GST_VIDEO_INFO_HEIGHT(&info), GST_VIDEO_INFO_N_PLANES(&info), info.offset, info.stride);

        GST_BUFFER_DTS(buffer.get()) = GST_BUFFER_PTS(buffer.get()) = timestamp;

        GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), m_blackFrameCaps.get(), nullptr, nullptr));
        pushSample(sample, "Pushing black video frame"_s);
    }

    void pushSilentSample(GstClockTime timestamp)
    {
        if (!m_silentSampleCaps) {
            DisableMallocRestrictionsForCurrentThreadScope disableMallocRestrictions;
            GstAudioInfo info;
            gst_audio_info_set_format(&info, GST_AUDIO_FORMAT_F32LE, 44100, 1, nullptr);
            m_silentSampleCaps = adoptGRef(gst_audio_info_to_caps(&info));

            m_silentBuffer = adoptGRef(gst_buffer_new_and_alloc(128 * GST_AUDIO_INFO_BPF(&info)));
            {
                GstMappedBuffer map(m_silentBuffer.get(), GST_MAP_WRITE);
                webkitGstAudioFormatFillSilence(info.finfo, map.data(), map.size());
            }
            gst_buffer_add_audio_meta(m_silentBuffer.get(), &info, 128, nullptr);
        }

        GST_BUFFER_DTS(m_silentBuffer.get()) = GST_BUFFER_PTS(m_silentBuffer.get()) = timestamp;
        GRefPtr sample = adoptGRef(gst_sample_new(m_silentBuffer.get(), m_silentSampleCaps.get(), nullptr, nullptr));
        pushSample(sample, "Pushing audio silence from disabled track"_s);
    }

    void createGstStream()
    {
        if (m_src)
            g_signal_handlers_disconnect_matched(m_src.get(), G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, this);

        m_stream = webkitMediaStreamNew(track());

        g_signal_connect_swapped(m_stream.get(), "notify::tags", G_CALLBACK(+[](InternalSource* self) {
            self->m_hasPushedInitialTags = false;
        }), this);
    }

    void updateStats(const GRefPtr<GstSample>& sample)
    {
        // Update stats only for capture sources.
        if (!m_trackSource)
            return;

        if (m_isVideoTrack) {
            if (!m_stats)
                m_stats.reset(gst_structure_new_empty("video-stats"));

            auto frames = gstStructureGet<unsigned>(m_stats.get(), "frames"_s).value_or(0);
            gst_structure_set(m_stats.get(), "width", G_TYPE_UINT, m_configuredSize.width(), "height", G_TYPE_UINT, m_configuredSize.height(), "frames", G_TYPE_UINT, frames + 1, nullptr);

            // https://www.w3.org/TR/webrtc-stats/#dom-rtcvideosourcestats-framespersecond
            // The number of frames originating from this source, measured during the last second.
            // For the first second of this object's lifetime this member MUST NOT exist.
            auto now = MonotonicTime::now().secondsSinceEpoch();
            auto [timeStamp, totalFramesSinceLastMeasurement] = m_frameRateStats;
            if (timeStamp.isNaN())
                m_frameRateStats = { now, 1 };
            else if (now - timeStamp >= 1_s) {
                auto delta = now - timeStamp;
                double frameRate = (totalFramesSinceLastMeasurement + 1) / delta.seconds();
                gst_structure_set(m_stats.get(), "frames-per-second", G_TYPE_DOUBLE, frameRate, nullptr);
                m_frameRateStats = { now, 0 };
            } else
                m_frameRateStats = { timeStamp, totalFramesSinceLastMeasurement + 1 };

            return;
        }

        if (!m_stats)
            m_stats.reset(gst_structure_new_empty("audio-stats"));

        GstAudioInfo info;
        gst_audio_info_from_caps(&info, gst_sample_get_caps(sample.get()));

        auto buffer = gst_sample_get_buffer(sample.get());
        auto samplesPerChannel = static_cast<double>(gst_buffer_get_size(buffer)) / GST_AUDIO_INFO_BPF(&info) / GST_AUDIO_INFO_CHANNELS(&info);
        auto duration = samplesPerChannel / GST_AUDIO_INFO_RATE(&info);

        // Update level approximately 9 times per second, like LibWebRTC.
        if (m_audioSamplesCountSinceLastTotalEnergyCalculation++ == 10) {
            m_audioSamplesCountSinceLastTotalEnergyCalculation = 0;

#if GST_CHECK_VERSION(1, 20, 0)
            if (auto audioLevelMeta = gst_buffer_get_audio_level_meta(buffer)) {
                // The level exposed in the meta is expressed in -dBov (DeciBel relative to overload), so convert back to dBov.
                auto levelDBov = -audioLevelMeta->level;
                // Convert to [0.0, 1.0] amplitude range where 0.0 is silence.
                m_audioLevel = levelDBov == -127 ? 0 : powf(10.0f, levelDBov / 20.0f);
            }

            m_totalAudioEnergy += m_audioLevel * m_audioLevel * duration;
#endif
        }

        m_totalAudioSamplesDuration += duration;
        gst_structure_set(m_stats.get(), "total-samples-duration", G_TYPE_DOUBLE, m_totalAudioSamplesDuration,
            "total-audio-energy", G_TYPE_DOUBLE, m_totalAudioEnergy, "audio-level", G_TYPE_DOUBLE, m_audioLevel, nullptr);
    }

    GThreadSafeWeakPtr<GstElement> m_parent { nullptr };
    RefPtr<MediaStreamTrackPrivate> m_track;
    RefPtr<RealtimeMediaSource> m_trackSource;
    GRefPtr<GstElement> m_src;
    bool m_hasPushedInitialTags { false };
    bool m_hasPushedInitialSample { false };
    bool m_enoughData { false };
    bool m_needsDiscont { false };
    String m_padName;
    bool m_isObserving { false };
    RefPtr<AudioTrackPrivateMediaStream> m_audioTrack;
    RefPtr<VideoTrackPrivateMediaStream> m_videoTrack;
    IntSize m_configuredSize;
    IntSize m_lastKnownSize;
    GRefPtr<GstCaps> m_blackFrameCaps;
    GRefPtr<GstCaps> m_silentSampleCaps;
    GRefPtr<GstBuffer> m_silentBuffer;
    VideoFrame::Rotation m_videoRotation { VideoFrame::Rotation::None };
    bool m_videoMirrored { false };
    bool m_isEnded { false };
    Condition m_eosCondition;
    Lock m_eosLock;
    bool m_eosPending WTF_GUARDED_BY_LOCK(m_eosLock) { false };
    std::optional<int> m_webrtcSourceClientId;
    bool m_consumerIsVideoPlayer { false };
    bool m_isIncomingVideoSource { false };
    GRefPtr<GstStream> m_stream;
    bool m_isVideoTrack { false };
    std::pair<Seconds, unsigned> m_frameRateStats { Seconds::nan(), 0 };
    double m_audioLevel { 0 };
    double m_totalAudioSamplesDuration { 0 };
    double m_totalAudioEnergy { 0 };
    unsigned m_audioSamplesCountSinceLastTotalEnergyCalculation { 0 };
    GUniquePtr<GstStructure> m_stats;
#if USE(GSTREAMER_WEBRTC)
    RefPtr<PadProbeHandle<RealtimeIncomingSourceGStreamer>> m_incomingPadProbeHandle;
#endif
    RefPtr<PadProbeHandle<InternalSource>> m_upstreamQueryPadProbeHandle;
#if USE(LIBWEBRTC)
    RefPtr<PadProbeHandle<RealtimeIncomingVideoSource>> m_keyFrameRequestPadProbeHandle;
#endif
};

class PadProbeData final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<PadProbeData> {
public:
    static RefPtr<PadProbeData> create(GThreadSafeWeakPtr<GstElement>&& element, RealtimeMediaSource::Type sourceType, GRefPtr<GstStream>&& stream, GRefPtr<GstStreamCollection>&& collection)
    {
        return adoptRef(*new PadProbeData(WTF::move(element), sourceType, WTF::move(stream), WTF::move(collection)));
    }

    const GRefPtr<GstStream>& stream() const { return m_stream; }
    [[nodiscard]] GRefPtr<GstElement> element() { return m_element.get(); }
    [[nodiscard]] GRefPtr<GstStreamCollection> takeCollection()
    {
        GRefPtr<GstStreamCollection> result = WTF::move(m_collection);
        return result;
    }
    RealtimeMediaSource::Type sourceType() const { return m_sourceType; }

private:
    PadProbeData(GThreadSafeWeakPtr<GstElement>&& element, RealtimeMediaSource::Type sourceType, GRefPtr<GstStream>&& stream, GRefPtr<GstStreamCollection>&& collection)
        : m_element(WTF::move(element))
        , m_sourceType(sourceType)
        , m_stream(WTF::move(stream))
        , m_collection(WTF::move(collection))
    {
    }
    GThreadSafeWeakPtr<GstElement> m_element;
    RealtimeMediaSource::Type m_sourceType;
    GRefPtr<GstStream> m_stream;
    GRefPtr<GstStreamCollection> m_collection;
};

struct _WebKitMediaStreamSrcPrivate {
    CString uri;
    HashMap<String, RefPtr<InternalSource>> sources;
    RefPtr<WebKitMediaStreamObserver> mediaStreamObserver;
    RefPtr<MediaStreamPrivate> stream;
    Vector<RefPtr<MediaStreamTrackPrivate>> tracks;
    GUniquePtr<GstFlowCombiner> flowCombiner;
    Atomic<unsigned> audioPadCounter;
    Atomic<unsigned> videoPadCounter;
    unsigned groupId;
    bool firstVideoSampleSeen { false };
    Vector<RefPtr<PadProbeHandle<PadProbeData>>> probes;
    Vector<RefPtr<PadProbeData>> probeData;
};

enum {
    WEBKIT_MEDIASTREAM_SRC_PROP_0,
    WEBKIT_MEDIASTREAM_SRC_PROP_IS_LIVE,
    WEBKIT_MEDIASTREAM_SRC_PROP_LAST
};

void InternalSource::updateFirstVideoSampleSeenFlag()
{
    auto parent = m_parent.get();
    if (!parent)
        return;

    auto src = WEBKIT_MEDIA_STREAM_SRC_CAST(parent.get());
    src->priv->firstVideoSampleSeen = true;
}

bool InternalSource::receivedAudioSampleBeforeVideo()
{
    auto parent = m_parent.get();
    if (!parent)
        return false;

    auto src = WEBKIT_MEDIA_STREAM_SRC_CAST(parent.get());
    if (src->priv->firstVideoSampleSeen)
        return false;

    for (auto& track : src->priv->tracks) {
        if (track->isVideo())
            return true;
    }

    return false;
}

void WebKitMediaStreamObserver::activeStatusChanged()
{
    auto src = m_src.get();
    if (!src)
        return;

    auto element = WEBKIT_MEDIA_STREAM_SRC_CAST(src.get());
    auto isActive = element->priv->stream->active();
    GST_DEBUG_OBJECT(element, "MediaStream active status changed to %s", boolForPrinting(isActive));
    if (isActive)
        return;
    webkitMediaStreamSrcEnsureStreamCollectionPosted(element);
}

static void webkitMediaStreamSrcCleanup(WebKitMediaStreamSrc* self, const RefPtr<InternalSource>& source)
{
    ASSERT(isMainThread());
    auto element = GST_ELEMENT_CAST(self);
    auto appSrc = source->get();

    GST_DEBUG_OBJECT(self, "Cleaning-up internal source element %" GST_PTR_FORMAT, appSrc);
    source->cleanUp();

    GRefPtr appSrcPad = adoptGRef(gst_element_get_static_pad(appSrc, "src"));
    self->priv->probes.removeFirstMatching([pad = WTF::move(appSrcPad)](auto& probe) -> bool {
        return probe->pad() == pad;
    });

    const auto& stream = source->stream();
    self->priv->probeData.removeFirstMatching([stream = GRefPtr(stream)](auto& data) -> bool {
        return data->stream() == stream;
    });

    gstElementLockAndSetState(appSrc, GST_STATE_NULL);
    gst_bin_remove(GST_BIN_CAST(self), appSrc);

    GRefPtr pad = adoptGRef(gst_element_get_static_pad(element, source->padName().ascii().data()));
    if (GRefPtr proxyPad = adoptGRef(GST_PAD_CAST(gst_proxy_pad_get_internal(GST_PROXY_PAD(pad.get())))))
        gst_flow_combiner_remove_pad(self->priv->flowCombiner.get(), proxyPad.get());

    gst_pad_set_active(pad.get(), FALSE);
    gst_element_remove_pad(element, pad.get());
}

void WebKitMediaStreamObserver::didRemoveTrack(MediaStreamTrackPrivate& track)
{
    auto src = m_src.get();
    if (!src)
        return;

    auto self = WEBKIT_MEDIA_STREAM_SRC_CAST(src.get());
    auto priv = self->priv;

    GST_DEBUG_OBJECT(self, "Track with ID %s was removed", track.id().utf8().data());

    String sourceId;
    for (auto& [padName, currentSource] : priv->sources) {
        auto sourceTrack = currentSource->track();
        if (!sourceTrack) [[unlikely]]
            continue;
        if (sourceTrack->id() != track.id())
            continue;
        sourceId = padName;
        break;
    }

    // Remove track from internal storage, so that the new stream collection will not reference it.
    priv->tracks.removeFirstMatching([&](auto& item) -> bool {
        return item->id() == track.id();
    });

    if (sourceId.isNull())
        return;

    auto source = priv->sources.take(sourceId);

    // Properly stop data flow. The source stops observing notifications from WebCore.
    if (!source->signalEndOfStream()) {
        // Make sure that the video.videoWidth is reset to 0.
        webkitMediaStreamSrcEnsureStreamCollectionPosted(self);

        callOnMainThread([src = WTF::move(src), source = WTF::move(source)] {
            auto self = WEBKIT_MEDIA_STREAM_SRC_CAST(src.get());
            webkitMediaStreamSrcCleanup(self, source);
        });
        return;
    }

    auto element = GST_ELEMENT_CAST(self);
    GRefPtr pad = adoptGRef(gst_element_get_static_pad(element, source->padName().ascii().data()));

    gst_pad_push_event(pad.get(), gst_event_new_flush_start());
    gst_pad_push_event(pad.get(), gst_event_new_flush_stop(FALSE));
    gst_pad_set_active(pad.get(), false);

    // Make sure that the video.videoWidth is reset to 0.
    webkitMediaStreamSrcEnsureStreamCollectionPosted(self);

    callOnMainThread([src = WTF::move(src), source = WTF::move(source)] {
        auto self = WEBKIT_MEDIA_STREAM_SRC_CAST(src.get());
        webkitMediaStreamSrcCleanup(self, source);
    });
}

static GstURIType webkitMediaStreamSrcUriGetType(GType)
{
    return GST_URI_SRC;
}

static const char* const* webkitMediaStreamSrcUriGetProtocols(GType)
{
    static const char* protocols[] = { "mediastream", nullptr };
    return protocols;
}

static char* webkitMediaStreamSrcUriGetUri(GstURIHandler* handler)
{
    WebKitMediaStreamSrc* self = WEBKIT_MEDIA_STREAM_SRC_CAST(handler);
    return g_strdup(self->priv->uri.data());
}

static gboolean webkitMediaStreamSrcUriSetUri(GstURIHandler* handler, const char* uri, GError**)
{
    WebKitMediaStreamSrc* self = WEBKIT_MEDIA_STREAM_SRC_CAST(handler);
    self->priv->uri = CString(uri);
    return TRUE;
}

static void webkitMediaStreamSrcUriHandlerInit(gpointer gIface, gpointer)
{
    auto* iface = static_cast<GstURIHandlerInterface*>(gIface);
    iface->get_type = webkitMediaStreamSrcUriGetType;
    iface->get_protocols = webkitMediaStreamSrcUriGetProtocols;
    iface->get_uri = webkitMediaStreamSrcUriGetUri;
    iface->set_uri = webkitMediaStreamSrcUriSetUri;
}

#define doInit \
    G_IMPLEMENT_INTERFACE(GST_TYPE_URI_HANDLER, webkitMediaStreamSrcUriHandlerInit); \
    GST_DEBUG_CATEGORY_INIT(webkitMediaStreamSrcDebug, "webkitmediastreamsrc", 0, "mediastreamsrc element");

WEBKIT_DEFINE_TYPE_WITH_CODE(WebKitMediaStreamSrc, webkit_media_stream_src, GST_TYPE_BIN, doInit)

static void webkitMediaStreamSrcSetProperty(GObject* object, guint propertyId, const GValue*, GParamSpec* pspec)
{
    switch (propertyId) {
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propertyId, pspec);
        break;
    }
}

static void webkitMediaStreamSrcGetProperty(GObject* object, guint propertyId, GValue* value, GParamSpec* pspec)
{
    switch (propertyId) {
    case WEBKIT_MEDIASTREAM_SRC_PROP_IS_LIVE:
        g_value_set_boolean(value, TRUE);
        break;
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propertyId, pspec);
        break;
    }
}

static void webkitMediaStreamSrcConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_media_stream_src_parent_class)->constructed(object);

    WebKitMediaStreamSrc* self = WEBKIT_MEDIA_STREAM_SRC_CAST(object);
    auto* priv = self->priv;

    GST_OBJECT_FLAG_SET(GST_OBJECT_CAST(self), static_cast<GstElementFlags>(GST_ELEMENT_FLAG_SOURCE | static_cast<GstElementFlags>(GST_BIN_FLAG_STREAMS_AWARE)));
    gst_bin_set_suppressed_flags(GST_BIN_CAST(self), static_cast<GstElementFlags>(GST_ELEMENT_FLAG_SOURCE | GST_ELEMENT_FLAG_SINK));

    priv->mediaStreamObserver = WebKitMediaStreamObserver::create(GST_ELEMENT_CAST(self));
    priv->flowCombiner = GUniquePtr<GstFlowCombiner>(gst_flow_combiner_new());
    priv->groupId = gst_util_group_id_next();

    // https://bugs.webkit.org/show_bug.cgi?id=214150
    ASSERT(GST_OBJECT_REFCOUNT(self) == 1);
    ASSERT(g_object_is_floating(self));
}

static void webkitMediaStreamSrcDispose(GObject* object)
{
    auto self = WEBKIT_MEDIA_STREAM_SRC_CAST(object);

    GST_DEBUG_OBJECT(self, "Disposing");
    callOnMainThreadAndWait([self] {
        auto priv = self->priv;

        while (!priv->sources.isEmpty())
            webkitMediaStreamSrcCleanup(self, priv->sources.takeFirst());

        if (!priv->stream)
            return;

        priv->stream->removeObserver(*priv->mediaStreamObserver);
        priv->mediaStreamObserver = nullptr;
        priv->stream = nullptr;
        priv->tracks.clear();
        priv->probes.clear();
        priv->probeData.clear();
    });

    G_OBJECT_CLASS(webkit_media_stream_src_parent_class)->dispose(object);
}

static GstStateChangeReturn webkitMediaStreamSrcChangeState(GstElement* element, GstStateChange transition)
{
    GST_DEBUG_OBJECT(element, "%s", gst_state_change_get_name(transition));
    WebKitMediaStreamSrc* self = WEBKIT_MEDIA_STREAM_SRC_CAST(element);
    GstStateChangeReturn result;
    bool noPreroll = false;

    switch (transition) {
    case GST_STATE_CHANGE_READY_TO_PAUSED: {
        noPreroll = true;
        break;
    }
    default:
        break;
    }

    result = GST_ELEMENT_CLASS(webkit_media_stream_src_parent_class)->change_state(element, transition);
    if (result == GST_STATE_CHANGE_FAILURE) {
        GST_DEBUG_OBJECT(element, "%s : %s", gst_state_change_get_name(transition), gst_state_change_return_get_name(result));
        return result;
    }

    switch (transition) {
    case GST_STATE_CHANGE_PAUSED_TO_READY: {
        auto locker = GstObjectLocker(self);
        gst_flow_combiner_reset(self->priv->flowCombiner.get());
        break;
    }
    default:
        break;
    }

    if (noPreroll && result == GST_STATE_CHANGE_SUCCESS)
        result = GST_STATE_CHANGE_NO_PREROLL;

    GST_DEBUG_OBJECT(element, "%s : %s", gst_state_change_get_name(transition), gst_state_change_return_get_name(result));
    return result;
}

static gboolean webkitMediaStreamSrcQuery(GstElement* element, GstQuery* query)
{
    gboolean result = GST_ELEMENT_CLASS(webkit_media_stream_src_parent_class)->query(element, query);

    if (GST_QUERY_TYPE(query) != GST_QUERY_SCHEDULING)
        return result;

    GstSchedulingFlags flags;
    int minSize, maxSize, align;

    gst_query_parse_scheduling(query, &flags, &minSize, &maxSize, &align);
    gst_query_set_scheduling(query, static_cast<GstSchedulingFlags>(flags | GST_SCHEDULING_FLAG_BANDWIDTH_LIMITED), minSize, maxSize, align);
    return TRUE;
}

static void webkit_media_stream_src_class_init(WebKitMediaStreamSrcClass* klass)
{
    GObjectClass* gobjectClass = G_OBJECT_CLASS(klass);
    GstElementClass* gstElementClass = GST_ELEMENT_CLASS(klass);

    gobjectClass->constructed = webkitMediaStreamSrcConstructed;
    gobjectClass->dispose = webkitMediaStreamSrcDispose;
    gobjectClass->get_property = webkitMediaStreamSrcGetProperty;
    gobjectClass->set_property = webkitMediaStreamSrcSetProperty;

    g_object_class_install_property(gobjectClass, WEBKIT_MEDIASTREAM_SRC_PROP_IS_LIVE, g_param_spec_boolean("is-live", nullptr, nullptr,
        TRUE, static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    gstElementClass->change_state = GST_DEBUG_FUNCPTR(webkitMediaStreamSrcChangeState);

    // In GStreamer 1.20 and older urisourcebin mishandles source elements with dynamic pads. This
    // is not an issue in 1.22.
    if (gst_check_version(1, 22, 0))
        gstElementClass->query = GST_DEBUG_FUNCPTR(webkitMediaStreamSrcQuery);

    gst_element_class_add_pad_template(gstElementClass, gst_static_pad_template_get(&videoSrcTemplate));
    gst_element_class_add_pad_template(gstElementClass, gst_static_pad_template_get(&audioSrcTemplate));
}

static GRefPtr<GstStreamCollection> webkitMediaStreamSrcCreateStreamCollection(WebKitMediaStreamSrc* self, bool isEmpty = false);

struct PadChainData {
    GRefPtr<GstStream> stream;
    WebKitMediaStreamSrc* element;
};
WEBKIT_DEFINE_ASYNC_DATA_STRUCT(PadChainData);

static GstFlowReturn webkitMediaStreamSrcChain(GstPad* pad, GstObject*, GstBuffer* buffer)
{
    auto data = reinterpret_cast<PadChainData*>(pad->chaindata);
    auto self = data->element;
    auto element = GST_ELEMENT_CAST(self);

    for (auto& source : self->priv->sources.values()) {
        if (source->stream() != data->stream.get())
            continue;

        {
            Locker locker { *source->eosLocker() };
            if (!source->eosPending())
                continue;
        }

        // Make sure that the video.videoWidth is reset to 0.
        auto streamCollection = webkitMediaStreamSrcCreateStreamCollection(self);
        gst_pad_send_event(pad, gst_event_new_stream_collection(streamCollection.leakRef()));

        auto tags = mediaStreamTrackPrivateGetTags(source->track());
        gst_pad_send_event(pad, gst_event_new_tag(tags.leakRef()));

        {
            Locker locker { *source->eosLocker() };
            source->notifyEOS();
        }
        return GST_FLOW_EOS;
    }

    GstFlowReturn chainResult = gst_proxy_pad_chain_default(pad, GST_OBJECT_CAST(element), buffer);
    GstFlowReturn result = gst_flow_combiner_update_pad_flow(self->priv->flowCombiner.get(), pad, chainResult);

    if (result == GST_FLOW_FLUSHING)
        return chainResult;

    return result;
}

static GRefPtr<GstStreamCollection> webkitMediaStreamSrcCreateStreamCollection(WebKitMediaStreamSrc* self, bool isEmpty)
{
    auto priv = self->priv;
    auto locker = GstObjectLocker(self);
    auto upstreamId = priv->stream ? priv->stream->id() : createVersion4UUIDString();
    GRefPtr streamCollection = adoptGRef(gst_stream_collection_new(upstreamId.ascii().data()));
    if (isEmpty)
        return streamCollection;

    for (auto& source : priv->sources.values()) {
        if (source->isEnded())
            continue;
        GRefPtr<GstStream> stream = source->stream();
        gst_stream_collection_add_stream(streamCollection.get(), stream.leakRef());
    }
    return streamCollection;
}

static void webkitMediaStreamSrcEnsureStreamCollectionPosted(WebKitMediaStreamSrc* self, bool isEmpty)
{
    GST_DEBUG_OBJECT(self, "Posting stream collection");
    DisableMallocRestrictionsForCurrentThreadScope disableMallocRestrictions;
    callOnMainThreadAndWait([&] {
        auto streamCollection = webkitMediaStreamSrcCreateStreamCollection(self, isEmpty);
        GST_DEBUG_OBJECT(self, "Posting stream collection message containing %u streams", gst_stream_collection_get_size(streamCollection.get()));
        gst_element_post_message(GST_ELEMENT_CAST(self), gst_message_new_stream_collection(GST_OBJECT_CAST(self), streamCollection.get()));
    });
    GST_DEBUG_OBJECT(self, "Stream collection posted");
}

void webkitMediaStreamSrcAddTrack(WebKitMediaStreamSrc* self, MediaStreamTrackPrivate* track, bool consumerIsVideoPlayer)
{
    ASCIILiteral sourceType;
    unsigned counter;
    GstStaticPadTemplate* padTemplate;

    if (track->isAudio()) {
        padTemplate = &audioSrcTemplate;
        sourceType = "audio"_s;
        counter = self->priv->audioPadCounter.exchangeAdd(1);
    } else {
        RELEASE_ASSERT(track->isVideo());
        padTemplate = &videoSrcTemplate;
        sourceType = "video"_s;
        counter = self->priv->videoPadCounter.exchangeAdd(1);
    }

    GST_DEBUG_OBJECT(self, "Setup %s source for track %s", sourceType.characters(), track->id().utf8().data());

    auto padName = makeString(sourceType, "_src"_s, counter);
    Ref source = InternalSource::create(GST_ELEMENT_CAST(self), *track, padName, consumerIsVideoPlayer);
    auto* element = source->get();
    gst_bin_add(GST_BIN_CAST(self), element);

    GRefPtr stream = source->stream();
    source->startObserving();
    auto sourceId = source->padName();
    self->priv->sources.add(WTF::move(sourceId), WTF::move(source));
    self->priv->tracks.append(track);

    GRefPtr pad = adoptGRef(gst_element_get_static_pad(element, "src"));
    auto collection = webkitMediaStreamSrcCreateStreamCollection(self);
    RefPtr data = PadProbeData::create(GThreadSafeWeakPtr(GST_ELEMENT_CAST(self)), track->source().type(), GRefPtr(stream), WTF::move(collection));

    GRefPtr stickyStreamStartEvent = adoptGRef(gst_event_new_stream_start(gst_stream_get_stream_id(stream.get())));
    gst_event_set_group_id(stickyStreamStartEvent.get(), self->priv->groupId);
    gst_event_set_stream(stickyStreamStartEvent.get(), stream.get());

    self->priv->probes.append(PadProbeHandle<PadProbeData>::create(*data, GRefPtr(pad), GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, [](const auto& data, const auto& pad, auto info) -> GstPadProbeReturn {
        auto element = data->element();
        if (!element)
            return GST_PAD_PROBE_REMOVE;

        [[maybe_unused]] WebKitMediaStreamSrc* self = WEBKIT_MEDIA_STREAM_SRC_CAST(element.get());

        auto event = GST_PAD_PROBE_INFO_EVENT(info);
        GST_DEBUG_OBJECT(self, "Event %" GST_PTR_FORMAT, event);
        switch (GST_EVENT_TYPE(event)) {
        case GST_EVENT_STREAM_START: {
            const auto& stream = data->stream();
            if (!stream) [[unlikely]]
                return GST_PAD_PROBE_OK;

            GST_DEBUG_OBJECT(self, "Replacing stream-start event");
            auto sequenceNumber = gst_event_get_seqnum(event);

            GRefPtr streamStartEvent = adoptGRef(gst_event_new_stream_start(gst_stream_get_stream_id(stream.get())));
            gst_event_set_group_id(streamStartEvent.get(), self->priv->groupId);
            gst_event_set_stream(streamStartEvent.get(), stream.get());
            gst_event_set_seqnum(streamStartEvent.get(), sequenceNumber);
            gst_pad_probe_info_set_event(info, streamStartEvent.leakRef());
            return GST_PAD_PROBE_OK;
        }
        case GST_EVENT_CAPS: {
            if (auto collection = data->takeCollection()) {
                GST_DEBUG_OBJECT(self, "Pushing stream-collection event");
                gst_pad_push_event(pad.get(), gst_event_new_stream_collection(collection.get()));
                if (data->sourceType() == RealtimeMediaSource::Type::Video) {
                    GST_DEBUG_OBJECT(self, "Requesting a key-frame");
                    gst_pad_send_event(pad.get(), gst_video_event_new_upstream_force_key_unit(GST_CLOCK_TIME_NONE, TRUE, 1));
                }
            }
            return GST_PAD_PROBE_OK;
        }
        default:
            break;
        }

        return GST_PAD_PROBE_OK;
    }));
    self->priv->probeData.append(WTF::move(data));

#ifndef GST_DISABLE_GST_DEBUG
    auto objectPath = GMallocString::unsafeAdoptFromUTF8(gst_object_get_path_string(GST_OBJECT_CAST(self)));
    GST_DEBUG_OBJECT(self, "%s Ghosting %" GST_PTR_FORMAT, objectPath.utf8(), pad.get());
#endif

    auto* ghostPad = webkitGstGhostPadFromStaticTemplate(padTemplate, CStringView::unsafeFromUTF8(padName.utf8().data()), pad.get());
    gst_pad_store_sticky_event(ghostPad, stickyStreamStartEvent.get());
    gst_element_add_pad(GST_ELEMENT_CAST(self), ghostPad);

    GRefPtr proxyPad = adoptGRef(GST_PAD_CAST(gst_proxy_pad_get_internal(GST_PROXY_PAD(ghostPad))));
    gst_flow_combiner_add_pad(self->priv->flowCombiner.get(), proxyPad.get());

    auto padChainData = createPadChainData();
    padChainData->stream = WTF::move(stream);
    padChainData->element = self;

    gst_pad_set_chain_function_full(proxyPad.get(), static_cast<GstPadChainFunction>(webkitMediaStreamSrcChain), padChainData, reinterpret_cast<GDestroyNotify>(destroyPadChainData));
    gst_pad_set_event_function(proxyPad.get(), static_cast<GstPadEventFunction>([](GstPad* pad, GstObject* parent, GstEvent* event) {
        switch (GST_EVENT_TYPE(event)) {
        case GST_EVENT_RECONFIGURE: {
            auto self = WEBKIT_MEDIA_STREAM_SRC_CAST(parent);
            auto locker = GstObjectLocker(self);
            gst_flow_combiner_reset(self->priv->flowCombiner.get());
            break;
        }
        default:
            break;
        }
        return gst_pad_event_default(pad, parent, event);
    }));

    gst_element_sync_state_with_parent(element);
}

void webkitMediaStreamSrcReplaceTrack(WebKitMediaStreamSrc* self, RefPtr<MediaStreamTrackPrivate>&& newTrack)
{
    ASSERT(!self->priv->sources.isEmpty());
    auto sourceId = self->priv->sources.keys().begin();
    const auto& source = self->priv->sources.get(*sourceId);
    source->replaceTrack(WTF::move(newTrack));
}

bool webkitMediaStreamSrcSignalEndOfStream(WebKitMediaStreamSrc* self)
{
    bool result = true;
    GST_DEBUG_OBJECT(self, "Signaling EOS");
    for (auto& source : self->priv->sources.values()) {
        if (!source->signalEndOfStream()) {
            result = false;
            break;
        }
    }

    if (result)
        webkitMediaStreamSrcEnsureStreamCollectionPosted(self, true);
    return result;
}

bool webkitMediaStreamSrcHasPrerolled(WebKitMediaStreamSrc* self)
{
    for (auto& source : self->priv->sources.values()) {
        if (!source->hasPrerolled())
            return false;
    }
    return true;
}

void webkitMediaStreamSrcCharacteristicsChanged([[maybe_unused]] WebKitMediaStreamSrc* self)
{
    GST_DEBUG_OBJECT(self, "MediaStream characteristics changed");
}

void webkitMediaStreamSrcSetStream(WebKitMediaStreamSrc* self, MediaStreamPrivate* stream, bool isVideoPlayer)
{
    ASSERT(WEBKIT_IS_MEDIA_STREAM_SRC(self));
    ASSERT(!self->priv->stream);
    self->priv->stream = stream;

    GST_DEBUG_OBJECT(self, "Associating with MediaStream");
    self->priv->stream->addObserver(*self->priv->mediaStreamObserver.get());
    auto tracks = stream->tracks();
    for (auto& track : tracks) {
        if (!isVideoPlayer && track->isVideo())
            continue;
        webkitMediaStreamSrcAddTrack(self, track.ptr(), isVideoPlayer);
    }

    // Posting an initial empty stream collection while the element hasn't exposed pads yet triggers
    // a critical warning in urisourcebin.
    if (self->priv->sources.isEmpty())
        return;

    webkitMediaStreamSrcEnsureStreamCollectionPosted(self);
}

void webkitMediaStreamSrcConfigureAudioTracks(WebKitMediaStreamSrc* self, float volume, bool isMuted, bool isPlaying)
{
    for (auto& source : self->priv->sources.values()) {
        auto track = source->track();
        if (!track) [[unlikely]]
            continue;
        if (track->isAudio())
            source->configureAudioTrack(volume, isMuted, isPlaying);
    }
}

GstElement* webkitMediaStreamSrcNew()
{
    return GST_ELEMENT_CAST(g_object_new(webkit_media_stream_src_get_type(), nullptr));
}

#undef GST_CAT_DEFAULT

#endif // ENABLE(VIDEO) && ENABLE(MEDIA_STREAM) && USE(GSTREAMER)
