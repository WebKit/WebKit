/*
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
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
#include "CanvasRenderingContext2D.h"

#include "AXObjectCache.h"
#include "CSSFilterRenderer.h"
#include "CSSFontSelector.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserConsumer+Filter.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "ContainerNodeInlines.h"
#include "DocumentInlines.h"
#include "DocumentPage.h"
#include "ElementInlinesLight.h"
#include "Gradient.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "InspectorInstrumentation.h"
#include "NodeRenderStyle.h"
#include "Path2D.h"
#include "PixelFormat.h"
#include "PlatformRenderTheme.h"
#include "RenderReplaced.h"
#include "RenderTheme.h"
#include "RenderWidget.h"
#include "ResourceLoadObserver.h"
#include "ScriptDisallowedScope.h"
#include "Settings.h"
#include "StyleBuilder.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleFontSizeFunctions.h"
#include "StyleProperties.h"
#include "StyleResolveForFont.h"
#include "StyleTreeResolver.h"
#include "TextMetrics.h"
#include "TextRun.h"
#include "UnicodeBidi.h"
#include <wtf/CheckedArithmetic.h>
#include <wtf/MathExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasRenderingContext2D);

std::unique_ptr<CanvasRenderingContext2D> CanvasRenderingContext2D::create(CanvasBase& canvas, CanvasRenderingContext2DSettings&& settings, bool usesCSSCompatibilityParseMode)
{
    auto renderingContext = std::unique_ptr<CanvasRenderingContext2D>(new CanvasRenderingContext2D(canvas, WTF::move(settings), usesCSSCompatibilityParseMode));

    InspectorInstrumentation::didCreateCanvasRenderingContext(*renderingContext);

    return renderingContext;
}

CanvasRenderingContext2D::CanvasRenderingContext2D(CanvasBase& canvas, CanvasRenderingContext2DSettings&& settings, bool usesCSSCompatibilityParseMode)
    : CanvasRenderingContext2DBase(canvas, Type::CanvasElement2D, WTF::move(settings), usesCSSCompatibilityParseMode)
{
}

CanvasRenderingContext2D::~CanvasRenderingContext2D() = default;

std::optional<Style::Filter> CanvasRenderingContext2D::setFilterStringWithoutUpdatingStyle(const String& filterString)
{
    Ref canvas = this->canvas();
    Ref document = canvas->document();
    if (!document->settings().canvasFiltersEnabled())
        return std::nullopt;

    document->updateStyleIfNeeded();

    auto parserContext = CSSParserContext(strictToCSSParserMode(!usesCSSCompatibilityParseMode()));

    if (CheckedPtr style = canvas->computedStyle())
        return CSSPropertyParserHelpers::parseFilterValueListOrNoneRaw(filterString, parserContext, document, const_cast<Style::ComputedStyle&>(*style));

    // A detached canvas has no style to inherit from, so resolve against the initial style.
    auto initialStyle = Style::ComputedStyle::clone(document->initialStyle());
    auto filter = CSSPropertyParserHelpers::parseFilterValueListOrNoneRaw(filterString, parserContext, document, initialStyle.get());

    // Reference filters need an element to be resolved from.
    if (filter && filter->hasReferenceFilter())
        return std::nullopt;

    return filter;
}

RefPtr<Filter> CanvasRenderingContext2D::createFilter(const FloatRect& bounds) const
{
    if (bounds.isEmpty())
        return nullptr;

    auto* context = effectiveDrawingContextNoSync();
    if (!context)
        return nullptr;

    RefPtr page = canvas().document().page();
    if (!page)
        return nullptr;

    CheckedPtr renderer = canvas().renderer();
    if (!renderer && state().filter.hasReferenceFilter())
        return nullptr;

    auto outsets = calculateFilterOutsets(bounds);
    auto filterRegion = bounds + toFloatBoxExtent(outsets);

    auto preferredFilterRenderingModes = page->preferredFilterRenderingModes(*context, state().filter.hasReferenceFilter() ? IsRenderingSVGFilter::Yes : IsRenderingSVGFilter::No);
    FilterGeometry geometry {
        .referenceBox = bounds,
        .filterRegion = filterRegion,
        .userSpaceOffset = { },
        .scale = { 1, 1 },
    };

    // A canvas without a renderer (e.g. a detached canvas) uses the initial style.
    if (!renderer) {
        Ref document = canvas().document();
        CheckedRef initialStyle = document->initialStyle();
        return CSSFilterRenderer::create(initialStyle, state().filter, geometry, preferredFilterRenderingModes, { }, *context);
    }

    return CSSFilterRenderer::create(*renderer, state().filter, geometry, preferredFilterRenderingModes, { }, *context);
}

IntOutsets CanvasRenderingContext2D::calculateFilterOutsets(const FloatRect& bounds) const
{
    if (state().filter.isNone())
        return { };

    CheckedPtr renderer = canvas().renderer();
    if (!renderer) {
        Ref document = canvas().document();
        CheckedRef initialStyle = document->initialStyle();
        return CSSFilterRenderer::calculateOutsets(initialStyle, state().filter, bounds);
    }

    return CSSFilterRenderer::calculateOutsets(*renderer, state().filter, bounds);
}

void CanvasRenderingContext2D::drawFocusIfNeeded(Element& element)
{
    drawFocusIfNeededInternal(m_path, element);
}

void CanvasRenderingContext2D::drawFocusIfNeeded(Path2D& path, Element& element)
{
    drawFocusIfNeededInternal(path.path(), element);
}

void CanvasRenderingContext2D::drawFocusIfNeededInternal(const Path& path, Element& element)
{
    Ref canvas = this->canvas();
    if (!element.focused() || !hasInvertibleTransform() || path.isEmpty() || !element.isDescendantOf(canvas.get()))
        return;
    auto* context = effectiveDrawingContext();
    if (!context)
        return;
    CheckedPtr canvasStyle = canvas->computedStyle();
    auto zoomFactor = canvasStyle ? canvasStyle->usedZoom() : 1.f;
    willUpdateEntireContents();
    Ref document = element.document();
    // FIXME: <rdar://190977456> If AXCustomColorMode is forcing a dark appearance due to dark active custom colors,
    // this focus ring will still be light.
    context->drawFocusRing(path, 1, RenderTheme::singleton().focusRingColor(document->styleColorOptions(canvasStyle, StyleColorOptionsPurpose::ComputedStyle)), zoomFactor);

    if (CheckedPtr cache = document->existingAXObjectCache()) {
        auto pathBounds = path.boundingRect();
        auto canvasBounds = state().transform.mapRect(pathBounds);

        // Map from canvas backing-store coordinates into the canvas
        // renderer's local coordinate space. replacedContentRect() gives
        // the area where canvas content is actually rendered, accounting
        // for object-fit and object-position.
        float backingWidth = static_cast<float>(canvas->width());
        float backingHeight = static_cast<float>(canvas->height());
        if (backingWidth && backingHeight) {
            if (CheckedPtr replaced = dynamicDowncast<RenderReplaced>(canvas->renderer())) {
                auto contentRect = replaced->replacedContentRect();
                canvasBounds = FloatRect(
                    contentRect.x() + canvasBounds.x() * contentRect.width() / backingWidth,
                    contentRect.y() + canvasBounds.y() * contentRect.height() / backingHeight,
                    canvasBounds.width() * contentRect.width() / backingWidth,
                    canvasBounds.height() * contentRect.height() / backingHeight
                );
            }
        }

        cache->deferCanvasFocusPathBoundsUpdate(element, canvas.get(), canvasBounds);
    }
}

void CanvasRenderingContext2D::setFont(const String& newFont)
{
    Ref document = canvas().document();
    document->updateStyleIfNeeded();

    setFontWithoutUpdatingStyle(newFont);
}

void CanvasRenderingContext2D::setFontWithoutUpdatingStyle(const String& newFont)
{
    // Intentionally don't update style here, because updating style can cause JS to run synchronously.
    // This function is called in the middle of processing, and running arbitrary JS in the middle of processing can cause unexpected behavior.
    // Instead, the relevant canvas entry points update style once when they begin running, and we won't touch the style after that.
    // This means that the style may end up being stale here, but that's at least better than running arbitrary JS in the middle of processing.

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (newFont.isEmpty())
        return;

    Ref canvas = this->canvas();
    Ref document = canvas->document();

    // Relative values in the font shorthand ('%', 'em', 'larger', ...) are resolved against the
    // canvas element's computed style at the time the font is set, so setting the same string again
    // has to re-resolve if that style changed in the meantime.
    FontCascadeDescription fontDescription;
    if (CheckedPtr computedStyle = canvas->computedStyle())
        fontDescription = FontCascadeDescription { computedStyle->fontDescription() };
    else {
        static NeverDestroyed<AtomString> family = DefaultFontFamily;
        fontDescription.setOneFamily(family.get());
        fontDescription.setComputedSize(DefaultFontSize);
        fontDescription.setUsedSize(DefaultFontSize);
    }

    // Root font relative values ('rem', 'rex', ...) additionally depend on the root element's font.
    // When there is no root font, they resolve against `fontDescription` and are covered by it.
    // See https://github.com/whatwg/html/issues/10893 for the open question of how non-absolute
    // <length> values should behave here.
    auto* rootFontCascade = Style::rootFontCascadeForRootFontUnits(document.get());

    if (newFont == state().unparsedFont && protect(state().font)->realized()
        && fontDescription == state().fontResolutionBase
        && (!rootFontCascade || rootFontCascade->fontDescription() == state().rootFontResolutionBase))
        return;

    // According to http://lists.w3.org/Archives/Public/public-html/2009Jul/0947.html,
    // the "inherit" and "initial" values must be ignored. CSSPropertyParserHelpers::parseUnresolvedFont() ignores these.
    auto unresolvedFont = CSSPropertyParserHelpers::parseUnresolvedFont(newFont, document.get(), strictToCSSParserMode(!usesCSSCompatibilityParseMode()));
    if (!unresolvedFont)
        return;

    // Map the <canvas> font into the text style. If the font uses keywords like larger/smaller, these will work
    // relative to the canvas.
    FontCascadeDescription resolutionDescription { fontDescription };
    carryOverKerningAndTextRendering(resolutionDescription);
    resolutionDescription.setComputedLocale(effectiveLanguage());
    auto fontCascade = Style::resolveForUnresolvedFont(*unresolvedFont, WTF::move(resolutionDescription), document.get());
    if (!fontCascade)
        return;

    String newFontSafeCopy(newFont); // Create a string copy since newFont can be deleted inside realizeSaves.
    realizeSaves();
    modifiableState().unparsedFont = newFontSafeCopy;
    modifiableState().fontResolutionBase = WTF::move(fontDescription);
    modifiableState().rootFontResolutionBase = rootFontCascade ? rootFontCascade->fontDescription() : FontCascadeDescription { };

    protect(modifiableState().font)->initialize(protect(document->fontSelector()), *fontCascade);
    ASSERT(protect(state().font)->realized());
    ASSERT(protect(state().font)->isPopulated());

    // Recompute the word and the letter spacing for the new font.
    String letterSpacing;
    setLetterSpacing(std::exchange(modifiableState().letterSpacing, letterSpacing));
    String wordSpacing;
    setWordSpacing(std::exchange(modifiableState().wordSpacing, wordSpacing));
}

inline TextDirection CanvasRenderingContext2D::toTextDirection(Direction direction, CheckedPtr<const Style::ComputedStyle>* computedStyle) const
{
    CheckedPtr style = computedStyle || direction == Direction::Inherit ? protect(canvas())->existingComputedStyle() : nullptr;
    if (computedStyle)
        *computedStyle = style;
    switch (direction) {
    case Direction::Inherit:
        return style ? style->writingMode().computedTextDirection() : TextDirection::LTR;
    case Direction::Rtl:
        return TextDirection::RTL;
    case Direction::Ltr:
        return TextDirection::LTR;
    }
    ASSERT_NOT_REACHED();
    return TextDirection::LTR;
}

AtomString CanvasRenderingContext2D::inheritedLanguage() const
{
    return protect(canvas())->effectiveLang();
}

void CanvasRenderingContext2D::fillText(const String& text, double x, double y, std::optional<double> maxWidth)
{
    protect(canvasBase())->recordLastFillText(text);
    drawTextInternal(text, x, y, true, maxWidth);
}

void CanvasRenderingContext2D::strokeText(const String& text, double x, double y, std::optional<double> maxWidth)
{
    drawTextInternal(text, x, y, false, maxWidth);
}

Ref<TextMetrics> CanvasRenderingContext2D::measureText(const String& text)
{
    Ref document = canvas().document();
    document->updateStyleIfNeeded();

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (document->settings().webAPIStatisticsEnabled()) {
        ResourceLoadObserver::singleton().logCanvasWriteOrMeasure(document, text);
        ResourceLoadObserver::singleton().logCanvasRead(document);
    }

    String normalizedText = normalizeSpaces(text);
    CheckedPtr<const Style::ComputedStyle> computedStyle;
    auto direction = toTextDirection(state().direction, &computedStyle);
    bool override = computedStyle && isOverride(computedStyle->unicodeBidi());
    TextRun textRun { normalizedText, { .direction = direction, .directionalOverride = override } };
    return measureTextInternal(textRun);
}

auto CanvasRenderingContext2D::fontProxy() -> const FontProxy*
{
    // Intentionally don't update style here, because updating style can cause JS to run synchronously.
    // This function is called in the middle of processing, and running arbitrary JS in the middle of processing can cause unexpected behavior.
    // Instead, the relevant canvas entry points update style once when they begin running, and we won't touch the style after that.
    // This means that the style may end up being stale here, but that's at least better than running arbitrary JS in the middle of processing.
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (!protect(state().font)->realized())
        setFontWithoutUpdatingStyle(state().unparsedFont);
    else if (state().lang == "inherit"_s && protect(state().font)->fontDescription().computedLocale().platform() != inheritedLanguage()) {
        realizeSaves();
        protect(modifiableState().font)->update([language = effectiveLanguage()](FontCascadeDescription& description) {
            description.setComputedLocale(language);
        });
    }

    protect(state().font)->updateIfNeeded();
    return state().font.ptr();
}

void CanvasRenderingContext2D::drawTextInternal(const String& text, double x, double y, bool fill, std::optional<double> maxWidth)
{
    Ref document = canvas().document();
    document->updateStyleIfNeeded();

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (document->settings().webAPIStatisticsEnabled())
        ResourceLoadObserver::singleton().logCanvasWriteOrMeasure(document, text);

    if (!canDrawText(x, y, fill, maxWidth))
        return;

    String normalizedText = normalizeSpaces(text);
    CheckedPtr<const Style::ComputedStyle> computedStyle;
    auto direction = toTextDirection(state().direction, &computedStyle);
    bool override = computedStyle && isOverride(computedStyle->unicodeBidi());
    TextRun textRun { normalizedText, { .direction = direction, .directionalOverride = override } };
    drawTextUnchecked(textRun, x, y, fill, maxWidth);
}

} // namespace WebCore
