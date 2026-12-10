/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "BifurcatedGraphicsContext.h"
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

class ImageBuffer;

namespace DisplayList {
class DisplayList;
class RecorderImpl;
}

// Draws to a canvas buffer and records the drawing, so that printing can use the recording instead of the bitmap.
class CanvasPrintRecorder final : public BifurcatedGraphicsContext {
    WTF_MAKE_TZONE_ALLOCATED(CanvasPrintRecorder);
public:
    // Create only when the canvas is clear, so that the recording describes all of it.
    static std::unique_ptr<CanvasPrintRecorder> create(ImageBuffer&);
    ~CanvasPrintRecorder();

    void didRestore();

    bool drawRecording(GraphicsContext&, const FloatRect& destination);

private:
    CanvasPrintRecorder(ImageBuffer&, Ref<DisplayList::RecorderImpl>&&);

    void synchronizeWithBufferContext();

    RefPtr<ImageBuffer> createImageBuffer(const FloatSize&, float resolutionScale, const ColorSpace&, std::optional<RenderingMode>, std::optional<RenderingMethod>, ImageBufferFormat) const final;
    RefPtr<ImageBuffer> createAlignedImageBuffer(const FloatSize&, const ColorSpace&, std::optional<RenderingMethod>) const final;
    RefPtr<ImageBuffer> createAlignedImageBuffer(const FloatRect&, const ColorSpace&, std::optional<RenderingMethod>) const final;

    void drawImageBuffer(ImageBuffer&, const FloatRect& destination, const FloatRect& source, RasterDrawingOptions) final;
    void drawFilteredImageBuffer(ImageBuffer* sourceImage, const FloatRect& sourceImageRect, Filter&, FilterResults&) final;

    const Ref<ImageBuffer> m_buffer;
    const Ref<DisplayList::RecorderImpl> m_recorder;
    Vector<Ref<const DisplayList::DisplayList>> m_displayLists;
    unsigned m_unrecordedSaveCount { 0 };
};

} // namespace WebCore
