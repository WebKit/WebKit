/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/Exception.h>
#include <optional>

namespace WebCore {

class ColorSpace;
class ScriptExecutionContext;

enum class PredefinedColorSpace : uint8_t {
    SRGB,
    SRGBLinear,
#if ENABLE(PREDEFINED_COLOR_SPACE_DISPLAY_P3)
    DisplayP3,
    DisplayP3Linear,
#endif
#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
    Rec2100HLG,
    Rec2100PQ,
    Rec2100Linear,
#endif
};

// The Rec. 2100 color spaces are supported by 2D canvases and ImageData. WebGL, WebGPU and WebCodecs do not
// support them, and reject them.
NODELETE constexpr bool isRec2100ColorSpace(PredefinedColorSpace colorSpace)
{
#if ENABLE(PREDEFINED_COLOR_SPACE_REC2100)
    return colorSpace == PredefinedColorSpace::Rec2100HLG || colorSpace == PredefinedColorSpace::Rec2100PQ || colorSpace == PredefinedColorSpace::Rec2100Linear;
#else
    UNUSED_PARAM(colorSpace);
    return false;
#endif
}

// IDL has no way to enable a single value of an enumeration by a setting, so the Rec. 2100 color spaces,
// which CanvasColorSpaceRec2100Enabled controls, are always parsed, and each place a color space comes in
// from script asks whether it is enabled.
NODELETE bool isPredefinedColorSpaceEnabled(PredefinedColorSpace, const ScriptExecutionContext&);
// What a color space which is not enabled throws, the same as one which does not exist.
Exception unsupportedPredefinedColorSpaceException();

ColorSpace toColorSpace(PredefinedColorSpace);
ColorSpace toExtendedColorSpace(PredefinedColorSpace);
enum class AllowExtendedColorSpace : bool;
ColorSpace toColorSpace(PredefinedColorSpace, AllowExtendedColorSpace);

std::optional<PredefinedColorSpace> toPredefinedColorSpace(const ColorSpace&);

}
