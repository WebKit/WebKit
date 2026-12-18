/* GStreamer decryptor decoder wrapper
 *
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
 * You should have received a copy of the GNU Library General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin St, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "WebKitDecryptorDecoder.h"

#if ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER) && USE(GSTREAMER) && THUNDER_HAS_OCDM_SET_DECRYPTED_FORMAT

#include "GStreamerCommon.h"
#include <gst/base/gstbasetransform.h>
#include <wtf/glib/WTFGType.h>

GST_DEBUG_CATEGORY_STATIC(webkit_decryptor_decoder_debug_category);
#define GST_CAT_DEFAULT webkit_decryptor_decoder_debug_category

struct WebKitDecryptorDecoderPrivate {
    GRefPtr<GstElement> decryptor;
    GRefPtr<GstElement> decodebin;
    GRefPtr<GstPad> ghostSrcPad;
};

WEBKIT_DEFINE_TYPE(WebKitDecryptorDecoder, webkit_decryptor_decoder, GST_TYPE_BIN)

static GstStaticPadTemplate sinkTemplate = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS("application/x-cenc; application/x-webm-enc"));
static GstStaticPadTemplate srcTemplate = GST_STATIC_PAD_TEMPLATE("src", GST_PAD_SRC, GST_PAD_ALWAYS, GST_STATIC_CAPS_ANY);

static bool isCapsRepresentingRawFormat(const GstCaps* caps)
{
    if (gst_caps_is_any(caps) || gst_caps_is_empty(caps))
        return false;

    auto structure = gst_caps_get_structure(caps, 0);
    if (gst_structure_has_name(structure, "video/x-raw"))
        return true;

    if (gst_structure_has_name(structure, "audio/x-raw"))
        return true;

    return false;
}

static void exposePad(WebKitDecryptorDecoder* self, const GRefPtr<GstPad>& pad)
{
    GRefPtr currentTarget = adoptGRef(gst_ghost_pad_get_target(GST_GHOST_PAD_CAST(self->priv->ghostSrcPad.get())));
    if (currentTarget == pad)
        return;

    GRefPtr caps = adoptGRef(gst_pad_get_current_caps(pad.get()));
    GST_DEBUG_OBJECT(self, "Ghosting pad %" GST_PTR_FORMAT " (caps %" GST_PTR_FORMAT ")", pad.get(), caps.get());
    if (!gst_ghost_pad_set_target(GST_GHOST_PAD_CAST(self->priv->ghostSrcPad.get()), pad.get())) {
        GST_ERROR_OBJECT(self, "Failed to set ghost pad target to %" GST_PTR_FORMAT, pad.get());
        return;
    }

    if (!gst_pad_is_active(self->priv->ghostSrcPad.get()))
        gst_pad_set_active(self->priv->ghostSrcPad.get(), TRUE);
}

static void setupDecodebin(WebKitDecryptorDecoder* self, [[maybe_unused]] const ASCIILiteral logMessage)
{
    self->priv->decodebin = WebCore::makeGStreamerElement("decodebin3"_s);
    GST_DEBUG_OBJECT(self, "%s", logMessage.characters());

    g_signal_connect(self->priv->decodebin.get(), "element-added", G_CALLBACK(+[](GstBin*, GstElement* element, gpointer) {
        auto name = GMallocString::unsafeAdoptFromUTF8(gst_element_get_name(element));
        if (!startsWith(name.span(), "parsebin"_s))
            return;
        g_signal_connect(element, "autoplug-select", G_CALLBACK(+[](GstElement*, GstPad*, GstCaps*, GstElementFactory* factory, gpointer) {
            static auto tryAutoPlug = *WebCore::gstGetAutoplugSelectResult("try"_s);
            static auto skipAutoPlug = *WebCore::gstGetAutoplugSelectResult("skip"_s);
            auto factoryName = StringView::fromLatin1(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE_CAST(factory)));
            if (factoryName == "webkitthunderparser"_s)
                return skipAutoPlug;
            if (factoryName == "webkitdecryptordecoder"_s)
                return skipAutoPlug;
            return tryAutoPlug;
        }), nullptr);
    }), nullptr);

    g_signal_connect(self->priv->decodebin.get(), "pad-added", G_CALLBACK(+[](GstElement*, GstPad* srcPad, WebKitDecryptorDecoder* self) {
        exposePad(self, GRefPtr(srcPad));
    }), self);
    gst_bin_add(GST_BIN_CAST(self), self->priv->decodebin.get());
    gst_element_link_pads_full(self->priv->decryptor.get(), "src", self->priv->decodebin.get(), "sink", GST_PAD_LINK_CHECK_NOTHING);
    gst_element_sync_state_with_parent(self->priv->decodebin.get());
}

static void webkitDecryptorDecoderConstructed(GObject* object)
{
    G_OBJECT_CLASS(webkit_decryptor_decoder_parent_class)->constructed(object);

    auto self = WEBKIT_DECRYPTOR_DECODER(object);
    self->priv->decryptor = WebCore::makeGStreamerElement("webkitthunder"_s);
    gst_bin_add(GST_BIN_CAST(self), self->priv->decryptor.get());

    GRefPtr decryptorSinkPad = adoptGRef(gst_element_get_static_pad(self->priv->decryptor.get(), "sink"));
    auto* sinkPad = WebCore::webkitGstGhostPadFromStaticTemplate(&sinkTemplate, "sink"_s, decryptorSinkPad.get());
    gst_pad_set_active(sinkPad, TRUE);
    gst_element_add_pad(GST_ELEMENT_CAST(self), sinkPad);

    self->priv->ghostSrcPad = gst_ghost_pad_new_no_target_from_template("src", gst_static_pad_template_get(&srcTemplate));
    gst_element_add_pad(GST_ELEMENT_CAST(self), self->priv->ghostSrcPad.get());

    gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_QUERY_DOWNSTREAM, [](GstPad*, GstPadProbeInfo* info, gpointer userData) -> GstPadProbeReturn {
        auto query = gst_pad_probe_info_get_query(info);
        if (GST_QUERY_TYPE(query) != GST_QUERY_ACCEPT_CAPS)
            return GST_PAD_PROBE_OK;

        GstCaps* caps;
        gst_query_parse_accept_caps(query, &caps);
        if (gst_caps_is_empty(caps))
            return GST_PAD_PROBE_OK;

        auto structure = gst_caps_get_structure(caps, 0);
        auto self = WEBKIT_DECRYPTOR_DECODER(userData);
        bool shouldSetPassthrough = !gst_structure_has_name(structure, "application/x-cenc") && !gst_structure_has_name(structure, "application/x-webm-enc");
        gst_base_transform_set_passthrough(GST_BASE_TRANSFORM_CAST(self->priv->decryptor.get()), shouldSetPassthrough);
        gst_query_set_accept_caps_result(query, TRUE);
        return GST_PAD_PROBE_OK;
    }, self, nullptr);

    gst_pad_add_probe(sinkPad, GST_PAD_PROBE_TYPE_BLOCK_DOWNSTREAM, [](GstPad*, GstPadProbeInfo* info, gpointer userData) {
        auto* self = WEBKIT_DECRYPTOR_DECODER(userData);

        if (!GST_IS_BUFFER(info->data))
            return GST_PAD_PROBE_PASS;

        auto* buffer = gst_pad_probe_info_get_buffer(info);
        auto* protectionMeta = reinterpret_cast<GstProtectionMeta*>(gst_buffer_get_protection_meta(buffer));
        if (protectionMeta) {
            GRefPtr decryptorSrcPad = adoptGRef(gst_element_get_static_pad(self->priv->decryptor.get(), "src"));
            GRefPtr srcCaps = gst_pad_query_caps(decryptorSrcPad.get(), nullptr);
            if (!isCapsRepresentingRawFormat(srcCaps.get())) {
                if (!self->priv->decodebin)
                    setupDecodebin(self, "Protected buffers processing requires decodebin3"_s);
                return GST_PAD_PROBE_PASS;
            }
            if (self->priv->decodebin) {
                GST_DEBUG_OBJECT(self, "Switched to protected buffers and decryptor can handle decoding as well, decoding with decryptor");
                gst_element_set_locked_state(self->priv->decodebin.get(), true);
                gst_element_set_state(self->priv->decodebin.get(), GST_STATE_NULL);

                GRefPtr decodebinSinkPad = adoptGRef(gst_element_get_static_pad(self->priv->decodebin.get(), "sink"));
                gst_pad_unlink(decryptorSrcPad.get(), decodebinSinkPad.get());
                gst_bin_remove(GST_BIN_CAST(self), self->priv->decodebin.get());
                self->priv->decodebin.clear();
            }
            exposePad(self, decryptorSrcPad);
            return GST_PAD_PROBE_PASS;
        }

        if (self->priv->decodebin)
            return GST_PAD_PROBE_PASS;

        setupDecodebin(self, "Switched to un-protected buffers, decoding with decodebin3"_s);
        return GST_PAD_PROBE_PASS;
    }, self, nullptr);
}

static void webkit_decryptor_decoder_class_init(WebKitDecryptorDecoderClass* klass)
{
    GST_DEBUG_CATEGORY_INIT(webkit_decryptor_decoder_debug_category, "webkitdecryptordec", 0, "WebKit decryptor decoder bin");

    auto* objectClass = G_OBJECT_CLASS(klass);
    objectClass->constructed = webkitDecryptorDecoderConstructed;

    auto* elementClass = GST_ELEMENT_CLASS(klass);
    gst_element_class_add_pad_template(elementClass, gst_static_pad_template_get(&sinkTemplate));
    gst_element_class_add_pad_template(elementClass, gst_static_pad_template_get(&srcTemplate));
    gst_element_class_set_static_metadata(elementClass, "Bin handling decryption/decoding and dynamic switching between encrypted and un-encrypted streams",
        "Decryptor/Decoder", "Decrypts and optionally decode encrypted media", "Philippe Normand <philn@igalia.com>");
}

#undef GST_CAT_DEFAULT

#endif // ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER) && USE(GSTREAMER) && THUNDER_HAS_OCDM_SET_DECRYPTED_FORMAT
