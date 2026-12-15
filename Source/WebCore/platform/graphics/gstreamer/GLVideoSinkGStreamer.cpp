/*
 * Copyright (C) 2019 Igalia S.L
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
#include "GLVideoSinkGStreamer.h"

#if ENABLE(VIDEO) && USE(GSTREAMER_GL)

#include "GStreamerCommon.h"
#include "GStreamerQuirks.h"
#include "GStreamerVideoSinkCommon.h"
#include "GUniquePtrGStreamer.h"
#include "PlatformDisplay.h"
#include <gst/gl/gl.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/glib/GThreadSafeWeakPtr.h>
#include <wtf/glib/WTFGType.h>

#if USE(GBM)
#include "DRMDeviceManager.h"
#include "GBMDevice.h"
#endif

// gstglapi.h may include eglplatform.h and it includes X.h, which
// defines None, breaking MediaPlayer::None enum
#if PLATFORM(X11) && GST_GL_HAVE_PLATFORM_EGL
#undef None
#endif // PLATFORM(X11) && GST_GL_HAVE_PLATFORM_EGL

using namespace WebCore;

enum {
    WEBKIT_GL_VIDEO_SINK_PROP_0,
    WEBKIT_GL_VIDEO_SINK_PROP_STATS,
    WEBKIT_GL_VIDEO_SINK_PROP_LAST
};

GST_DEBUG_CATEGORY_STATIC(webkit_gl_video_sink_debug);
#define GST_CAT_DEFAULT webkit_gl_video_sink_debug

class GLSinkHolder final : public WTF::ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<GLSinkHolder> {
public:
    static RefPtr<GLSinkHolder> create(WTF::GThreadSafeWeakPtr<GstElement>&& element)
    {
        return adoptRef(*new GLSinkHolder(WTF::move(element)));
    }

    [[nodiscard]] GRefPtr<GstElement> sink() { return m_sink.get(); }

private:
    GLSinkHolder(GThreadSafeWeakPtr<GstElement>&& element)
        : m_sink(WTF::move(element))
    {
    }
    GThreadSafeWeakPtr<GstElement> m_sink;
};

struct _WebKitGLVideoSinkPrivate {
    ~_WebKitGLVideoSinkPrivate()
    {
        // Here we are either in the main thread or in a thread created by the gst_async_call_pool.
        // The latter case happens when the player has been destructed while the sink was in an
        // ASYNC state change. The last reference of the sink would then be held by the
        // gst_object_call_async() call made from gstbin's bin_push_state_continue. After the async task
        // completed there would be no reference left and the sink would be finalized, from a thread
        // managed by the thread pool.
        webKitVideoSinkDisconnectSignalHandlers(appSink.get(), signalIdentifiers);
        GST_DEBUG_OBJECT(appSink.get(), "WebKitGLVideoSink finalized.");
    }

    GRefPtr<GstElement> queue;
    GRefPtr<GstElement> appSink;
    WebKitVideoSinkSignalIdentifiers signalIdentifiers;
    RefPtr<PadProbeHandle<GLSinkHolder>> sinkPadProbe;
    RefPtr<GLSinkHolder> sinkPadProbeData;
};

#define GST_GL_CAPS_FORMAT "{ A420, RGBx, RGBA, I420, Y444, YV12, Y41B, Y42B, NV12, NV21, VUYA }"
static GstStaticPadTemplate glVideoSinkTemplate = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS_ANY);

WEBKIT_DEFINE_TYPE_WITH_CODE(WebKitGLVideoSink, webkit_gl_video_sink, GST_TYPE_BIN,
    GST_DEBUG_CATEGORY_INIT(webkit_gl_video_sink_debug, "webkitglvideosink", 0, "GL video sink element"))

#if USE(GBM)
static bool s_isDMABufDisabled;

static void initializeDMABufAvailability()
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        if (!gst_check_version(1, 20, 0))
            return;

        auto value = CStringView::unsafeFromUTF8(g_getenv("WEBKIT_GST_DMABUF_SINK_DISABLED"));
        s_isDMABufDisabled = !value.isEmpty() && (equalLettersIgnoringASCIICase(value.span(), "true"_s) || equalLettersIgnoringASCIICase(value.span(), "1"_s));
        if (!s_isDMABufDisabled && !DRMDeviceManager::singleton().mainGBMDevice(DRMDeviceManager::NodeType::Render))
            s_isDMABufDisabled = true;
    });
}
#endif

static void webKitGLVideoSinkConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_gl_video_sink_parent_class)->constructed(object);

    WebKitGLVideoSink* sink = WEBKIT_GL_VIDEO_SINK(object);

    GST_OBJECT_FLAG_SET(GST_OBJECT_CAST(sink), GST_ELEMENT_FLAG_SINK);
    gst_bin_set_suppressed_flags(GST_BIN_CAST(sink), static_cast<GstElementFlags>(GST_ELEMENT_FLAG_SOURCE | GST_ELEMENT_FLAG_SINK));

    static Atomic<uint64_t> sinkCounter = 0;
    auto sinkName = makeString("webkit-gl-video-appsink-"_s, sinkCounter.exchangeAdd(1));
    sink->priv->appSink = makeGStreamerElement("appsink"_s, sinkName);

    ASSERT(sink->priv->appSink);
    g_object_set(sink->priv->appSink.get(), "enable-last-sample", FALSE, "emit-signals", TRUE, "max-buffers", 1, nullptr);

    // Decouple upstream from the sink, otherwise the sink QoS would kick-in if the GL upload takes
    // too long.
    sink->priv->queue = gst_element_factory_make("queue", nullptr);
    g_object_set(sink->priv->queue.get(), "max-size-buffers", 5, "max-size-time", static_cast<guint64>(0), "max-size-bytes", 0, nullptr);

    gst_bin_add_many(GST_BIN_CAST(sink), sink->priv->queue.get(), sink->priv->appSink.get(), nullptr);
    gst_element_link(sink->priv->queue.get(), sink->priv->appSink.get());

    GRefPtr<GstCaps> caps = adoptGRef(gst_caps_new_empty());

    auto& quirksManager = GStreamerQuirksManager::singleton();
    auto quirkGLCaps = quirksManager.videoSinkGLCapsFormat();
    if (quirkGLCaps)
        gst_caps_append(caps.get(), quirkGLCaps.ref());

#if USE(GBM)
    if (!s_isDMABufDisabled)
        gst_caps_append(caps.get(), buildDMABufCaps().leakRef());
#endif

    GRefPtr glCaps = adoptGRef(gst_caps_from_string("video/x-raw, format = (string) " GST_GL_CAPS_FORMAT));
    gst_caps_set_features(glCaps.get(), 0, gst_caps_features_new(GST_CAPS_FEATURE_MEMORY_GL_MEMORY, nullptr));
    gst_caps_append(caps.get(), glCaps.leakRef());

    GRefPtr sinkPad = adoptGRef(gst_element_get_static_pad(sink->priv->queue.get(), "sink"));

    if (!quirkGLCaps) {
        auto upload = makeGStreamerElement("glupload"_s);
        auto colorconvert = makeGStreamerElement("glcolorconvert"_s);
        RELEASE_ASSERT(upload);
        RELEASE_ASSERT(colorconvert);

        gst_bin_add_many(GST_BIN_CAST(sink), upload, colorconvert, nullptr);
        gst_element_link_many(upload, colorconvert, sink->priv->queue.get(), nullptr);
        sinkPad = adoptGRef(gst_element_get_static_pad(upload, "sink"));

        GstElement* imxVideoConvert = nullptr;
        if (GRefPtr imxVideoConvertFactory = adoptGRef(gst_element_factory_find("imxvideoconvert_g2d"))) {
            imxVideoConvert = gst_element_factory_create(imxVideoConvertFactory.get(), nullptr);
            gst_bin_add(GST_BIN_CAST(sink), imxVideoConvert);
            gst_element_link(imxVideoConvert, upload);
            sinkPad = adoptGRef(gst_element_get_static_pad(imxVideoConvert, "sink"));
        }

        // playbin runs with native-video for this sink, so playsink does not deinterlace.
        if (GRefPtr deinterlaceFactory = adoptGRef(gst_element_factory_find("deinterlace"))) {
            auto* deinterlace = gst_element_factory_create(deinterlaceFactory.get(), nullptr);
            gst_bin_add(GST_BIN_CAST(sink), deinterlace);
            gst_element_link(deinterlace, imxVideoConvert ? imxVideoConvert : upload);
            sinkPad = adoptGRef(gst_element_get_static_pad(deinterlace, "sink"));
        }
    } else {
        sink->priv->sinkPadProbeData = GLSinkHolder::create(GThreadSafeWeakPtr(GST_ELEMENT_CAST(sink)));
        sink->priv->sinkPadProbe = PadProbeHandle<GLSinkHolder>::create(*sink->priv->sinkPadProbeData, GRefPtr(sinkPad), GST_PAD_PROBE_TYPE_QUERY_DOWNSTREAM, [](const auto& holder, const auto&, auto info) -> GstPadProbeReturn {
            auto query = GST_PAD_PROBE_INFO_QUERY(info);
            if (GST_QUERY_TYPE(query) != GST_QUERY_ACCEPT_CAPS)
                return GST_PAD_PROBE_OK;

            GstCaps* caps;
            gst_query_parse_accept_caps(query, &caps);
            if (!caps)
                return GST_PAD_PROBE_OK;

            if (gst_caps_features_contains(gst_caps_get_features(caps, 0), GST_CAPS_FEATURE_MEMORY_GL_MEMORY))
                return GST_PAD_PROBE_OK;

            auto sink = holder->sink();
            if (!sink) [[unlikely]]
                return GST_PAD_PROBE_REMOVE;

            auto& quirksManager = GStreamerQuirksManager::singleton();
            auto isVideoCapsGLCompatible = quirksManager.isVideoCapsGLCompatible(GRefPtr(caps));
            GST_DEBUG_OBJECT(sink.get(), "Accept caps query for caps %" GST_PTR_FORMAT " isVideoCapsGLCompatible=%d", caps, isVideoCapsGLCompatible);
            if (!isVideoCapsGLCompatible)
                return GST_PAD_PROBE_OK;

            GST_DEBUG_OBJECT(sink.get(), "Inserting GL converters before appsink");
            auto priv = WEBKIT_GL_VIDEO_SINK(sink.get())->priv;
            auto upload = makeGStreamerElement("glupload"_s);
            auto colorconvert = makeGStreamerElement("glcolorconvert"_s);
            RELEASE_ASSERT(upload);
            RELEASE_ASSERT(colorconvert);

            GRefPtr sinkPad = adoptGRef(gst_element_get_static_pad(sink.get(), "sink"));
            gst_ghost_pad_set_target(GST_GHOST_PAD_CAST(sinkPad.get()), nullptr);

            gst_bin_add_many(GST_BIN_CAST(sink.get()), upload, colorconvert, nullptr);
            gst_element_link_many(upload, colorconvert, priv->queue.get(), nullptr);
            GRefPtr target = adoptGRef(gst_element_get_static_pad(upload, "sink"));

            GstElement* imxVideoConvert = nullptr;
            if (GRefPtr imxVideoConvertFactory = adoptGRef(gst_element_factory_find("imxvideoconvert_g2d"))) {
                imxVideoConvert = gst_element_factory_create(imxVideoConvertFactory.get(), nullptr);
                gst_bin_add(GST_BIN_CAST(sink.get()), imxVideoConvert);
                gst_element_link(imxVideoConvert, upload);
                target = adoptGRef(gst_element_get_static_pad(imxVideoConvert, "sink"));
            }

            gst_ghost_pad_set_target(GST_GHOST_PAD_CAST(sinkPad.get()), target.get());

            if (imxVideoConvert)
                gst_element_sync_state_with_parent(imxVideoConvert);
            gst_element_sync_state_with_parent(upload);
            gst_element_sync_state_with_parent(colorconvert);

            gst_query_set_accept_caps_result(query, TRUE);
            GST_PAD_PROBE_INFO_FLOW_RETURN(info) = GST_FLOW_OK;
            return GST_PAD_PROBE_HANDLED;
        });
    }

    g_object_set(sink->priv->appSink.get(), "caps", caps.get(), nullptr);
    gst_element_add_pad(GST_ELEMENT_CAST(sink), gst_ghost_pad_new("sink", sinkPad.get()));
}

static GstStateChangeReturn webKitGLVideoSinkChangeState(GstElement* element, GstStateChange transition)
{
    GST_DEBUG_OBJECT(element, "%s", gst_state_change_get_name(transition));

    switch (transition) {
    case GST_STATE_CHANGE_NULL_TO_READY:
    case GST_STATE_CHANGE_READY_TO_READY:
    case GST_STATE_CHANGE_READY_TO_PAUSED: {
        static ASCIILiteral gstGlDisplayContextyType = ASCIILiteral::fromLiteralUnsafe(GST_GL_DISPLAY_CONTEXT_TYPE);
        if (!setGstElementGLContext(element, gstGlDisplayContextyType))
            return GST_STATE_CHANGE_FAILURE;
        if (!setGstElementGLContext(element, "gst.gl.app_context"_s))
            return GST_STATE_CHANGE_FAILURE;
        break;
    }
    default:
        break;
    }

    return GST_ELEMENT_CLASS(webkit_gl_video_sink_parent_class)->change_state(element, transition);
}

static void webKitGLVideoSinkGetProperty(GObject* object, guint propertyId, GValue* value, GParamSpec* paramSpec)
{
    WebKitGLVideoSink* sink = WEBKIT_GL_VIDEO_SINK(object);

    switch (propertyId) {
    case WEBKIT_GL_VIDEO_SINK_PROP_STATS: {
        GUniqueOutPtr<GstStructure> stats;
        g_object_get(sink->priv->appSink.get(), "stats", &stats.outPtr(), nullptr);
        gst_value_set_structure(value, stats.get());
        break;
    }
    default:
        G_OBJECT_WARN_INVALID_PROPERTY_ID(object, propertyId, paramSpec);
        RELEASE_ASSERT_NOT_REACHED();
        break;
    }
}

static void webkit_gl_video_sink_class_init(WebKitGLVideoSinkClass* klass)
{
    GObjectClass* objectClass = G_OBJECT_CLASS(klass);
    GstElementClass* elementClass = GST_ELEMENT_CLASS(klass);

    objectClass->constructed = webKitGLVideoSinkConstructed;
    objectClass->get_property = webKitGLVideoSinkGetProperty;

    gst_element_class_add_pad_template(elementClass, gst_static_pad_template_get(&glVideoSinkTemplate));
    gst_element_class_set_static_metadata(elementClass, "WebKit GL video sink", "Sink/Video", "Renders video", "Philippe Normand <philn@igalia.com>");

    g_object_class_install_property(objectClass, WEBKIT_GL_VIDEO_SINK_PROP_STATS, g_param_spec_boxed("stats", nullptr,
        nullptr, GST_TYPE_STRUCTURE, static_cast<GParamFlags>(G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));

    elementClass->change_state = GST_DEBUG_FUNCPTR(webKitGLVideoSinkChangeState);
}

void webKitGLVideoSinkSetMediaPlayerPrivate(WebKitGLVideoSink* sink, const ThreadSafeWeakPtr<MediaPlayerPrivateGStreamer>& player)
{
    WebKitGLVideoSinkPrivate* priv = sink->priv;

    priv->signalIdentifiers = webKitVideoSinkSetMediaPlayerPrivate(priv->appSink.get(), player);
}

bool webKitGLVideoSinkProbePlatform()
{
    if (!PlatformDisplay::sharedDisplay().gstGLContext()) {
        GST_WARNING("WebKit shared GL context is not available.");
        return false;
    }

#if USE(GBM)
    initializeDMABufAvailability();
#endif

    return isGStreamerPluginAvailable("app"_s) && isGStreamerPluginAvailable("opengl"_s);
}

#undef GST_CAT_DEFAULT

#endif
