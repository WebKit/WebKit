/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#pragma once

#include <WebCore/ImageSizingContext.h>

namespace WebCore {

// https://html.spec.whatwg.org/multipage/canvas.html#dom-context-2d-createpattern
//
//   Specified size:      none
//   Default object size: the CSS default object size -- the spec names none
//   Algorithm:           the default sizing algorithm
//
// FIXME: The spec does not say how to size an image with no natural dimensions, and
// createPattern() currently returns null for one before it asks for a size.
// https://github.com/whatwg/html/issues/10495
//
// FIXME: This does not apply a 'srcset' density, so a 2x candidate tiles at its image pixels
// rather than its CSS pixels.
class CanvasPatternSizing final : public ImageSizingContext {
public:
    CanvasPatternSizing() = default;

    // FIXME: A pattern should honor image-orientation, but BitmapImage::nativeImage() returns the
    // frame without applying its orientation.
    bool appliesImageOrientation() const final { return false; }

private:
    ObjectSizeNegotiation::SpecifiedSize specifiedSize() const final { return ObjectSizeNegotiation::SpecifiedSize::none(); }
    FloatSize defaultObjectSize() const final { return ObjectSizeNegotiation::defaultObjectSize; }
};

} // namespace WebCore
