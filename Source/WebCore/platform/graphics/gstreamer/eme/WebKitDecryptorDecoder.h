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

#pragma once

#if ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER) && USE(GSTREAMER) && THUNDER_HAS_OCDM_SET_DECRYPTED_FORMAT

#include <gst/gst.h>

G_BEGIN_DECLS

#define WEBKIT_TYPE_DECRYPTOR_DECODER          (webkit_decryptor_decoder_get_type())
#define WEBKIT_DECRYPTOR_DECODER(obj)          (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_TYPE_DECRYPTOR_DECODER, WebKitDecryptorDecoder))
#define WEBKIT_DECRYPTOR_DECODER_CLASS(klass)  (G_TYPE_CHECK_CLASS_CAST((klass), WEBKIT_TYPE_DECRYPTOR_DECODER, WebKitDecryptorDecoderClass))
#define WEBKIT_IS_DECRYPTOR_DECODER(obj)       (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_TYPE_DECRYPTOR_DECODER))
#define WEBKIT_IS_DECRYPTOR_DECODER_CLASS(obj) (G_TYPE_CHECK_CLASS_TYPE((klass), WEBKIT_TYPE_DECRYPTOR_DECODER))

typedef struct _WebKitDecryptorDecoder        WebKitDecryptorDecoder;
typedef struct _WebKitDecryptorDecoderClass   WebKitDecryptorDecoderClass;
struct WebKitDecryptorDecoderPrivate;

GType webkit_decryptor_decoder_get_type(void);

struct _WebKitDecryptorDecoder {
    GstBin parent;

    WebKitDecryptorDecoderPrivate* priv;
};

struct _WebKitDecryptorDecoderClass {
    GstBinClass parentClass;
};

G_END_DECLS

#endif // ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER) && USE(GSTREAMER) && THUNDER_HAS_OCDM_SET_DECRYPTED_FORMAT
