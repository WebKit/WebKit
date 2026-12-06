/*
 * Copyright (C) 2006 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2007 Holger Hans Peter Freyther <zecke@selfish.org>
 * Copyright (C) 2008, 2009 Dirk Schulze <krit@webkit.org>
 * Copyright (C) 2010 Torch Mobile (Beijing) Co. Ltd. All rights reserved.
 * Copyright (C) 2010 Igalia S.L.
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ImageUtilities.h"

#if USE(CAIRO)

#include "CairoUtilities.h"
#include "MIMETypeRegistry.h"
#include "NativeImage.h"
#include "RefPtrCairo.h"
#include <cairo.h>
#include <wtf/text/Base64.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(GTK)
#include <gtk/gtk.h>
#include <wtf/glib/GUniquePtr.h>
#endif

namespace WebCore {

#if !PLATFORM(GTK)
static cairo_status_t writeFunction(void* output, const unsigned char* data, unsigned length)
{
    if (!reinterpret_cast<Vector<uint8_t>*>(output)->tryAppend(std::span { data, length }))
        return CAIRO_STATUS_WRITE_ERROR;
    return CAIRO_STATUS_SUCCESS;
}

Vector<uint8_t> platformEncodeData(const NativeImage& nativeImage, StringImpl* mimeType, std::optional<double>)
{
    ASSERT_UNUSED(mimeType, equal(mimeType, "image/png"_s)); // Only PNG output is supported for now.
    auto platformImage = nativeImage.platformImage();
    if (!platformImage)
        return { };
    Vector<uint8_t> output;
    if (cairo_surface_write_to_png_stream(platformImage.get(), writeFunction, &output) != CAIRO_STATUS_SUCCESS)
        return { };
    return output;
}

#else

Vector<uint8_t> platformEncodeData(const NativeImage& image, StringImpl* mimeType, std::optional<double> quality)
{
    auto* surface = image.platformImage().get();
    if (!surface)
        return { };

    // List of supported image encoding types comes from the GdkPixbuf documentation.
    // http://developer.gnome.org/gdk-pixbuf/stable/gdk-pixbuf-File-saving.html#gdk-pixbuf-save-to-bufferv

    GUniqueOutPtr<gchar> buffer;
    gsize bufferSize;

    RefPtr<StringImpl> type = substring(mimeType, sizeof "image");
    if (!equal(type, "jpeg"_s) && !equal(type, "png"_s) && !equal(type, "tiff"_s) && !equal(type, "ico"_s) && !equal(type, "bmp"_s))
        return false;

    IntSize size = cairoSurfaceSize(surface);
    GRefPtr<GdkPixbuf> pixbuf = adoptGRef(gdk_pixbuf_get_from_surface(surface, 0, 0, size.width(), size.height()));
    if (!pixbuf)
        return false;

    GUniqueOutPtr<GError> error;
    if (equal(type, "jpeg"_s) && quality && *quality >= 0.0 && *quality <= 1.0) {
        RefPtr<StringImpl> qualityString = makeString(static_cast<int>(*quality * 100.0 + 0.5));
        gdk_pixbuf_save_to_buffer(pixbuf.get(), &buffer.outPtr(), &bufferSize, makeUTF8CString(type).legacyCStringPointer(), &error.outPtr(), "quality", makeUTF8CString(qualityString).legacyCStringPointer(), NULL);
    } else
        gdk_pixbuf_save_to_buffer(pixbuf.get(), &buffer.outPtr(), &bufferSize, makeUTF8CString(type).legacyCStringPointer(), &error.outPtr(), NULL);
    if (error)
        return { };
    return std::span { reinterpret_cast<const uint8_t*>(buffer.get()), bufferSize };
}

#endif // !PLATFORM(GTK)

} // namespace WebCore

#endif // USE(CAIRO)
