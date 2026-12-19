/*
 * Copyright (C) 2004-2016 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2010 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2007 Alp Toker <alp@atoker.com>
 * Copyright (C) 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008 Dirk Schulze <krit@webkit.org>
 * Copyright (C) 2010 Torch Mobile (Beijing) Co. Ltd. All rights reserved.
 * Copyright (C) 2012 Intel Corporation. All rights reserved.
 * Copyright (C) 2013, 2014 Adobe Systems Incorporated. All rights reserved.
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
#include "OffscreenCanvasRenderingContext2D.h"

#if ENABLE(OFFSCREEN_CANVAS)

#include "CSSFilterRenderer.h"
#include "CSSFontSelector.h"
#include "CSSParserContext.h"
#include "CSSPropertyParserConsumer+Filter.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "Document.h"
#include "DocumentPage.h"
#include "InspectorInstrumentation.h"
#include "Page.h"
#include "ScriptExecutionContext.h"
#include "Settings.h"
#include "StyleComputedStyle.h"
#include "StyleFilter.h"
#include "StyleResolveForFont.h"
#include "TextMetrics.h"
#include "TextRun.h"
#include <wtf/TZoneMallocInlines.h>

#if USE(COORDINATED_GRAPHICS) && !USE(TEXTURE_MAPPER)
#include "CoordinatedPlatformLayerBuffer.h"
#include "GraphicsLayerContentsDisplayDelegate.h"
#include "ImageBuffer.h"
#include "PlaceholderRenderingContextSource.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(OffscreenCanvasRenderingContext2D);

bool OffscreenCanvasRenderingContext2D::enabledForContext(ScriptExecutionContext& context)
{
    UNUSED_PARAM(context);
#if ENABLE(OFFSCREEN_CANVAS_IN_WORKERS)
    if (context.isWorkerGlobalScope())
        return context.settingsValues().offscreenCanvasInWorkersEnabled;
#endif

    ASSERT(context.isDocument());
    return true;
}


std::unique_ptr<OffscreenCanvasRenderingContext2D> OffscreenCanvasRenderingContext2D::create(CanvasBase& canvas, CanvasRenderingContext2DSettings&& settings)
{
    auto renderingContext = std::unique_ptr<OffscreenCanvasRenderingContext2D>(new OffscreenCanvasRenderingContext2D(canvas, WTF::move(settings)));

    InspectorInstrumentation::didCreateCanvasRenderingContext(*renderingContext);

    return renderingContext;
}

OffscreenCanvasRenderingContext2D::OffscreenCanvasRenderingContext2D(CanvasBase& canvas, CanvasRenderingContext2DSettings&& settings)
    : CanvasRenderingContext2DBase(canvas, Type::Offscreen2D, WTF::move(settings), false)
{
}

void OffscreenCanvasRenderingContext2D::drawText(const String& text, double x, double y, bool fill, std::optional<double> maxWidth)
{
    if (!canDrawText(x, y, fill, maxWidth))
        return;

    drawTextUnchecked(TextRun { normalizeSpaces(text), 0, 0, ExpansionBehavior::allowRightOnly(), toTextDirection(state().direction) }, x, y, fill, maxWidth);
}

OffscreenCanvasRenderingContext2D::~OffscreenCanvasRenderingContext2D() = default;

void OffscreenCanvasRenderingContext2D::setFont(const String& newFont)
{
    Ref context = *protect(canvasBase())->scriptExecutionContext();

    if (newFont.isEmpty())
        return;

    if (newFont == state().unparsedFont && protect(state().font)->realized())
        return;

    // According to http://lists.w3.org/Archives/Public/public-html/2009Jul/0947.html,
    // the "inherit" and "initial" values must be ignored. CSSPropertyParserHelpers::parseFont() ignores these.
    auto unresolvedFont = CSSPropertyParserHelpers::parseUnresolvedFont(newFont, context, strictToCSSParserMode(!usesCSSCompatibilityParseMode()));
    if (!unresolvedFont)
        return;

    // The parse succeeded.
    String newFontSafeCopy(newFont); // Create a string copy since newFont can be deleted inside realizeSaves.
    realizeSaves();
    modifiableState().unparsedFont = newFontSafeCopy;

    // Map the <canvas> font into the text style. If the font uses keywords like larger/smaller, these will work
    // relative to the default font.
    FontCascadeDescription fontDescription;
    fontDescription.setOneFamily(DefaultFontFamily);
    fontDescription.setComputedSize(DefaultFontSize);
    fontDescription.setUsedSize(DefaultFontSize);
    carryOverKerningAndTextRendering(fontDescription);
    fontDescription.setComputedLocale(effectiveLanguage());

    if (auto fontCascade = Style::resolveForUnresolvedFont(*unresolvedFont, WTF::move(fontDescription), context)) {
        ASSERT(context->cssFontSelector());
        protect(modifiableState().font)->initialize(protect(*context->cssFontSelector()), *fontCascade);

        String letterSpacing;
        setLetterSpacing(std::exchange(modifiableState().letterSpacing, letterSpacing));
        String wordSpacing;
        setWordSpacing(std::exchange(modifiableState().wordSpacing, wordSpacing));
    }
}

RefPtr<ImageBuffer> OffscreenCanvasRenderingContext2D::transferToImageBuffer()
{
    if (!hasCreatedImageBuffer())
        return allocateImageBuffer();
    RefPtr buffer = this->buffer();
    if (!buffer)
        return nullptr;
    // As the canvas context state is stored in GraphicsContext, which is owned
    // by buffer(), to avoid resetting the context state, we have to make a copy and
    // clear the original buffer rather than returning the original buffer.
    RefPtr result = buffer->clone();
#if USE(SKIA)
    // Ensure GPU commands are flushed before the ImageBuffer may be transferred cross-thread.
    if (result)
        result->flushDrawingContext();
#endif
    willUpdateEntireContents();
    clearCanvas();
    return result;
}

#if USE(COORDINATED_GRAPHICS) && !USE(TEXTURE_MAPPER)
bool OffscreenCanvasRenderingContext2D::commitToPlaceholder(PlaceholderRenderingContextSource& source, const std::optional<IntRect>& dirtyRect)
{
    // Only accelerated contexts have a delegate. Their copy-on-write snapshot goes to the layer of the placeholder as-is.
    RefPtr imageBuffer = this->buffer();
    if (!imageBuffer || !source.acceptsDisplayBuffer())
        return false;

    RefPtr delegate = imageBuffer->layerContentsDisplayDelegate();
    if (!delegate || !delegate->threadSafeGrContext())
        return false;
    imageBuffer->useSpareSurfacesForDisplay();
    imageBuffer->prepareForDisplay();
    updateMemoryCost(imageBuffer->memoryCost());

    auto buffer = delegate->takeDisplayBuffer();
    if (!buffer)
        return false;

    Ref canvas = canvasBase();
    return source.setPlaceholderDisplayBuffer(WTF::move(buffer), canvas->size(), canvas->originClean(), isOpaque(), dirtyRect);
}
#endif

RefPtr<Document> OffscreenCanvasRenderingContext2D::documentForFilter() const
{
    return dynamicDowncast<Document>(protect(canvasBase())->scriptExecutionContext());
}

std::optional<Style::Filter> OffscreenCanvasRenderingContext2D::setFilterStringWithoutUpdatingStyle(const String& filterString)
{
    RefPtr document = documentForFilter();
    if (!document || !document->settings().canvasFiltersEnabled())
        return std::nullopt;

    // An OffscreenCanvas has no element to inherit a style from, so resolve against the initial style.
    auto style = Style::ComputedStyle::clone(document->initialStyle());
    auto parserContext = CSSParserContext(strictToCSSParserMode(!usesCSSCompatibilityParseMode()));
    auto filter = CSSPropertyParserHelpers::parseFilterValueListOrNoneRaw(filterString, parserContext, *document, style.get());

    // Reference filters need an element to be resolved from, which an OffscreenCanvas does not have.
    if (filter && filter->hasReferenceFilter())
        return std::nullopt;

    return filter;
}

IntOutsets OffscreenCanvasRenderingContext2D::calculateFilterOutsets(const FloatRect& bounds) const
{
    if (state().filter.isNone())
        return { };

    RefPtr document = documentForFilter();
    if (!document)
        return { };

    CheckedRef initialStyle = document->initialStyle();
    return CSSFilterRenderer::calculateOutsets(initialStyle, state().filter, bounds);
}

RefPtr<Filter> OffscreenCanvasRenderingContext2D::createFilter(const FloatRect& bounds) const
{
    if (bounds.isEmpty())
        return nullptr;

    auto* context = effectiveDrawingContextNoSync();
    if (!context)
        return nullptr;

    RefPtr document = documentForFilter();
    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    auto outsets = calculateFilterOutsets(bounds);
    auto filterRegion = bounds + toFloatBoxExtent(outsets);
    auto preferredFilterRenderingModes = page->preferredFilterRenderingModes(*context, IsRenderingSVGFilter::No);

    CheckedRef initialStyle = document->initialStyle();
    return CSSFilterRenderer::create(initialStyle, state().filter, FilterGeometry {
        .referenceBox = bounds,
        .filterRegion = filterRegion,
        .userSpaceOffset = { },
        .scale = { 1, 1 },
    }, preferredFilterRenderingModes, { }, *context);
}

AtomString OffscreenCanvasRenderingContext2D::inheritedLanguage() const
{
    return canvas().inheritedLanguage();
}

TextDirection OffscreenCanvasRenderingContext2D::toTextDirection(Direction direction) const
{
    switch (direction) {
    case Direction::Inherit:
        return canvas().inheritedDirection();
    case Direction::Rtl:
        return TextDirection::RTL;
    case Direction::Ltr:
        return TextDirection::LTR;
    }
    ASSERT_NOT_REACHED();
    return TextDirection::LTR;
}

auto OffscreenCanvasRenderingContext2D::fontProxy() -> const FontProxy* {
    if (!protect(state().font)->realized())
        setFont(state().unparsedFont);
    return state().font.ptr();
}

void OffscreenCanvasRenderingContext2D::fillText(const String& text, double x, double y, std::optional<double> maxWidth)
{
    drawText(text, x, y, true, maxWidth);
}

void OffscreenCanvasRenderingContext2D::strokeText(const String& text, double x, double y, std::optional<double> maxWidth)
{
    drawText(text, x, y, false, maxWidth);
}

Ref<TextMetrics> OffscreenCanvasRenderingContext2D::measureText(const String& text)
{
    return measureTextInternal(TextRun { normalizeSpaces(text), 0, 0, ExpansionBehavior::allowRightOnly(), toTextDirection(state().direction) });
}

} // namespace WebCore

#endif
