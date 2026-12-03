/*
 * Copyright (C) 2026 Igalia S.L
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
#include "GStreamerQuirkQualcomm.h"

#if USE(GSTREAMER)

#include "GStreamerCommon.h"

namespace WebCore {

GST_DEBUG_CATEGORY_STATIC(webkit_qualcomm_quirks_debug);
#define GST_CAT_DEFAULT webkit_qualcomm_quirks_debug

GStreamerQuirkQualcomm::GStreamerQuirkQualcomm()
{
    GST_DEBUG_CATEGORY_INIT(webkit_qualcomm_quirks_debug, "webkitquirksqualcomm", 0, "WebKit Qualcomm Quirks");
}

bool GStreamerQuirkQualcomm::isPlatformSupported() const
{
    GRefPtr factory = adoptGRef(gst_element_factory_find("qtic2vdec"));
    if (!factory)
        return false;

    // Make sure decodebin will not auto-plug any of these elements. The Qualcomm decoder already
    // has primary rank.
    static const std::array<ASCIILiteral, 8> s_disabledDecoders {
        "avdec_h264"_s,
        "avdec_h265"_s,
        "v4l2h264dec"_s,
        "v4l2h265dec"_s,
        "v4l2vp9dec"_s,
        "vp9dec"_s,
        "vp8alphadecodebin"_s,
        "vp9alphadecodebin"_s,
    };
    for (const auto& factoryName : s_disabledDecoders) {
        if (GRefPtr factory = adoptGRef(gst_element_factory_find(factoryName.characters())))
            gst_plugin_feature_set_rank(GST_PLUGIN_FEATURE_CAST(factory.get()), GST_RANK_NONE);
    }

    // Non-standard caps format of the video decoder src pad. glupload and glcolorconvert don't
    // accept this, so we need to avoid them in our GL sink.
    m_glCaps = adoptGRef(gst_caps_from_string("video/x-raw(memory:GBM), format=(string){NV12, NV12_10LE32, P010_10LE}"));

    GST_DEBUG("Qualcomm quirk configured and enabled");
    return true;
}

// Returns true if the buffer holds nothing but an H.264 Access Unit Delimiter NAL in byte-stream
// format (00 00 [00] 01 09 xx). h264parse can emit such a buffer on its own when the AUD of the
// next access unit arrives right after the slices of the previous one. It carries no picture, so
// qtic2vdec never completes the Codec2 work item queued for it. Every such buffer leaks one work
// slot until the engine is stuck at its pending-work limit and each frame waits for the 2s timeout.
static bool isAudOnlyBuffer(GstBuffer* buffer)
{
    // Start code (3 or 4 bytes) + NAL header + at most one payload byte.
    static constexpr gsize maxAudSize = 6;
    if (gst_buffer_get_size(buffer) > maxAudSize)
        return false;

    GstMappedBuffer mappedBuffer(buffer, GST_MAP_READ);
    if (!mappedBuffer)
        return false;

    auto data = mappedBuffer.span<uint8_t>();
    size_t offset = 0;
    while (offset < data.size() && !data[offset])
        offset++;

    // At least two leading zeros followed by 0x01, then the NAL header (nal_unit_type == 9) and
    // nothing else than the single AUD payload byte.
    return offset >= 2 && offset + 1 < data.size() && data[offset] == 0x01
        && (data[offset + 1] & 0x1f) == 9 && data.size() - (offset + 2) <= 1;
}

void GStreamerQuirkQualcomm::configureElement(GstElement* element, const OptionSet<ElementRuntimeCharacteristics>& characteristics)
{
    if (!characteristics.contains(WebCore::ElementRuntimeCharacteristics::IsMediaStream))
        return;

    auto* factory = gst_element_get_factory(element);
    if (!factory) [[unlikely]]
        return;

    auto factoryName = StringView::fromLatin1(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE_CAST(factory)));
    if (factoryName != "h264parse"_s)
        return;

    GRefPtr srcPad = adoptGRef(gst_element_get_static_pad(element, "src"));
    if (!srcPad) [[unlikely]]
        return;

    gst_pad_add_probe(srcPad.get(), GST_PAD_PROBE_TYPE_BUFFER, [](GstPad*, GstPadProbeInfo* info, gpointer) -> GstPadProbeReturn {
        auto* buffer = GST_PAD_PROBE_INFO_BUFFER(info);
        if (!buffer || !isAudOnlyBuffer(buffer))
            return GST_PAD_PROBE_OK;

        GST_TRACE("Dropping AUD-only buffer: %" GST_PTR_FORMAT, buffer);
        return GST_PAD_PROBE_DROP;
    }, nullptr, nullptr);
    GST_DEBUG_OBJECT(element, "Installed AUD-only buffer filter on the H.264 parser src pad");
}

bool GStreamerQuirkQualcomm::isVideoCapsGLCompatible(const GRefPtr<GstCaps>& caps) const
{
    return !gst_caps_features_contains(gst_caps_get_features(caps.get(), 0), "memory:GBM");
}

std::optional<bool> GStreamerQuirkQualcomm::isHardwareAccelerated(GstElementFactory* factory)
{
    auto view = StringView::fromLatin1(GST_OBJECT_NAME(factory));
    if (view.startsWith("qtic2vdec"_s))
        return true;

    return std::nullopt;
}

#undef GST_CAT_DEFAULT

} // namespace WebCore

#endif // USE(GSTREAMER)
