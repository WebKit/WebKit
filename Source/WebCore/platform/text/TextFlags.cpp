/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#include "TextFlags.h"

#include <wtf/text/TextStream.h>

namespace WebCore {

WTF::TextStream& operator<<(WTF::TextStream& ts, TextRenderingMode mode)
{
    switch (mode) {
    case TextRenderingMode::Auto: ts << "auto"_s; break;
    case TextRenderingMode::OptimizeSpeed: ts << "optimize-speed"_s; break;
    case TextRenderingMode::OptimizeLegibility: ts << "optimize-legibility"_s; break;
    case TextRenderingMode::GeometricPrecision: ts << "geometric-precision"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontSmoothingMode mode)
{
    switch (mode) {
    case FontSmoothingMode::Auto: ts << "auto"_s; break;
    case FontSmoothingMode::None: ts << "none"_s; break;
    case FontSmoothingMode::Antialiased: ts << "antialiased"_s; break;
    case FontSmoothingMode::SubpixelAntialiased: ts << "subpixel-antialiased"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontOpticalSizing opticalSizing)
{
    switch (opticalSizing) {
    case FontOpticalSizing::Auto: ts << "auto"_s; break;
    case FontOpticalSizing::None: ts << "none"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, FontSynthesisLonghandValue value)
{
    switch (value) {
    case FontSynthesisLonghandValue::None: ts << "none"_s; break;
    case FontSynthesisLonghandValue::Auto: ts << "auto"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, FontSynthesisStyleLonghandValue value)
{
    switch (value) {
    case FontSynthesisStyleLonghandValue::None: ts << "none"_s; break;
    case FontSynthesisStyleLonghandValue::Auto: ts << "auto"_s; break;
    case FontSynthesisStyleLonghandValue::ObliqueOnly: ts << "oblique-only"_s; break;
    }
    return ts;
}

} // namespace WebCore
