/*
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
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
#include "DisplayListRecorder.h"

#include "DisplayList.h"
#include "DisplayListItems.h"
#include "FEImage.h"
#include "Filter.h"
#include "GraphicsContext.h"
#include "ImageBuffer.h"
#include "Logging.h"
#include "MediaPlayer.h"
#include "NotImplemented.h"
#include <numbers>
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

#if USE(SKIA)
#include "GraphicsContextSkia.h"
#endif

namespace WebCore {
namespace DisplayList {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Recorder);

Recorder::DrawGlyphsMode Recorder::drawGlyphsModeForGlyphDisplayList(const GraphicsContext& context)
{
#if USE(SKIA)
    return is<GraphicsContextSkia>(context) ? DrawGlyphsMode::TextBlob : DrawGlyphsMode::Normal;
#else
    UNUSED_PARAM(context);
    return DrawGlyphsMode::Deconstruct;
#endif
}

bool Recorder::canRecordGlyphDisplayList(GlyphDisplayListText text)
{
#if USE(CORE_TEXT)
    // CoreText won't call the drawImage delegate for glyphs that are invisible, even if they have an associated shadow applied to its graphic context. This would result in a glyph display list without the invisible glyph which is drawn as image and we would not draw its associated shadow. Therefore, we won't use a display list for runs that are invisible and have an associated shadow.
    return text.isVisible || !text.hasShadow;
#else
    UNUSED_PARAM(text);
    return true;
#endif
}

Recorder::Recorder(IsDeferred isDeferred, const GraphicsContextState& state, const FloatRect& initialClip, const AffineTransform& initialCTM, const ColorSpace& colorSpace, DrawGlyphsMode drawGlyphsMode)
    : GraphicsContext(isDeferred, state)
    , m_committedState(state)
    , m_initialState(state)
    , m_colorSpace(colorSpace)
    , m_initialCTM(initialCTM)
    , m_initialClip(initialCTM.mapRect(initialClip))
    , m_drawGlyphsMode(drawGlyphsMode)
#if USE(CORE_TEXT)
    , m_initialScale(initialCTM.xScale())
#endif
{
    ASSERT(!state.changes());
    // The state may be a clone of another context's state, which does not have the CTM of this one.
    m_state.setCTM(initialCTM);
    // The state may be a clone of another context's state, which does not have the clip bounds of this one.
    m_state.setDeviceClipBounds(m_initialClip);
    m_state.setCommittedChanges({ });
}

Recorder::~Recorder()
{
    ASSERT(!stackSize()); // If this fires, it indicates mismatched save/restore.
}

void Recorder::appendDisplayList(const DisplayList& displayList)
{
    GraphicsContext::drawDisplayList(displayList, Ref { ControlFactory::singleton() });
}

#if !USE(CG) && !USE(SKIA)
void Recorder::didUpdateState(GraphicsContextState&)
{
}
#endif

bool Recorder::decomposeDrawGlyphsIfNeeded(const Font& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& localAnchor, FontSmoothingMode smoothingMode)
{
#if USE(CORE_TEXT)
    if (m_drawGlyphsMode == DrawGlyphsMode::Deconstruct) {
        if (!m_drawGlyphsRecorder)
            lazyInitialize(m_drawGlyphsRecorder, makeUnique<DrawGlyphsRecorder>(*this, m_initialScale, DrawGlyphsRecorder::DeriveFontFromContext::No));
        m_drawGlyphsRecorder->drawGlyphs(font, glyphs, advances, localAnchor, smoothingMode);
        return true;
    }
#else
    UNUSED_PARAM(font);
    UNUSED_PARAM(glyphs);
    UNUSED_PARAM(advances);
    UNUSED_PARAM(localAnchor);
    UNUSED_PARAM(smoothingMode);
#endif
    return false;
}

void Recorder::drawConsumingImageBuffer(RefPtr<ImageBuffer> imageBuffer, const FloatRect& destRect, const FloatRect& srcRect, RasterDrawingOptions options)
{
    // ImageBuffer draws are recorded as ImageBuffer draws, not as NativeImage draws. So for consistency,
    // record this too. This should be removed once NativeImages are the only image types drawn from.
    if (!imageBuffer)
        return;
    drawImageBuffer(*imageBuffer, destRect, srcRect, options);
}

void Recorder::updateStateForSave(GraphicsContextState::Purpose purpose)
{
    ASSERT(purpose == GraphicsContextState::Purpose::SaveRestore);
    appendStateChangeItemIfNecessary();
    GraphicsContext::save(purpose);
    m_state.setCommittedChanges({ });
}

bool Recorder::updateStateForRestore(GraphicsContextState::Purpose purpose)
{
    if (!canRestore(purpose))
        return false;

    ASSERT(purpose == GraphicsContextState::Purpose::SaveRestore);
    appendStateChangeItemIfNecessary();
    auto committedChanges = m_state.committedChanges();
    GraphicsContext::restore(purpose);
    m_committedState.copyPropertiesFrom(m_state, committedChanges);
    ASSERT(m_state.propertiesEqualIgnoring(m_committedState, m_state.indeterminateProperties()));
    return true;
}

GraphicsContextState::ChangeFlags Recorder::computeStateChanges()
{
    m_state.filterLastChangesForMatching(m_committedState);
    return m_state.changes();
}

void Recorder::commitStateChanges(GraphicsContextState::ChangeFlags changes)
{
    m_committedState.copyPropertiesFrom(m_state, changes);
    m_state.addCommittedChanges(changes);
    // These properties have now been written out, so their value in the target is known until the
    // enclosing save() is restored.
    m_state.markDeterminate(changes);
    m_state.didApplyChanges();
}

bool Recorder::updateStateForTranslate(float x, float y)
{
    if (!x && !y)
        return false;
    m_state.ctm().translate(x, y);
    return true;
}

bool Recorder::updateStateForRotate(float angleInRadians)
{
    if (WTF::areEssentiallyEqual(0.f, fmodf(angleInRadians, std::numbers::pi_v<float> * 2.f)))
        return false;
    m_state.ctm().rotate(rad2deg(static_cast<double>(angleInRadians)));
    return true;
}

bool Recorder::updateStateForScale(const FloatSize& size)
{
    if (areEssentiallyEqual(size, FloatSize { 1.f, 1.f }))
        return false;
    m_state.ctm().scale(size);
    return true;
}

bool Recorder::updateStateForConcatCTM(const AffineTransform& transform)
{
    if (transform.isIdentity())
        return false;

    m_state.ctm() *= transform;
    return true;
}

void Recorder::updateStateForSetCTM(const AffineTransform& transform)
{
    m_state.setCTM(transform);
}

void Recorder::updateStateForSaveTransform()
{
    // restoreTransform() restores only the CTM. It keeps the clip bounds and the committed changes, so the
    // changes committed after saveTransform() are synchronized by the restore() of the enclosing save().
    GraphicsContext::saveTransform();
}

bool Recorder::updateStateForRestoreTransform()
{
    if (!canRestore(GraphicsContextState::Purpose::Transform))
        return false;
    // Restoring the state restores the CTM. Do not call GraphicsContext::restoreTransform(), which calls the
    // virtual setCTM() that would record the CTM as an absolute value.
    GraphicsContext::restore(GraphicsContextState::Purpose::Transform);
    return true;
}

AffineTransform Recorder::getCTM(GraphicsContext::IncludeDeviceScale) const
{
    return ctm();
}

void Recorder::updateStateForBeginTransparencyLayer(float opacity)
{
    GraphicsContext::beginTransparencyLayer(opacity);
    appendStateChangeItemIfNecessary();
    GraphicsContext::save(GraphicsContextState::Purpose::TransparencyLayer);
    pushStateForTransparencyLayer();
}

void Recorder::updateStateForBeginTransparencyLayer(CompositeOperator compositeOperator, BlendMode blendMode)
{
    GraphicsContext::beginTransparencyLayer(compositeOperator, blendMode);
    appendStateChangeItemIfNecessary();
    GraphicsContext::save(GraphicsContextState::Purpose::TransparencyLayer);
    pushStateForTransparencyLayer();
}

void Recorder::pushStateForTransparencyLayer()
{
    // Beginning a transparency layer resets part of the state in the underlying context, the same
    // properties GraphicsContextState::repurpose() has just reset in m_state, so resynchronise
    // m_committedState with m_state wholesale rather than assuming the two resets agree. Mark the whole
    // state as pushed by this level so that ending the layer rolls all of it back.
    m_committedState.copyPropertiesFrom(m_state, GraphicsContextState::ChangeFlags::all());
    m_state.setCommittedChanges(GraphicsContextState::ChangeFlags::all());
}

bool Recorder::updateStateForEndTransparencyLayer()
{
    if (!canRestore(GraphicsContextState::Purpose::TransparencyLayer))
        return false;
    GraphicsContext::endTransparencyLayer();
    appendStateChangeItemIfNecessary();
    auto committedChanges = m_state.committedChanges();
    GraphicsContext::restore(GraphicsContextState::Purpose::TransparencyLayer);
    m_committedState.copyPropertiesFrom(m_state, committedChanges);
    ASSERT(m_state.propertiesEqualIgnoring(m_committedState, m_state.indeterminateProperties()));
    return true;
}

void Recorder::updateStateForResetClip()
{
    m_state.setDeviceClipBounds(initialClip());
}

FloatRect Recorder::initialClip() const
{
    if (auto inverse = ctm().inverse())
        return inverse->mapRect(m_initialClip);

    return m_initialClip;
}

void Recorder::updateStateForClip(const FloatRect& rect)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    m_state.intersectDeviceClipBounds(ctm().mapRect(rect));
}

void Recorder::updateStateForClipRoundedRect(const FloatRoundedRect& rect)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    m_state.intersectDeviceClipBounds(ctm().mapRect(rect.rect()));
}

void Recorder::updateStateForClipOut(const FloatRect&)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    // FIXME: Should we update the clip bounds?
}

void Recorder::updateStateForClipOutRoundedRect(const FloatRoundedRect&)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    // FIXME: Should we update the clip bounds?
}

void Recorder::updateStateForClipOut(const Path&)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    // FIXME: Should we update the clip bounds?
}

void Recorder::updateStateForClipPath(const Path& path)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    m_state.intersectDeviceClipBounds(ctm().mapRect(path.fastBoundingRect()));
}

void Recorder::updateStateForClipTransformedPath(const AffineTransform& pathTransform, const Path& path)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    m_state.intersectDeviceClipBounds((ctm() * pathTransform).mapRect(path.fastBoundingRect()));
}

void Recorder::updateStateForClipToImage(const FloatRect& rect)
{
    appendStateChangeItemIfNecessary(); // Conservative: we do not know if the clip application might use state such as antialiasing.
    m_state.intersectDeviceClipBounds(ctm().mapRect(rect));
}

IntRect Recorder::clipBounds() const
{
    if (auto inverse = ctm().inverse())
        return enclosingIntRect(inverse->mapRect(m_state.deviceClipBounds()));

    // If the CTM is not invertible, return the original rect.
    // This matches CGRectApplyInverseAffineTransform behavior.
    return enclosingIntRect(m_state.deviceClipBounds());
}

void Recorder::updateStateForApplyDeviceScaleFactor(float deviceScaleFactor)
{
    // We modify the state directly here instead of calling GraphicsContext::scale()
    // because the recorded item will scale() when replayed.
    m_state.ctm().scale({ deviceScaleFactor, deviceScaleFactor });

    // FIXME: this changes the baseCTM, which will invalidate all of our cached extents.
    // Assert that it's only called early on?
}

void Recorder::updateStateForBeginPage()
{
    ASSERT(!stackSize());
    ASSERT(!m_state.changes());
    m_state = m_initialState;
    m_state.setCTM(m_initialCTM);
    m_state.setDeviceClipBounds(m_initialClip);
    m_state.setCommittedChanges({ });
    m_committedState = m_initialState;
}

const AffineTransform& Recorder::ctm() const
{
    return m_state.ctm();
}

} // namespace DisplayList
} // namespace WebCore
