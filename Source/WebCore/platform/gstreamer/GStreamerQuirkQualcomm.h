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

#pragma once

#if USE(GSTREAMER)

#include "GStreamerCommon.h"
#include "GStreamerQuirks.h"

namespace WebCore {

class GStreamerQuirkQualcomm final : public GStreamerQuirk {
public:
    GStreamerQuirkQualcomm();
    bool isPlatformSupported() const final;
    void configureElement(GstElement*, const OptionSet<ElementRuntimeCharacteristics>&) final;
    const ASCIILiteral identifier() const final { return "Qualcomm"_s; }
    [[nodiscard]] GRefPtr<GstCaps> videoSinkGLCapsFormat() const final { return m_glCaps; }
    bool isVideoCapsGLCompatible(const GRefPtr<GstCaps>&) const final;

    std::optional<bool> isHardwareAccelerated(GstElementFactory*) final;
    unsigned getAdditionalPlaybinFlags() const final { return getGstPlayFlag("text") | getGstPlayFlag("native-video"); }

    std::optional<GstState> eosMediaPlayerState() const final { return GST_STATE_READY; }

private:
    mutable GRefPtr<GstCaps> m_glCaps;
};

} // namespace WebCore

#endif // USE(GSTREAMER)
