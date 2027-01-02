/*
 * Copyright (C) 2022 Igalia S.L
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

#include "VideoFrameGStreamer.h"

#if ENABLE(VIDEO) && USE(GSTREAMER)

#include "GLContext.h"
#include "GStreamerCommon.h"
#include "GStreamerVideoFrameConverter.h"
#include "GraphicsContext.h"
#include "ImageGStreamer.h"
#include "ImageOrientation.h"
#include "NativeImage.h"
#include "PixelBuffer.h"
#include "PixelBufferConversion.h"
#include "PlanarImageConverter.h"
#include "PlatformDisplay.h"
#include "VideoFrameContentHint.h"
#include "VideoPixelFormat.h"
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/TypedArrayInlines.h>
#include <skia/core/SkData.h>
#include <skia/core/SkImage.h>
#include <wtf/glib/GMallocString.h>

#if USE(GBM)
#include <drm_fourcc.h>
#if GST_CHECK_VERSION(1, 24, 0)
#include <gst/video/video-info-dma.h>
#endif // GST_CHECK_VERSION(1, 24, 0)
#endif // USE(GBM)

#if USE(GSTREAMER_GL)
#include <gst/allocators/gstdmabuf.h>
#include <gst/gl/gl.h>
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkPixmap.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

GST_DEBUG_CATEGORY(webkit_video_frame_debug);
GST_DEBUG_CATEGORY_STATIC(GST_CAT_PERFORMANCE);
#define GST_CAT_DEFAULT webkit_video_frame_debug

namespace WebCore {

static void ensureVideoFrameDebugCategoryInitialized()
{
    static std::once_flag debugRegisteredFlag;
    std::call_once(debugRegisteredFlag, [] {
        GST_DEBUG_CATEGORY_INIT(webkit_video_frame_debug, "webkitvideoframe", 0, "WebKit Video Frame");
        GST_DEBUG_CATEGORY_GET(GST_CAT_PERFORMANCE, "GST_PERFORMANCE");
    });
}

#if USE(GBM)
static std::optional<uint32_t> videoFormatToDRMFourcc(GstVideoFormat format)
{
    switch (format) {
    case GST_VIDEO_FORMAT_BGRx:
        return DRM_FORMAT_XRGB8888;
    case GST_VIDEO_FORMAT_RGBx:
        return DRM_FORMAT_XBGR8888;
    case GST_VIDEO_FORMAT_BGRA:
        return DRM_FORMAT_ARGB8888;
    case GST_VIDEO_FORMAT_RGBA:
        return DRM_FORMAT_ABGR8888;
    case GST_VIDEO_FORMAT_I420:
        return DRM_FORMAT_YUV420;
    case GST_VIDEO_FORMAT_YV12:
        return DRM_FORMAT_YVU420;
    case GST_VIDEO_FORMAT_NV12:
        return DRM_FORMAT_NV12;
    case GST_VIDEO_FORMAT_NV21:
        return DRM_FORMAT_NV21;
    case GST_VIDEO_FORMAT_Y444:
        return DRM_FORMAT_YUV444;
    case GST_VIDEO_FORMAT_Y41B:
        return DRM_FORMAT_YUV411;
    case GST_VIDEO_FORMAT_Y42B:
        return DRM_FORMAT_YUV422;
    case GST_VIDEO_FORMAT_P010_10LE:
        return DRM_FORMAT_P010;
    case GST_VIDEO_FORMAT_ENCODED:
        return std::nullopt;
    default:
        break;
    }

    ASSERT_NOT_REACHED_WITH_MESSAGE("Un-handled video format: %s", gst_video_format_to_string(format));
    GST_ERROR("Un-handled video format: %s", gst_video_format_to_string(format));
    return std::nullopt;
}
#endif

VideoFrameGStreamer::Info VideoFrameGStreamer::infoFromCaps(const GRefPtr<GstCaps>& caps)
{
    GstVideoInfo videoInfo;

#if USE(GBM)
    std::optional<DMABufFormat> dmabufFormat;
#if GST_CHECK_VERSION(1, 24, 0)
    if (gst_video_is_dma_drm_caps(caps.get())) {
        GstVideoInfoDmaDrm drmVideoInfo;
        if (!gst_video_info_dma_drm_from_caps(&drmVideoInfo, caps.get())) {
            gst_video_info_from_caps(&videoInfo, caps.get());
            return { videoInfo, std::nullopt };
        }
        if (!gst_video_info_dma_drm_to_video_info(&drmVideoInfo, &videoInfo)) {
            gst_video_info_from_caps(&videoInfo, caps.get());
            return { videoInfo, std::nullopt };
        }
        dmabufFormat = { drmVideoInfo.drm_fourcc, drmVideoInfo.drm_modifier };
        return { videoInfo, dmabufFormat };
    }
#else
    gst_video_info_from_caps(&videoInfo, caps.get());
    if (auto fourccFromFormat = videoFormatToDRMFourcc(GST_VIDEO_INFO_FORMAT(&videoInfo)))
        dmabufFormat = { *fourccFromFormat, DRM_FORMAT_MOD_INVALID };
    return { videoInfo, dmabufFormat };
#endif // GST_CHECK_VERSION(1, 24, 0)
#endif // USE(GBM)

    gst_video_info_from_caps(&videoInfo, caps.get());
    return { videoInfo, { } };
}

RefPtr<VideoFrame> VideoFrame::createFromPixelBuffer(Ref<PixelBuffer>&& pixelBuffer, Init&& init)
{
    VideoFrameGStreamer::CreateOptions options;
    options.rotation = init.rotation;
    options.isMirrored = init.isMirrored;
    options.presentationTime = init.presentationTime;
    // Setting the colorSpace on the caps leads to VP8 full-cycle webcodecs test failures, so don't do that for the time being.
    return VideoFrameGStreamer::createFromPixelBuffer(WTF::move(pixelBuffer), { }, 1, options, { });
}

static RefPtr<ImageGStreamer> convertSampleToImage(const GRefPtr<GstSample>& sample, const GstVideoInfo& videoInfo, bool shouldIgnoreAlpha)
{
    bool hasAlpha = GST_VIDEO_INFO_HAS_ALPHA(&videoInfo) && !shouldIgnoreAlpha;
    // These caps must match the internal format of a cairo surface with CAIRO_FORMAT_ARGB32,
    // so we don't need to perform color conversions when painting the video frame.
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
    auto format = hasAlpha ? "BGRA"_s : "BGRx"_s;
#else
    auto format = hasAlpha ? "ARGB"_s : "xRGB"_s;
#endif
    GRefPtr caps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, format.characters(), "framerate", GST_TYPE_FRACTION, GST_VIDEO_INFO_FPS_N(&videoInfo), GST_VIDEO_INFO_FPS_D(&videoInfo), "width", G_TYPE_INT, GST_VIDEO_INFO_WIDTH(&videoInfo), "height", G_TYPE_INT, GST_VIDEO_INFO_HEIGHT(&videoInfo), nullptr));
    auto convertedSample = GStreamerVideoFrameConverter::singleton().convert(sample, caps);
    if (!convertedSample)
        return nullptr;

    return ImageGStreamer::create(WTF::move(convertedSample));
}

RefPtr<VideoFrame> VideoFrame::fromNativeImage(NativeImage& image)
{
    if (!ensureGStreamerInitialized()) [[unlikely]]
        return nullptr;

    ensureVideoFrameDebugCategoryInitialized();
    GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Creating VideoFrame from native image");

    size_t offsets[GST_VIDEO_MAX_PLANES] = { 0, };
    int strides[GST_VIDEO_MAX_PLANES] = { 0, };

    auto platformImage = image.platformImage();
    auto imageInfo = platformImage->imageInfo();
    const bool needsConversion = imageInfo.colorType() == kRGBA_F16_SkColorType;
    if (needsConversion)
        imageInfo = imageInfo.makeColorType(kRGBA_8888_SkColorType);
    strides[0] = imageInfo.minRowBytes();
    auto width = imageInfo.width();
    auto height = imageInfo.height();
    auto size = imageInfo.computeMinByteSize();

    GRefPtr<GstBuffer> buffer;
    if (platformImage->isTextureBacked() || needsConversion) {
        if (platformImage->isTextureBacked() && !PlatformDisplay::sharedDisplay().skiaGLContext()->makeContextCurrent())
            return nullptr;

        auto data = SkData::MakeUninitialized(size);
        auto* grContext = image.grContext();
        if (!platformImage->readPixels(grContext, imageInfo, static_cast<uint8_t*>(data->writable_data()), strides[0], 0, 0))
            return nullptr;

        auto* bytes = data->writable_data();
        buffer = adoptGRef(gst_buffer_new_wrapped_full(GST_MEMORY_FLAG_READONLY, bytes, size, 0, size, data.release(), [](gpointer userData) {
            auto data = sk_sp<SkData>(static_cast<SkData*>(userData));
        }));
    } else {
        SkPixmap pixmap;
        if (!platformImage->peekPixels(&pixmap))
            return nullptr;

        buffer = adoptGRef(gst_buffer_new_wrapped_full(GST_MEMORY_FLAG_READONLY, pixmap.writable_addr(), size, 0, size, SkRef(platformImage.get()), [](gpointer userData) {
            SkSafeUnref(static_cast<SkImage*>(userData));
        }));
    }

    GstVideoFormat format = GST_VIDEO_FORMAT_UNKNOWN;
    switch (imageInfo.colorType()) {
    case kBGRA_8888_SkColorType:
        format = imageInfo.alphaType() == kOpaque_SkAlphaType ? GST_VIDEO_FORMAT_BGRx : GST_VIDEO_FORMAT_BGRA;
        break;
    case kRGB_888x_SkColorType:
        format = GST_VIDEO_FORMAT_RGBx;
        break;
    case kRGBA_8888_SkColorType:
        format = GST_VIDEO_FORMAT_RGBA;
        break;
    default:
        return nullptr;
    }

    gst_buffer_add_video_meta_full(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, format, width, height, 1, offsets, strides);

    GRefPtr caps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, gst_video_format_to_string(format), "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, nullptr));
    auto info = VideoFrameGStreamer::infoFromCaps(caps);
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), { { width, height }, WTF::move(info) });
}

// width and height count the samples of the plane, each made of channels bytes.
static bool copyToGstBufferPlane(std::span<uint8_t> destination, const GstVideoInfo& info, size_t planeIndex, std::span<const uint8_t> source, const ComputedPlaneLayout& layout, size_t width, size_t height, uint8_t channels)
{
    WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN; // GLib port
    size_t destinationOffset = GST_VIDEO_INFO_PLANE_OFFSET(&info, planeIndex);
    size_t destinationStride = GST_VIDEO_INFO_PLANE_STRIDE(&info, planeIndex);
    WTF_ALLOW_UNSAFE_BUFFER_USAGE_END; // GLib port
    auto sourcePlane = PlanarImageConverter::makePlane(source, layout.destinationOffset, layout.destinationStride, width, height, PlanarImageConverter::eightBit, channels);
    auto destinationPlane = PlanarImageConverter::makePlane(destination, destinationOffset, destinationStride, width, height, PlanarImageConverter::eightBit, channels);
    if (!sourcePlane || !destinationPlane || !PlanarImageConverter::copyPlane(*sourcePlane, *destinationPlane)) {
        GST_WARNING("Plane %zu doesn't fit in the source or destination buffer", planeIndex);
        return false;
    }
    return true;
}

static VideoFrameGStreamer::CreateOptions createOptionsWithInit(size_t width, size_t height, const GstVideoInfo& info, const VideoFrame::Init& init)
{
    VideoFrameGStreamer::CreateOptions options { { static_cast<int>(width), static_cast<int>(height) }, { { info } } };
    options.rotation = init.rotation;
    options.isMirrored = init.isMirrored;
    options.presentationTime = init.presentationTime;
    return options;
}

RefPtr<VideoFrame> VideoFrame::createNV12(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& planeY, const ComputedPlaneLayout& planeUV, Init&& init)
{
    ensureVideoFrameDebugCategoryInitialized();
    GST_TRACE("Creating VideoFrame from NV12 raw buffer");

    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_NV12, width, height);
    fillVideoInfoColorimetryFromColorSpace(&info, init.colorSpace);

    GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
    {
        GstMappedBuffer mappedBuffer(buffer, GST_MAP_WRITE);
        auto destinationSpan = mappedBuffer.mutableSpan<uint8_t>();
        constexpr auto subsampling = PlanarImageConverter::ChromaSubsampling::HorizontalAndVertical;
        if (!copyToGstBufferPlane(destinationSpan, info, 0, span, planeY, width, height, 1)
            || !copyToGstBufferPlane(destinationSpan, info, 1, span, planeUV, PlanarImageConverter::chromaWidth(subsampling, width), PlanarImageConverter::chromaHeight(subsampling, height), 2))
            return nullptr;
    }
    gst_buffer_add_video_meta(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_NV12, width, height);

    GRefPtr caps = adoptGRef(gst_video_info_to_caps(&info));
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), createOptionsWithInit(width, height, info, init), WTF::move(init.colorSpace));
}

static RefPtr<VideoFrame> createRGBFrame(GstVideoFormat format, std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& plane, VideoFrame::Init&& init)
{
    ensureVideoFrameDebugCategoryInitialized();
    GST_TRACE("Creating VideoFrame from %s raw buffer", gst_video_format_to_string(format));

    GstVideoInfo info;
    gst_video_info_set_format(&info, format, width, height);
    fillVideoInfoColorimetryFromColorSpace(&info, init.colorSpace);

    GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
    {
        GstMappedBuffer mappedBuffer(buffer, GST_MAP_WRITE);
        auto destinationSpan = mappedBuffer.mutableSpan<uint8_t>();
        constexpr uint8_t rgbaChannelCount = 4;
        if (!copyToGstBufferPlane(destinationSpan, info, 0, span, plane, width, height, rgbaChannelCount))
            return nullptr;
    }

    gst_buffer_add_video_meta(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, format, width, height);
    GRefPtr caps = adoptGRef(gst_video_info_to_caps(&info));
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), createOptionsWithInit(width, height, info, init), WTF::move(init.colorSpace));
}

RefPtr<VideoFrame> VideoFrame::createRGBA(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& plane, Init&& init)
{
    return createRGBFrame(GST_VIDEO_FORMAT_RGBA, span, width, height, plane, WTF::move(init));
}

RefPtr<VideoFrame> VideoFrame::createBGRA(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& plane, Init&& init)
{
    return createRGBFrame(GST_VIDEO_FORMAT_BGRA, span, width, height, plane, WTF::move(init));
}

// The fourth byte of RGBX and BGRX is padding: it is kept as is but ignored, frames are always opaque.
RefPtr<VideoFrame> VideoFrame::createRGBX(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& plane, Init&& init)
{
    return createRGBFrame(GST_VIDEO_FORMAT_RGBx, span, width, height, plane, WTF::move(init));
}

RefPtr<VideoFrame> VideoFrame::createBGRX(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& plane, Init&& init)
{
    return createRGBFrame(GST_VIDEO_FORMAT_BGRx, span, width, height, plane, WTF::move(init));
}

RefPtr<VideoFrame> VideoFrame::createI420(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& planeY, const ComputedPlaneLayout& planeU, const ComputedPlaneLayout& planeV, Init&& init)
{
    ensureVideoFrameDebugCategoryInitialized();
    GST_TRACE("Creating VideoFrame from I420 raw buffer");
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_I420, width, height);
    fillVideoInfoColorimetryFromColorSpace(&info, init.colorSpace);

    GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
    gst_buffer_memset(buffer.get(), 0, 0, span.size_bytes());
    {
        GstMappedBuffer mappedBuffer(buffer, GST_MAP_WRITE);
        auto destinationSpan = mappedBuffer.mutableSpan<uint8_t>();
        constexpr auto subsampling = PlanarImageConverter::ChromaSubsampling::HorizontalAndVertical;
        auto chromaWidth = PlanarImageConverter::chromaWidth(subsampling, width);
        auto chromaHeight = PlanarImageConverter::chromaHeight(subsampling, height);
        if (!copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_Y, span, planeY, width, height, 1)
            || !copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_U, span, planeU, chromaWidth, chromaHeight, 1)
            || !copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_V, span, planeV, chromaWidth, chromaHeight, 1))
            return nullptr;
    }
    gst_buffer_add_video_meta(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_I420, width, height);

    GRefPtr caps = adoptGRef(gst_video_info_to_caps(&info));
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), createOptionsWithInit(width, height, info, init), WTF::move(init.colorSpace));
}

RefPtr<VideoFrame> VideoFrame::createI420A(std::span<const uint8_t> span, size_t width, size_t height, const ComputedPlaneLayout& planeY, const ComputedPlaneLayout& planeU, const ComputedPlaneLayout& planeV, const ComputedPlaneLayout& planeA, Init&& init)
{
    GstVideoInfo info;
    gst_video_info_set_format(&info, GST_VIDEO_FORMAT_A420, width, height);
    fillVideoInfoColorimetryFromColorSpace(&info, init.colorSpace);

    GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
    gst_buffer_memset(buffer.get(), 0, 0, span.size_bytes());
    {
        GstMappedBuffer mappedBuffer(buffer, GST_MAP_WRITE);
        auto destinationSpan = mappedBuffer.mutableSpan<uint8_t>();
        constexpr auto subsampling = PlanarImageConverter::ChromaSubsampling::HorizontalAndVertical;
        auto chromaWidth = PlanarImageConverter::chromaWidth(subsampling, width);
        auto chromaHeight = PlanarImageConverter::chromaHeight(subsampling, height);
        if (!copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_Y, span, planeY, width, height, 1)
            || !copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_U, span, planeU, chromaWidth, chromaHeight, 1)
            || !copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_V, span, planeV, chromaWidth, chromaHeight, 1)
            || !copyToGstBufferPlane(destinationSpan, info, GST_VIDEO_COMP_A, span, planeA, width, height, 1))
            return nullptr;
    }
    gst_buffer_add_video_meta(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, GST_VIDEO_FORMAT_A420, width, height);

    GRefPtr caps = adoptGRef(gst_video_info_to_caps(&info));
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), createOptionsWithInit(width, height, info, init), WTF::move(init.colorSpace));
}

// GStreamer formats whose planes hold the same bytes as the WebCodecs planar formats.
static std::optional<GstVideoFormat> gstVideoFormatForPlanarYUV(VideoPixelFormat format)
{
    switch (format) {
    case VideoPixelFormat::I420:
        return GST_VIDEO_FORMAT_I420;
    case VideoPixelFormat::I422:
        return GST_VIDEO_FORMAT_Y42B;
    case VideoPixelFormat::I444:
        return GST_VIDEO_FORMAT_Y444;
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
    case VideoPixelFormat::I420P10:
        return GST_VIDEO_FORMAT_I420_10LE;
    case VideoPixelFormat::I420P12:
        return GST_VIDEO_FORMAT_I420_12LE;
    case VideoPixelFormat::I422P10:
        return GST_VIDEO_FORMAT_I422_10LE;
    case VideoPixelFormat::I422P12:
        return GST_VIDEO_FORMAT_I422_12LE;
    case VideoPixelFormat::I444P10:
        return GST_VIDEO_FORMAT_Y444_10LE;
    case VideoPixelFormat::I444P12:
        return GST_VIDEO_FORMAT_Y444_12LE;
    case VideoPixelFormat::I420AP10:
        return GST_VIDEO_FORMAT_A420_10LE;
    case VideoPixelFormat::I422AP10:
        return GST_VIDEO_FORMAT_A422_10LE;
    case VideoPixelFormat::I444AP10:
        return GST_VIDEO_FORMAT_A444_10LE;
#if GST_CHECK_VERSION(1, 24, 0)
    case VideoPixelFormat::I420AP12:
        return GST_VIDEO_FORMAT_A420_12LE;
    case VideoPixelFormat::I422AP12:
        return GST_VIDEO_FORMAT_A422_12LE;
    case VideoPixelFormat::I444AP12:
        return GST_VIDEO_FORMAT_A444_12LE;
#endif
#else
    case VideoPixelFormat::I420P10:
        return GST_VIDEO_FORMAT_I420_10BE;
    case VideoPixelFormat::I420P12:
        return GST_VIDEO_FORMAT_I420_12BE;
    case VideoPixelFormat::I422P10:
        return GST_VIDEO_FORMAT_I422_10BE;
    case VideoPixelFormat::I422P12:
        return GST_VIDEO_FORMAT_I422_12BE;
    case VideoPixelFormat::I444P10:
        return GST_VIDEO_FORMAT_Y444_10BE;
    case VideoPixelFormat::I444P12:
        return GST_VIDEO_FORMAT_Y444_12BE;
    case VideoPixelFormat::I420AP10:
        return GST_VIDEO_FORMAT_A420_10BE;
    case VideoPixelFormat::I422AP10:
        return GST_VIDEO_FORMAT_A422_10BE;
    case VideoPixelFormat::I444AP10:
        return GST_VIDEO_FORMAT_A444_10BE;
#if GST_CHECK_VERSION(1, 24, 0)
    case VideoPixelFormat::I420AP12:
        return GST_VIDEO_FORMAT_A420_12BE;
    case VideoPixelFormat::I422AP12:
        return GST_VIDEO_FORMAT_A422_12BE;
    case VideoPixelFormat::I444AP12:
        return GST_VIDEO_FORMAT_A444_12BE;
#endif
#endif
#if GST_CHECK_VERSION(1, 24, 0)
    case VideoPixelFormat::I422A:
        return GST_VIDEO_FORMAT_A422;
    case VideoPixelFormat::I444A:
        return GST_VIDEO_FORMAT_A444;
#else
    case VideoPixelFormat::I420AP12:
    case VideoPixelFormat::I422A:
    case VideoPixelFormat::I422AP12:
    case VideoPixelFormat::I444A:
    case VideoPixelFormat::I444AP12:
#endif
    case VideoPixelFormat::I420A:
    case VideoPixelFormat::NV12:
    case VideoPixelFormat::RGBA:
    case VideoPixelFormat::RGBX:
    case VideoPixelFormat::BGRA:
    case VideoPixelFormat::BGRX:
        return { };
    }
    ASSERT_NOT_REACHED();
    return { };
}

RefPtr<VideoFrame> VideoFrame::createPlanarYUV(VideoPixelFormat format, std::span<const uint8_t> span, size_t width, size_t height, std::span<const ComputedPlaneLayout> layouts, Init&& init)
{
    ensureVideoFrameDebugCategoryInitialized();
    auto layout = planarYUVFormatLayout(format);
    auto gstFormat = gstVideoFormatForPlanarYUV(format);
    if (!layout || !gstFormat || !width || !height || layouts.size() != (layout->hasAlpha ? 4u : 3u))
        return nullptr;
    GST_TRACE("Creating VideoFrame from %s raw buffer", gst_video_format_to_string(*gstFormat));

    GstVideoInfo info;
    if (!gst_video_info_set_format(&info, *gstFormat, width, height))
        return nullptr;
    fillVideoInfoColorimetryFromColorSpace(&info, init.colorSpace);

    GRefPtr buffer = adoptGRef(gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&info), nullptr));
    if (!buffer)
        return nullptr;
    {
        GstMappedBuffer mappedBuffer(buffer, GST_MAP_WRITE);
        if (!mappedBuffer)
            return nullptr;
        auto destination = mappedBuffer.mutableSpan<uint8_t>();
        auto sampleFormat = layout->format;
        for (unsigned plane = 0; plane < layouts.size(); ++plane) {
            WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN; // GLib port
            size_t planeWidth = GST_VIDEO_INFO_COMP_WIDTH(&info, plane);
            size_t planeHeight = GST_VIDEO_INFO_COMP_HEIGHT(&info, plane);
            size_t destinationOffset = GST_VIDEO_INFO_PLANE_OFFSET(&info, plane);
            size_t destinationStride = GST_VIDEO_INFO_PLANE_STRIDE(&info, plane);
            WTF_ALLOW_UNSAFE_BUFFER_USAGE_END;
            auto sourcePlane = PlanarImageConverter::makePlane(span, layouts[plane].destinationOffset, layouts[plane].destinationStride, planeWidth, planeHeight, sampleFormat);
            auto destinationPlane = PlanarImageConverter::makePlane(destination, destinationOffset, destinationStride, planeWidth, planeHeight, sampleFormat);
            if (!sourcePlane || !destinationPlane || !PlanarImageConverter::copyPlane(*sourcePlane, *destinationPlane)) {
                GST_WARNING("%s plane %u doesn't fit in the source or destination buffer", gst_video_format_to_string(*gstFormat), plane);
                return nullptr;
            }
        }
    }
    gst_buffer_add_video_meta(buffer.get(), GST_VIDEO_FRAME_FLAG_NONE, *gstFormat, width, height);

    GRefPtr caps = adoptGRef(gst_video_info_to_caps(&info));
    GRefPtr sample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
    return VideoFrameGStreamer::create(WTF::move(sample), createOptionsWithInit(width, height, info, init), WTF::move(init.colorSpace));
}

static inline void setBufferFields(GstBuffer* buffer, const MediaTime& presentationTime, double frameRate)
{
    GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_LIVE);
    GST_BUFFER_DTS(buffer) = GST_BUFFER_PTS(buffer) = toGstClockTime(presentationTime);
    GST_BUFFER_DURATION(buffer) = toGstClockTime(1_s / frameRate);
}

static MediaTime presentationTimeFromSample(const GRefPtr<GstSample>& sample)
{
    auto buffer = gst_sample_get_buffer(sample.get());
    if (!GST_IS_BUFFER(buffer))
        return MediaTime::invalidTime();

    if (GST_BUFFER_PTS_IS_VALID(buffer))
        return fromGstClockTime(GST_BUFFER_PTS(buffer));

    return MediaTime::invalidTime();
}

Ref<VideoFrameGStreamer> VideoFrameGStreamer::create(GRefPtr<GstSample>&& sample, const CreateOptions& options, PlatformVideoColorSpace&& colorSpace)
{
    CreateOptions newOptions = options;
    auto caps = gst_sample_get_caps(sample.get());
    if (!colorSpace.isValid() && doCapsHaveType(caps, GST_VIDEO_CAPS_TYPE_PREFIX))
        colorSpace = videoColorSpaceFromCaps(caps);

    if (options.presentationTime.isInvalid())
        newOptions.presentationTime = presentationTimeFromSample(sample);

    return adoptRef(*new VideoFrameGStreamer(WTF::move(sample), newOptions, WTF::move(colorSpace)));
}

Ref<VideoFrameGStreamer> VideoFrameGStreamer::createWrappedSample(const GRefPtr<GstSample>& sample, std::optional<CreateOptions> options)
{
    auto createOptions = options.value_or(CreateOptions { });
    auto caps = gst_sample_get_caps(sample.get());
    if (createOptions.presentationSize.isEmpty()) {
        auto size = getVideoResolutionFromCaps(caps);
        RELEASE_ASSERT(size);
        createOptions.presentationSize = { static_cast<int>(size->width()), static_cast<int>(size->height()) };
    }
    if (!createOptions.info)
        createOptions.info = infoFromCaps(GRefPtr(caps));
    if (createOptions.presentationTime.isInvalid())
        createOptions.presentationTime = presentationTimeFromSample(sample);

    return adoptRef(*new VideoFrameGStreamer(sample, createOptions, videoColorSpaceFromCaps(caps)));
}

RefPtr<VideoFrameGStreamer> VideoFrameGStreamer::createFromPixelBuffer(Ref<PixelBuffer>&& pixelBuffer, const IntSize& destinationSize, double frameRate, const CreateOptions& options, PlatformVideoColorSpace&& colorSpace)
{
    ensureGStreamerInitialized();

    ensureVideoFrameDebugCategoryInitialized();
    auto size = pixelBuffer->size();

    // GStreamer video frames have straight alpha. ImageGStreamer draws them as unpremultiplied.
    auto pixelFormat = pixelBuffer->format().pixelFormat;
    ASSERT(pixelBuffer->format().alphaFormat == AlphaPremultiplication::Unpremultiplied || pixelFormat == PixelFormat::RGBX8 || pixelFormat == PixelFormat::BGRX8);

    GstVideoFormat format;
    switch (pixelFormat) {
    case PixelFormat::RGBX8:
        format = GST_VIDEO_FORMAT_RGBx;
        break;
    case PixelFormat::RGBA8:
        format = GST_VIDEO_FORMAT_RGBA;
        break;
    case PixelFormat::BGRX8:
        format = GST_VIDEO_FORMAT_BGRx;
        break;
    case PixelFormat::BGRA8:
        format = GST_VIDEO_FORMAT_BGRA;
        break;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case PixelFormat::RGBA16F:
        ASSERT_NOT_REACHED();
        return nullptr;
#endif
    };

    auto sizeInBytes = pixelBuffer->bytes().size();
    auto dataBaseAddress = pixelBuffer->bytes().data();
    auto leakedPixelBuffer = &pixelBuffer.leakRef();

    GRefPtr buffer = adoptGRef(gst_buffer_new_wrapped_full(GST_MEMORY_FLAG_READONLY, dataBaseAddress, sizeInBytes, 0, sizeInBytes, leakedPixelBuffer, [](gpointer userData) {
        static_cast<PixelBuffer*>(userData)->deref();
    }));

    auto width = size.width();
    auto height = size.height();

    auto formatName = UTF8CStringView::unsafeFromUTF8(gst_video_format_to_string(format));
    GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Creating %s VideoFrame from pixel buffer", formatName.utf8());

    int frameRateNumerator, frameRateDenominator;
    gst_util_double_to_fraction(frameRate, &frameRateNumerator, &frameRateDenominator);

    GRefPtr caps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, formatName.utf8(), "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, nullptr));
    if (frameRate)
        gst_caps_set_simple(caps.get(), "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr);

    GMallocString colorimetry;
    if (colorSpace.isValid()) {
        auto gstColorimetry = colorimetryFromColorSpace(colorSpace);
        colorimetry = GMallocString::unsafeAdoptFromUTF8(gst_video_colorimetry_to_string(&gstColorimetry));
    }
    if (!colorimetry.isEmpty())
        gst_caps_set_simple(caps.get(), "colorimetry", G_TYPE_STRING, colorimetry.utf8(), nullptr);

    GRefPtr<GstSample> sample;
    Info info;

    // Optionally resize the video frame to fit destinationSize. This code path is used mostly by
    // the mock realtime video source when the gUM constraints specifically required exact width
    // and/or height values.
    if (!destinationSize.isZero() && size != destinationSize) {
        GstVideoInfo inputInfo;
        gst_video_info_from_caps(&inputInfo, caps.get());

        width = destinationSize.width();
        height = destinationSize.height();
        GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Resizing frame from %dx%d to %dx%d", size.width(), size.height(), width, height);
        GRefPtr outputCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, formatName.utf8(), "width", G_TYPE_INT, width,
            "height", G_TYPE_INT, height, nullptr));
        if (frameRate)
            gst_caps_set_simple(outputCaps.get(), "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr);
        if (!colorimetry.isEmpty())
            gst_caps_set_simple(outputCaps.get(), "colorimetry", G_TYPE_STRING, colorimetry.utf8(), nullptr);

        GRefPtr inputSample = adoptGRef(gst_sample_new(buffer.get(), caps.get(), nullptr, nullptr));
        sample = GStreamerVideoFrameConverter::singleton().convert(inputSample, outputCaps);
        if (!sample)
            return nullptr;

        info = infoFromCaps(outputCaps);
        GRefPtr buffer = gst_sample_get_buffer(sample.get());
        auto outputBuffer = webkitGstBufferSetVideoFrameMetadata(WTF::move(buffer), options.timeMetadata, options.rotation, options.isMirrored, options.contentHint);
        if (!outputBuffer)
            return nullptr;
        setBufferFields(outputBuffer.get(), options.presentationTime, frameRate);
        sample = adoptGRef(gst_sample_make_writable(sample.leakRef()));
        gst_sample_set_buffer(sample.get(), outputBuffer.get());
    } else {
        auto outputBuffer = webkitGstBufferSetVideoFrameMetadata(WTF::move(buffer), options.timeMetadata, options.rotation, options.isMirrored, options.contentHint);
        if (!outputBuffer)
            return nullptr;
        gst_buffer_add_video_meta(outputBuffer.get(), GST_VIDEO_FRAME_FLAG_NONE, format, width, height);
        setBufferFields(outputBuffer.get(), options.presentationTime, frameRate);
        sample = adoptGRef(gst_sample_new(outputBuffer.get(), caps.get(), nullptr, nullptr));
        info = infoFromCaps(caps);
    }

    if (!colorSpace.isValid())
        colorSpace = videoColorSpaceFromCaps(gst_sample_get_caps(sample.get()));

    CreateOptions newOptions = options;
    newOptions.info = WTF::move(info);
    newOptions.presentationSize = IntSize(width, height);
    return adoptRef(*new VideoFrameGStreamer(WTF::move(sample), newOptions, WTF::move(colorSpace)));
}

VideoFrameGStreamer::VideoFrameGStreamer(GRefPtr<GstSample>&& sample, const CreateOptions& options, PlatformVideoColorSpace&& colorSpace)
    : VideoFrame(options.presentationTime, options.isMirrored, options.rotation, WTF::move(colorSpace))
    , m_sample(WTF::move(sample))
    , m_presentationSize(options.presentationSize)
{
    ensureVideoFrameDebugCategoryInitialized();
    ASSERT(m_sample);

    m_info = options.info.value_or(infoFromCaps(GRefPtr(gst_sample_get_caps(m_sample.get()))));

    setMemoryTypeFromCaps();

    if (!GST_IS_BUFFER(gst_sample_get_buffer(m_sample.get())))
        return;

    setMetadata(options.timeMetadata, options.contentHint, options.colorSpace);
}

VideoFrameGStreamer::VideoFrameGStreamer(const GRefPtr<GstSample>& sample, const CreateOptions& options, PlatformVideoColorSpace&& colorSpace)
    : VideoFrame(options.presentationTime, false, options.rotation, WTF::move(colorSpace))
    , m_sample(sample)
    , m_presentationSize(options.presentationSize)
{
    ASSERT(m_sample);

    ensureVideoFrameDebugCategoryInitialized();
    setMemoryTypeFromCaps();

    m_info = options.info.value_or(infoFromCaps(GRefPtr(gst_sample_get_caps(m_sample.get()))));

    auto buffer = gst_sample_get_buffer(sample.get());
    auto [videoRotationFromMeta, isMirrored] = webkitGstBufferGetVideoRotation(buffer);
    initializeCharacteristics(options.presentationTime, isMirrored, videoRotationFromMeta);
}

void VideoFrameGStreamer::setFrameRate(double frameRate)
{
    GRefPtr caps = adoptGRef(gst_caps_copy(gst_sample_get_caps(m_sample.get())));
    int frameRateNumerator, frameRateDenominator;
    gst_util_double_to_fraction(frameRate, &frameRateNumerator, &frameRateDenominator);
    gst_caps_set_simple(caps.get(), "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr);

    auto buffer = gst_sample_get_buffer(m_sample.get());
    GST_BUFFER_DURATION(buffer) = toGstClockTime(1_s / frameRate);

    m_sample = adoptGRef(gst_sample_make_writable(m_sample.leakRef()));
    gst_sample_set_caps(m_sample.get(), caps.get());
}

void VideoFrameGStreamer::setMaxFrameRate(double maxFrameRate)
{
    GRefPtr caps = adoptGRef(gst_caps_copy(gst_sample_get_caps(m_sample.get())));
    int frameRateNumerator, frameRateDenominator;
    gst_util_double_to_fraction(maxFrameRate, &frameRateNumerator, &frameRateDenominator);
    gst_caps_set_simple(caps.get(), "framerate", GST_TYPE_FRACTION, 0, 1, "max-framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr);
    m_sample = adoptGRef(gst_sample_make_writable(m_sample.leakRef()));
    gst_sample_set_caps(m_sample.get(), caps.get());
}

void VideoFrameGStreamer::setPresentationTime(const MediaTime& presentationTime)
{
    updateTimestamp(presentationTime, VideoFrame::ShouldClone::No);
    auto buffer = gst_sample_get_buffer(m_sample.get());
    GST_BUFFER_PTS(buffer) = GST_BUFFER_DTS(buffer) = toGstClockTime(presentationTime);
}

void VideoFrameGStreamer::setMetadata(std::optional<VideoFrameTimeMetadata> metadata, VideoFrameContentHint hint, std::optional<PlatformVideoColorSpace> colorSpace)
{
    GRefPtr buffer = gst_sample_get_buffer(m_sample.get());
    RELEASE_ASSERT(buffer);
    auto modifiedBuffer = webkitGstBufferSetVideoFrameMetadata(WTF::move(buffer), metadata, rotation(), isMirrored(), hint, colorSpace);
    if (!modifiedBuffer)
        return;
    m_sample = adoptGRef(gst_sample_make_writable(m_sample.leakRef()));
    gst_sample_set_buffer(m_sample.get(), modifiedBuffer.get());
}

static void copyPlane(std::span<uint8_t>& destination, const std::span<uint8_t>& source, uint64_t sourceStride, const ComputedPlaneLayout& spanPlaneLayout)
{
    uint64_t sourceOffset = spanPlaneLayout.sourceTop * sourceStride;
    sourceOffset += spanPlaneLayout.sourceLeftBytes;
    uint64_t destinationOffset = spanPlaneLayout.destinationOffset;
    uint64_t rowBytes = spanPlaneLayout.sourceWidthBytes;
    for (size_t rowIndex = 0; rowIndex < spanPlaneLayout.sourceHeight; ++rowIndex) {
        if (sourceOffset + rowBytes > source.size()) {
            GST_ERROR("Computed sourceOffset doesn't fit in source plane");
            return;
        }
        if (destinationOffset + rowBytes > destination.size()) {
            GST_ERROR("Computed destinationOffset doesn't fit in destination plane");
            return;
        }

        memcpySpan(destination.subspan(destinationOffset, rowBytes), source.subspan(sourceOffset, rowBytes));
        sourceOffset += sourceStride;
        destinationOffset += spanPlaneLayout.destinationStride;
    }
}

static void setOpaqueAlpha(const PlanarImageConverter::DestinationPlane& plane)
{
    for (size_t y = 0; y < plane.height; ++y) {
        auto row = plane.row(y);
        for (size_t index = 3; index < row.size(); index += 4)
            row[index] = 0xff;
    }
}

void VideoFrame::copyTo(std::span<uint8_t> destination, VideoPixelFormat pixelFormat, ColorSpace destinationColorSpace, ShouldConvertColors shouldConvertColors, Vector<ComputedPlaneLayout>&& computedPlaneLayout, CompletionHandler<void(std::optional<Vector<PlaneLayout>>&&)>&& callback)
{
    ensureVideoFrameDebugCategoryInitialized();
    auto& self = downcast<VideoFrameGStreamer>(*this);

    GRefPtr<GstSample> inputSample;
    switch (self.memoryType()) {
    case VideoFrameGStreamer::MemoryType::Unsupported:
        callback({ });
        return;
    case VideoFrameGStreamer::MemoryType::System:
        inputSample = self.sample();
        break;
#if USE(GSTREAMER_GL)
    case VideoFrameGStreamer::MemoryType::GL:
#if USE(GBM)
    case VideoFrameGStreamer::MemoryType::DMABuf:
#endif
        inputSample = self.downloadSample();
        break;
#endif
    }

    if (!inputSample) {
        GST_ERROR("Input sample is missing");
        callback({ });
        return;
    }

    GstMappedFrame inputFrame(inputSample, GST_MAP_READ);
    if (!inputFrame) {
        GST_WARNING("could not map the input frame");
        ASSERT_NOT_REACHED_WITH_MESSAGE("could not map the input frame");
        callback({ });
        return;
    }

#ifndef GST_DISABLE_GST_DEBUG
    GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Copying frame data to %s pixel format", convertVideoPixelFormatToString(pixelFormat));
#endif
    if (pixelFormat == VideoPixelFormat::NV12) {
        auto spanPlaneLayoutY = computedPlaneLayout[GST_VIDEO_COMP_Y];
        auto widthY = inputFrame.componentWidth(GST_VIDEO_COMP_Y);
        PlaneLayout planeLayoutY { spanPlaneLayoutY.destinationOffset, spanPlaneLayoutY.destinationStride ? spanPlaneLayoutY.destinationStride : widthY };

        auto spanPlaneLayoutUV = computedPlaneLayout[GST_VIDEO_COMP_U];
        auto widthUV = inputFrame.componentWidth(GST_VIDEO_COMP_U);
        PlaneLayout planeLayoutUV { spanPlaneLayoutUV.destinationOffset, spanPlaneLayoutUV.destinationStride ? spanPlaneLayoutUV.destinationStride : widthUV };

        auto planeY = inputFrame.planeData(GST_VIDEO_COMP_Y);
        auto bytesPerRowY = inputFrame.componentStride(GST_VIDEO_COMP_Y);
        copyPlane(destination, planeY, bytesPerRowY, spanPlaneLayoutY);

        auto planeUV = inputFrame.planeData(GST_VIDEO_COMP_U);
        auto bytesPerRowUV = inputFrame.componentStride(GST_VIDEO_COMP_U);
        copyPlane(destination, planeUV, bytesPerRowUV, spanPlaneLayoutUV);

        Vector<PlaneLayout> planeLayouts;
        planeLayouts.append(planeLayoutY);
        planeLayouts.append(planeLayoutUV);
        callback(WTF::move(planeLayouts));
        return;
    }

    if (pixelFormat == VideoPixelFormat::I420 || pixelFormat == VideoPixelFormat::I420A) {
        auto spanPlaneLayoutY = computedPlaneLayout[GST_VIDEO_COMP_Y];
        auto widthY = inputFrame.componentWidth(GST_VIDEO_COMP_Y);
        PlaneLayout planeLayoutY { spanPlaneLayoutY.destinationOffset, spanPlaneLayoutY.destinationStride ? spanPlaneLayoutY.destinationStride : widthY };
        auto planeY = inputFrame.planeData(GST_VIDEO_COMP_Y);
        auto bytesPerRowY = inputFrame.planeStride(GST_VIDEO_COMP_Y);
        copyPlane(destination, planeY, bytesPerRowY, spanPlaneLayoutY);

        auto spanPlaneLayoutU = computedPlaneLayout[GST_VIDEO_COMP_U];
        auto widthUV = inputFrame.componentWidth(GST_VIDEO_COMP_U);
        PlaneLayout planeLayoutU { spanPlaneLayoutU.destinationOffset, spanPlaneLayoutU.destinationStride ? spanPlaneLayoutU.destinationStride : widthUV / 2 };

        auto spanPlaneLayoutV = computedPlaneLayout[GST_VIDEO_COMP_V];
        PlaneLayout planeLayoutV { spanPlaneLayoutV.destinationOffset, spanPlaneLayoutV.destinationStride ? spanPlaneLayoutV.destinationStride : widthUV / 2 };

        auto planeU = inputFrame.planeData(GST_VIDEO_COMP_U);
        auto bytesPerRowU = inputFrame.planeStride(GST_VIDEO_COMP_U);
        copyPlane(destination, planeU, bytesPerRowU, spanPlaneLayoutU);

        auto planeV = inputFrame.planeData(GST_VIDEO_COMP_V);
        auto bytesPerRowV = inputFrame.planeStride(GST_VIDEO_COMP_V);
        copyPlane(destination, planeV, bytesPerRowV, spanPlaneLayoutV);

        Vector<PlaneLayout> planeLayouts;
        planeLayouts.append(planeLayoutY);
        planeLayouts.append(planeLayoutU);
        planeLayouts.append(planeLayoutV);

        if (pixelFormat == VideoPixelFormat::I420A) {
            auto spanPlaneLayoutA = computedPlaneLayout[GST_VIDEO_COMP_A];
            auto widthA = inputFrame.componentWidth(GST_VIDEO_COMP_A);
            PlaneLayout planeLayoutA { spanPlaneLayoutA.destinationOffset, spanPlaneLayoutA.destinationStride ? spanPlaneLayoutA.destinationStride : widthA };
            auto planeA = inputFrame.planeData(GST_VIDEO_COMP_A);
            auto bytesPerRowA = inputFrame.planeStride(GST_VIDEO_COMP_A);
            copyPlane(destination, planeA, bytesPerRowA, spanPlaneLayoutA);
            planeLayouts.append(planeLayoutA);
        }

        callback(WTF::move(planeLayouts));
        return;
    }

    if (auto layout = planarYUVFormatLayout(pixelFormat)) {
        // The frame's planes must already be in the requested format: only RGB destinations are converted.
        auto frameFormat = static_cast<GstVideoFormat>(inputFrame.format());
        if (convertVideoFramePixelFormat(frameFormat, !layout->hasAlpha) != pixelFormat || computedPlaneLayout.size() != (layout->hasAlpha ? 4u : 3u)) {
            GST_WARNING("Cannot copy a %s frame to %s", gst_video_format_to_string(frameFormat), convertVideoPixelFormatToString(pixelFormat));
            callback({ });
            return;
        }

        auto sampleFormat = layout->format;
        size_t sampleSize = sampleFormat.sampleSize();
        Vector<PlaneLayout> planeLayouts;
        for (unsigned plane = 0; plane < computedPlaneLayout.size(); ++plane) {
            auto& planeLayout = computedPlaneLayout[plane];
            auto framePlane = PlanarImageConverter::makePlane(std::span<const uint8_t> { inputFrame.planeData(plane) }, 0, inputFrame.planeStride(plane), inputFrame.componentWidth(plane), inputFrame.planeHeight(plane), sampleFormat);
            size_t width = planeLayout.sourceWidthBytes / sampleSize;
            std::optional<PlanarImageConverter::SourcePlane> sourcePlane;
            if (framePlane && !(planeLayout.sourceLeftBytes % sampleSize) && !(planeLayout.sourceWidthBytes % sampleSize))
                sourcePlane = PlanarImageConverter::subplane(*framePlane, planeLayout.sourceLeftBytes / sampleSize, planeLayout.sourceTop, width, planeLayout.sourceHeight);
            auto destinationPlane = PlanarImageConverter::makePlane(destination, planeLayout.destinationOffset, planeLayout.destinationStride, width, planeLayout.sourceHeight, sampleFormat);
            if (!sourcePlane || !destinationPlane || !PlanarImageConverter::copyPlane(*sourcePlane, *destinationPlane)) {
                GST_WARNING("%s plane %u doesn't fit in the frame or destination", convertVideoPixelFormatToString(pixelFormat), plane);
                callback({ });
                return;
            }
            planeLayouts.append({ planeLayout.destinationOffset, planeLayout.destinationStride });
        }
        callback(WTF::move(planeLayouts));
        return;
    }

    if (isRGBVideoPixelFormat(pixelFormat) && computedPlaneLayout.size() == 1) {
        bool isRGBADestination = pixelFormat == VideoPixelFormat::RGBA || pixelFormat == VideoPixelFormat::RGBX;
        auto rgbFormat = isRGBADestination ? GST_VIDEO_FORMAT_RGBA : GST_VIDEO_FORMAT_BGRA;
        auto paddedFormat = isRGBADestination ? GST_VIDEO_FORMAT_RGBx : GST_VIDEO_FORMAT_BGRx;
        auto frameFormat = static_cast<GstVideoFormat>(inputFrame.format());
        bool isOpaque = !pixelFormatHasAlpha(pixelFormat) || self.shouldIgnoreAlpha() || !GST_VIDEO_INFO_HAS_ALPHA(inputFrame.info());
        std::optional<GstMappedFrame> convertedFrame;
        if (frameFormat != rgbFormat && frameFormat != paddedFormat) {
            auto convertedSample = self.convert(rgbFormat, IntSize { inputFrame.width(), inputFrame.height() });
            if (!convertedSample) {
                GST_WARNING("Could not convert the frame to %s", gst_video_format_to_string(rgbFormat));
                callback({ });
                return;
            }
            convertedFrame.emplace(convertedSample, GST_MAP_READ);
            if (!*convertedFrame) {
                GST_WARNING("Could not map the converted frame");
                callback({ });
                return;
            }
        }
        auto& rgbFrame = convertedFrame ? *convertedFrame : inputFrame;

        auto& planeLayout = computedPlaneLayout[0];
        size_t width = planeLayout.sourceWidthBytes / 4;
        auto framePlane = PlanarImageConverter::makePlane(std::span<const uint8_t> { rgbFrame.planeData(0) }, 0, rgbFrame.planeStride(0), rgbFrame.width(), rgbFrame.height(), PlanarImageConverter::eightBit, 4);
        std::optional<PlanarImageConverter::SourcePlane> sourcePlane;
        if (framePlane)
            sourcePlane = PlanarImageConverter::subplane(*framePlane, planeLayout.sourceLeftBytes / 4, planeLayout.sourceTop, width, planeLayout.sourceHeight);
        auto destinationPlane = PlanarImageConverter::makePlane(destination, planeLayout.destinationOffset, planeLayout.destinationStride, width, planeLayout.sourceHeight, PlanarImageConverter::eightBit, 4);
        if (!sourcePlane || !destinationPlane) {
            GST_WARNING("The plane doesn't fit in the frame or destination");
            callback({ });
            return;
        }

        auto outputColorSpace = ColorSpace::SRGB();
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
        // FIXME: Convert frames with wide gamut primaries too.
        // FIXME: Decide whether to support linear variants when https://github.com/w3c/webcodecs/issues/973 is fixed.
        auto primaries = colorSpace().primaries;
        bool hasWideGamut = primaries == PlatformVideoColorPrimaries::Smpte432 || primaries == PlatformVideoColorPrimaries::Bt2020;
        if (shouldConvertColors == ShouldConvertColors::Yes && destinationColorSpace == ColorSpace::DisplayP3() && !hasWideGamut)
            outputColorSpace = ColorSpace::DisplayP3();
#else
        UNUSED_PARAM(destinationColorSpace);
        UNUSED_PARAM(shouldConvertColors);
#endif
        auto rgbPixelFormat = isRGBADestination ? PixelFormat::RGBA8 : PixelFormat::BGRA8;
        PixelBufferFormat sourceFormat { AlphaPremultiplication::Unpremultiplied, rgbPixelFormat, ColorSpace::SRGB() };
        PixelBufferFormat destinationFormat { AlphaPremultiplication::Unpremultiplied, rgbPixelFormat, outputColorSpace };
        // Skia only converts rows whose stride is a multiple of the pixel size, so convert them one by one.
        for (size_t y = 0; y < destinationPlane->height; ++y) {
            auto sourceRow = sourcePlane->row(y);
            auto destinationRow = destinationPlane->row(y);
            convertImagePixels({ sourceFormat, static_cast<unsigned>(sourceRow.size()), sourceRow }, { destinationFormat, static_cast<unsigned>(destinationRow.size()), destinationRow }, IntSize(width, 1));
        }
        if (isOpaque)
            setOpaqueAlpha(*destinationPlane);

        Vector<PlaneLayout> planeLayouts;
        planeLayouts.append({ planeLayout.destinationOffset, planeLayout.destinationStride });
        callback(WTF::move(planeLayouts));
        return;
    }

    callback({ });
}

RefPtr<NativeImage> VideoFrame::copyNativeImage() const
{
    ensureVideoFrameDebugCategoryInitialized();
    GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Copying native image");
    auto& gstFrame = downcast<VideoFrameGStreamer>(*this);
    auto image = convertSampleToImage(gstFrame.sample(), gstFrame.info(), gstFrame.shouldIgnoreAlpha());
    if (!image)
        return nullptr;
    return NativeImage::create(image->image());
}

bool VideoFrame::is10bits() const
{
    auto& gstFrame = downcast<VideoFrameGStreamer>(*this);
    return GST_VIDEO_FORMAT_INFO_DEPTH(gstFrame.info().finfo, 0) == 10;
}

GRefPtr<GstSample> VideoFrameGStreamer::resizedSample(const IntSize& destinationSize)
{
    return convert(static_cast<GstVideoFormat>(pixelFormat()), destinationSize);
}

GRefPtr<GstSample> VideoFrameGStreamer::convert(GstVideoFormat format, const IntSize& destinationSize, std::optional<PlatformVideoColorSpace> colorSpace)
{
    auto* caps = gst_sample_get_caps(m_sample.get());
    const auto* structure = gst_caps_get_structure(caps, 0);
    int frameRateNumerator, frameRateDenominator;
    if (!gst_structure_get_fraction(structure, "framerate", &frameRateNumerator, &frameRateDenominator)) {
        frameRateNumerator = 1;
        frameRateDenominator = 1;
    }

    auto width = destinationSize.width();
    auto height = destinationSize.height();
    auto formatName = UTF8CStringView::unsafeFromUTF8(gst_video_format_to_string(format));
    GRefPtr outputCaps = adoptGRef(gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, formatName.utf8(), "width", G_TYPE_INT, width, "height", G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, frameRateNumerator, frameRateDenominator, nullptr));

    if (colorSpace) {
        auto gstColorimetry = colorimetryFromColorSpace(*colorSpace);
        auto colorimetry = GMallocString::unsafeAdoptFromUTF8(gst_video_colorimetry_to_string(&gstColorimetry));
        if (!colorimetry.isEmpty())
            gst_caps_set_simple(outputCaps.get(), "colorimetry", G_TYPE_STRING, colorimetry.utf8(), nullptr);
    }

    if (gst_caps_is_equal(caps, outputCaps.get()))
        return m_sample;
    return GStreamerVideoFrameConverter::singleton().convert(m_sample, outputCaps);
}

GRefPtr<GstSample> VideoFrameGStreamer::downloadSample(std::optional<GstVideoFormat> destinationFormat)
{
    return convert(destinationFormat.value_or(static_cast<GstVideoFormat>(pixelFormat())), presentationSize());
}

RefPtr<VideoFrameGStreamer> VideoFrameGStreamer::resizeTo(const IntSize& destinationSize)
{
    CreateOptions options { IntSize(destinationSize) };
    options.presentationTime = presentationTime();
    options.rotation = rotation();
    options.isMirrored = isMirrored();
    auto colorSpace = this->colorSpace();
    Ref resizedFrame = VideoFrameGStreamer::create(resizedSample(destinationSize), options, WTF::move(colorSpace));
    resizedFrame->setShouldIgnoreAlpha(m_shouldIgnoreAlpha);
    return resizedFrame;
}

RefPtr<ImageGStreamer> VideoFrameGStreamer::convertToImage()
{
    ensureVideoFrameDebugCategoryInitialized();
    GST_CAT_DEBUG(GST_CAT_PERFORMANCE, "Converting sample to image");
    return convertSampleToImage(m_sample, m_info.info, m_shouldIgnoreAlpha);
}

Ref<VideoFrame> VideoFrameGStreamer::clone()
{
    CreateOptions options;
    options.info = m_info;
    options.presentationTime = presentationTime();
    options.rotation = rotation();
    Ref clonedFrame = createWrappedSample(m_sample, options);
    clonedFrame->setShouldIgnoreAlpha(m_shouldIgnoreAlpha);
    return clonedFrame;
}

void VideoFrameGStreamer::setMemoryTypeFromCaps()
{
    auto features = gst_caps_get_features(gst_sample_get_caps(m_sample.get()), 0);
    if (!features) {
        m_memoryType = MemoryType::System;
        return;
    }

#if USE(GSTREAMER_GL)
#if USE(GBM)
    if (gst_caps_features_contains(features, GST_CAPS_FEATURE_MEMORY_DMABUF)) {
        m_memoryType = MemoryType::DMABuf;
        return;
    }
#endif // USE(GBM)
    if (gst_caps_features_contains(features, GST_CAPS_FEATURE_MEMORY_GL_MEMORY)) {
        m_memoryType = MemoryType::GL;
        return;
    }
#else
    m_memoryType = MemoryType::Unsupported;
    return;
#endif // USE(GSTREAMER_GL)
    m_memoryType = MemoryType::System;
}

#if USE(GBM)
#if GST_CHECK_VERSION(1, 24, 0)
RefPtr<DMABufBuffer> VideoFrameGStreamer::getDMABuf()
{
    if (m_memoryType != MemoryType::DMABuf)
        return nullptr;

    auto buffer = gst_sample_get_buffer(m_sample.get());

    static GQuark dmabufQuark = g_quark_from_static_string("wk-dmabuf-buffer");
    auto memory = GST_MINI_OBJECT_CAST(gst_buffer_peek_memory(buffer, 0));
    RefPtr cachedDmaBuf = static_cast<DMABufBuffer*>(gst_mini_object_get_qdata(memory, dmabufQuark));
    if (cachedDmaBuf)
        return cachedDmaBuf;

    const auto* videoMeta = gst_buffer_get_video_meta(buffer);
    if (!videoMeta) [[unlikely]] {
        GST_WARNING("Unable to retrieve DMABuf information due to missing video meta");
        return nullptr;
    }

    Vector<UnixFileDescriptor> fds;
    Vector<uint32_t> offsets;
    Vector<uint32_t> strides;
    for (unsigned i = 0; i < videoMeta->n_planes; ++i) {
        WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN; // GLib port
        guint index, length;
        gsize skip;
        if (!gst_buffer_find_memory(buffer, videoMeta->offset[i], 1, &index, &length, &skip)) {
            GST_WARNING("Unable to retrieve DMABuf information due to incorrect video meta");
            return nullptr;
        }

        auto* planeMemory = gst_buffer_peek_memory(buffer, index);
        fds.append(UnixFileDescriptor { gst_dmabuf_memory_get_fd(planeMemory), UnixFileDescriptor::Duplicate });
        offsets.append(planeMemory->offset + skip);
        strides.append(videoMeta->stride[i]);
        WTF_ALLOW_UNSAFE_BUFFER_USAGE_END;
    }

    const auto& videoInfo = info();
    IntSize size(GST_VIDEO_INFO_WIDTH(&videoInfo), GST_VIDEO_INFO_HEIGHT(&videoInfo));
    auto dmabufFormat = this->dmaBufFormat();
    uint64_t modifier = dmabufFormat ? dmabufFormat->second : DRM_FORMAT_MOD_INVALID;
    uint32_t fourcc = 0;
    if (dmabufFormat)
        fourcc = dmabufFormat->first;
    else if (auto fourccFromFormat = videoFormatToDRMFourcc(GST_VIDEO_INFO_FORMAT(&videoInfo)))
        fourcc = *fourccFromFormat;
    ASSERT(fourcc);

    Ref dmabuf = DMABufBuffer::create({ size, fourcc, WTF::move(fds), WTF::move(offsets), WTF::move(strides), modifier });

    DMABufBuffer::ColorSpace colorSpace = DMABufBuffer::ColorSpace::Bt601;
    DMABufBuffer::TransferFunction transferFunction = DMABufBuffer::TransferFunction::Bt709;
    if (gst_video_colorimetry_matches(&GST_VIDEO_INFO_COLORIMETRY(&videoInfo), GST_VIDEO_COLORIMETRY_BT709))
        colorSpace = DMABufBuffer::ColorSpace::Bt709;
    else if (gst_video_colorimetry_matches(&GST_VIDEO_INFO_COLORIMETRY(&videoInfo), GST_VIDEO_COLORIMETRY_BT2020))
        colorSpace = DMABufBuffer::ColorSpace::Bt2020;
    else if (gst_video_colorimetry_matches(&GST_VIDEO_INFO_COLORIMETRY(&videoInfo), GST_VIDEO_COLORIMETRY_BT2100_PQ)) {
        colorSpace = DMABufBuffer::ColorSpace::Bt2020;
        transferFunction = DMABufBuffer::TransferFunction::Pq;
    } else if (gst_video_colorimetry_matches(&GST_VIDEO_INFO_COLORIMETRY(&videoInfo), GST_VIDEO_COLORIMETRY_SMPTE240M))
        colorSpace = DMABufBuffer::ColorSpace::Smpte240M;
    dmabuf->setColorSpace(colorSpace);
    dmabuf->setTransferFunction(transferFunction);

    dmabuf->ref();
    gst_mini_object_set_qdata(memory, dmabufQuark, dmabuf.ptr(), [](gpointer data) {
        static_cast<DMABufBuffer*>(data)->deref();
    });

    return dmabuf;
}
#endif

Ref<DMABufBuffer> VideoFrameGStreamer::dmabufForQualcommDecoder(const IntSize& size) const
{
    // The buffers produced by the Qualcomm decoder contain a single GstMemory which stores the
    // GBM FD pointing to the decoded frame. The frame format is YUV (NV12). As this is stored
    // in a single memory the existing DMABuf/YUV layer buffers cannot be used for rendering. So
    // we rely on the EXT_YUV_target OpenGL ES extension to convert it to a RGB texture for
    // rendering.
    auto* buffer = gst_sample_get_buffer(m_sample.get());
    auto* memory = gst_buffer_peek_memory(buffer, 0);
    ASSERT(gst_is_fd_memory(memory));

    int fd = gst_fd_memory_get_fd(memory);

    Vector<UnixFileDescriptor> fds;
    fds.append(UnixFileDescriptor(fd, UnixFileDescriptor::Borrow));
    fds.append(UnixFileDescriptor(fd, UnixFileDescriptor::Borrow));
    Vector<uint32_t> offsets;
    offsets.append(0);
    Vector<uint32_t> strides;

    // Use stride and plane offsets from GstVideoMeta if available. The Qualcomm decoder
    // populates these from the C2HandleGBM with the exact values for the allocated GBM buffer,
    // including the correct UV plane offset (which accounts for slice height alignment).
    // Providing explicit plane 1 attributes avoids the EGL driver needing to consult the
    // GBM metadata buffer (meta_buffer_fd) to locate the UV plane, which it cannot access
    // when importing via EGL_LINUX_DMA_BUF_EXT, causing intermittent green frames.
    if (const auto* videoMeta = gst_buffer_get_video_meta(buffer); videoMeta && videoMeta->n_planes >= 2) {
        WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN; // GLib port
        strides.append(videoMeta->stride[0]);
        offsets.append(videoMeta->offset[1]);
        strides.append(videoMeta->stride[1]);
        WTF_ALLOW_UNSAFE_BUFFER_USAGE_END; // GLib port
    } else {
        uint32_t stride = WTF::roundUpToMultipleOf(128, size.width());
        strides.append(stride);
        offsets.append(stride * size.height());
        strides.append(stride);
    }

    auto dmabufFormat = this->dmaBufFormat();
    RELEASE_ASSERT(dmabufFormat);

    // Specify DRM_FORMAT_MOD_LINEAR to tell the driver the buffer uses a linear layout.
    // Without this, the Qualcomm Adreno driver tries to query the GBM metadata buffer
    // to determine the buffer format (linear vs UBWC/compressed), which fails because
    // meta_buffer_fd is unavailable through the standard DMA-BUF import path.
    uint64_t modifier = DRM_FORMAT_MOD_LINEAR;
    uint32_t fourcc = dmabufFormat->first;

    Ref dmabuf = DMABufBuffer::create({ size, fourcc, WTF::move(fds), WTF::move(offsets), WTF::move(strides), modifier });

    // The driver converts YUV to RGB while sampling, so it needs the frame colorimetry.
    const auto& videoInfo = info();
    const auto& colorimetry = GST_VIDEO_INFO_COLORIMETRY(&videoInfo);
    std::optional<DMABufBuffer::ColorSpace> colorSpace = DMABufBuffer::ColorSpace::Bt601;
    if (gst_video_colorimetry_matches(&colorimetry, GST_VIDEO_COLORIMETRY_BT709))
        colorSpace = DMABufBuffer::ColorSpace::Bt709;
    else if (gst_video_colorimetry_matches(&colorimetry, GST_VIDEO_COLORIMETRY_BT2020) || gst_video_colorimetry_matches(&colorimetry, GST_VIDEO_COLORIMETRY_BT2100_PQ))
        colorSpace = DMABufBuffer::ColorSpace::Bt2020;
    else if (gst_video_colorimetry_matches(&colorimetry, GST_VIDEO_COLORIMETRY_SMPTE240M))
        colorSpace = std::nullopt;

    if (colorSpace) {
        dmabuf->setColorSpace(*colorSpace);

        auto sampleRange = colorimetry.range == GST_VIDEO_COLOR_RANGE_0_255 ? DMABufBuffer::SampleRange::Full : DMABufBuffer::SampleRange::Narrow;
        dmabuf->setSampleRange(sampleRange);
    }

    return dmabuf;
}
#endif

VideoFrameContentHint VideoFrameGStreamer::contentHint() const
{
    auto buffer = gst_sample_get_buffer(m_sample.get());
    return webkitGstBufferGetContentHint(buffer);
}

PlatformVideoColorSpace VideoFrameGStreamer::nativeColorSpace() const
{
    return webkitGstBufferGetNativeColorSpace(gst_sample_get_buffer(m_sample.get()));
}

bool VideoFrameGStreamer::isEncoded() const
{
    GstCaps* caps = gst_sample_get_caps(m_sample.get());
    if (!caps)
        return false;

    const GstStructure* structure = gst_caps_get_structure(caps, 0);
    if (!structure)
        return false;

    return gstStructureGetName(structure) != "video/x-raw"_s;
}

bool VideoFrameGStreamer::hasSameEncodedFormat(const VideoFrame& other) const
{
    if (!other.isGStreamer())
        return false;

    GstCaps* thisCaps = gst_sample_get_caps(m_sample.get());
    GstCaps* otherCaps = gst_sample_get_caps(static_cast<const VideoFrameGStreamer&>(other).m_sample.get());

    if (!thisCaps && !otherCaps)
        return true;

    if (!thisCaps || !otherCaps)
        return false;

    ASSERT(thisCaps && otherCaps);

    return gst_caps_is_equal(thisCaps, otherCaps);
}

#undef GST_CAT_DEFAULT

} // namespace WebCore

#endif // ENABLE(VIDEO) && USE(GSTREAMER)
