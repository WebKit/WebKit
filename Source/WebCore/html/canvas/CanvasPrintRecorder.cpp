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

#include "config.h"
#include "CanvasPrintRecorder.h"

#include "ControlFactory.h"
#include "DisplayList.h"
#include "DisplayListItem.h"
#include "DisplayListRecorderImpl.h"
#include "GraphicsContextStateSaver.h"
#include "ImageBuffer.h"
#include "NativeImage.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasPrintRecorder);

std::unique_ptr<CanvasPrintRecorder> CanvasPrintRecorder::create(ImageBuffer& buffer)
{
    auto& bufferContext = buffer.context();
    // Record in buffer context coordinates, since the canvas sets absolute transforms in them.
    Ref recorder = DisplayList::RecorderImpl::create(GraphicsContextState::initialIndeterminate(), bufferContext.clipBounds(), bufferContext.getCTM(), buffer.colorSpace());
    return std::unique_ptr<CanvasPrintRecorder>(new CanvasPrintRecorder(buffer, WTF::move(recorder)));
}

CanvasPrintRecorder::CanvasPrintRecorder(ImageBuffer& buffer, Ref<DisplayList::RecorderImpl>&& recorder)
    : BifurcatedGraphicsContext(buffer.context(), recorder.get())
    , m_buffer(buffer)
    , m_recorder(WTF::move(recorder))
    , m_unrecordedSaveCount(buffer.context().stackSize())
{
    // Mirror the states saved before the recording started, so that restoring them stays balanced.
    for (unsigned i = 0; i < m_unrecordedSaveCount; ++i) {
        GraphicsContext::save();
        m_recorder->save(GraphicsContextState::Purpose::SaveRestore);
    }
    synchronizeWithBufferContext();
}

CanvasPrintRecorder::~CanvasPrintRecorder()
{
    // Leave the states saved in the buffer context, which belong to the canvas.
    while (stackSize())
        GraphicsContext::restore(m_state.purpose());
    m_recorder->unwindStateStack();
}

void CanvasPrintRecorder::didRestore()
{
    auto saveCount = m_buffer->context().stackSize();
    if (saveCount >= m_unrecordedSaveCount)
        return;
    // The recorder cannot know a state saved before the recording started, so copy it from the buffer context.
    m_unrecordedSaveCount = saveCount;
    synchronizeWithBufferContext();
}

void CanvasPrintRecorder::synchronizeWithBufferContext()
{
    auto& bufferContext = m_buffer->context();
    m_state = bufferContext.state().clone(m_state.purpose());
    m_state.didApplyChanges();
    // The recorder's properties are all indeterminate here, so this records every one of them.
    m_recorder->mergeAllChanges(bufferContext.state());
    m_recorder->setCTM(bufferContext.getCTM());
}

// Create intermediate buffers the way the buffer context does, for example in the GPU process.
RefPtr<ImageBuffer> CanvasPrintRecorder::createImageBuffer(const FloatSize& size, float resolutionScale, const ColorSpace& colorSpace, std::optional<RenderingMode> renderingMode, std::optional<RenderingMethod> renderingMethod, ImageBufferFormat format) const
{
    return m_buffer->context().createImageBuffer(size, resolutionScale, colorSpace, renderingMode, renderingMethod, format);
}

RefPtr<ImageBuffer> CanvasPrintRecorder::createAlignedImageBuffer(const FloatSize& size, const ColorSpace& colorSpace, std::optional<RenderingMethod> renderingMethod) const
{
    return m_buffer->context().createAlignedImageBuffer(size, colorSpace, renderingMethod);
}

RefPtr<ImageBuffer> CanvasPrintRecorder::createAlignedImageBuffer(const FloatRect& rect, const ColorSpace& colorSpace, std::optional<RenderingMethod> renderingMethod) const
{
    return m_buffer->context().createAlignedImageBuffer(rect, colorSpace, renderingMethod);
}

void CanvasPrintRecorder::drawImageBuffer(ImageBuffer& image, const FloatRect& destination, const FloatRect& source, RasterDrawingOptions options)
{
    updatePlatformContextStateIfNeeded();
    m_buffer->context().drawImageBuffer(image, destination, source, options);

    // Record a copy, since the source can be drawn to before the canvas is printed.
    RefPtr nativeImage = image.copyNativeImage();
    if (!nativeImage)
        return;
    auto scaledSource = source;
    scaledSource.scale(image.resolutionScale());
    m_recorder->drawNativeImage(*nativeImage, destination, scaledSource, options);
}

void CanvasPrintRecorder::drawFilteredImageBuffer(ImageBuffer* sourceImage, const FloatRect& sourceImageRect, Filter& filter, FilterResults& results)
{
    updatePlatformContextStateIfNeeded();
    m_buffer->context().drawFilteredImageBuffer(sourceImage, sourceImageRect, filter, results);
    m_recorder->drawFilteredImageBuffer(sourceImage, sourceImageRect, filter, results);
}

bool CanvasPrintRecorder::drawRecording(GraphicsContext& context, const FloatRect& destination)
{
    auto bufferSize = m_buffer->logicalSize();
    auto baseTransformInverse = m_buffer->baseTransform().inverse();
    if (bufferSize.isEmpty() || !baseTransformInverse)
        return false;

    // Recording continues after this, so replay every display list taken so far.
    Ref displayList = m_recorder->takeDisplayList();
    if (!displayList->items().empty())
        m_displayLists.append(WTF::move(displayList));

    GraphicsContextStateSaver stateSaver(context);
    context.clip(destination);
    context.translate(destination.location());
    context.scale(destination.size() / bufferSize);
    context.concatCTM(*baseTransformInverse);

    // Keep clears and composite operations from affecting what is under the canvas.
    context.beginTransparencyLayer(1);
    auto stackSize = context.stackSize();
    auto baseTransform = context.getCTM();
    Ref controlFactory = ControlFactory::singleton();
    for (auto& displayList : borrow(m_displayLists)) {
        for (auto& item : displayList->items())
            DisplayList::applyItem(context, baseTransform, controlFactory, item);
    }
    context.unwindStateStack(context.stackSize() - stackSize);
    context.endTransparencyLayer();
    return true;
}

} // namespace WebCore
