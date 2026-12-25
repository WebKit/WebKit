/*
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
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
#include "CanvasRenderingContext2DBase.h"

#include "ApplyImageDevicePixelRatio.h"
#include "BitmapImage.h"
#include "ContainerNodeInlines.h"
#include "CSSFontSelector.h"
#include "CSSMarkup.h"
#include "CSSPrimitiveNumericTypes+Serialization.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserConsumer+LengthDefinitions.h"
#include "CSSPropertyParserConsumer+MetaParser.h"
#include "CSSPropertyParserState.h"
#include "CSSSerializationContext.h"
#include "CSSStyleImageValue.h"
#include "CachedImage.h"
#include "CanvasDrawImageSizing.h"
#include "CanvasFilterContextSwitcher.h"
#include "CanvasFontKerning.h"
#include "CanvasFontStretch.h"
#include "CanvasFontVariantCaps.h"
#include "CanvasGradient.h"
#include "CanvasImageSource+OriginClean.h"
#include "CanvasImageSource+Usability.h"
#include "CanvasLayerContextSwitcher.h"
#include "CanvasPattern.h"
#include "CanvasPatternSizing.h"
#include "CanvasPrintRecorder.h"
#include "CanvasTextRendering.h"
#include "ColorConversion.h"
#include "ColorSerialization.h"
#include "DOMMatrix.h"
#include "DOMMatrix2DInit.h"
#include "Document.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DrawableImage.h"
#include "FloatQuad.h"
#include "FontCascadeFonts.h"
#include "FontCascadeInlines.h"
#include "GeometryUtilities.h"
#include "GlyphBuffer.h"
#include "GlyphPainter.h"
#include "Gradient.h"
#include "GraphicsClient.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLVideoElement.h"
#include "ImageBitmap.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "InspectorInstrumentation.h"
#include "NativeImage.h"
#include "OffscreenCanvas.h"
#include "Page.h"
#include "PaintRenderingContext2D.h"
#include "Path2D.h"
#include "PixelBufferConversion.h"
#include "PixelFormat.h"
#include "PlatformDynamicRangeLimit.h"
#include "PlatformScreen.h"
#include "PlatformVideoColorSpace.h"
#include "RenderElement.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderTheme.h"
#include "SVGImageElement.h"
#include "ScriptDisallowedScope.h"
#include "ScriptExecutionContext.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "ShapedTextAndDisplayList.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleLengthResolution.h"
#include "StyleProperties.h"
#include "StyleResolver.h"
#include "StyleShadow.h"
#include "TextMetrics.h"
#include "TextRun.h"
#include "TextUtil.h"
#include "WebCodecsVideoFrame.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <numbers>
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasRenderingContext2DBase);

static constexpr InterpolationQuality defaultInterpolationQuality = InterpolationQuality::Low;

static constexpr ImageSmoothingQuality defaultSmoothingQuality = ImageSmoothingQuality::Low;

static constexpr ASCIILiteral DefaultFont = "10px sans-serif"_s;

// putImageData data smaller than this is cached in anticipation for next getImageData.
static constexpr unsigned putImageDataCacheAreaLimit = 60 * 60;

NODELETE static CanvasLineCap toCanvasLineCap(LineCap lineCap)
{
    switch (lineCap) {
    case LineCap::Butt:
        return CanvasLineCap::Butt;
    case LineCap::Round:
        return CanvasLineCap::Round;
    case LineCap::Square:
        return CanvasLineCap::Square;
    }
    ASSERT_NOT_REACHED();
    return CanvasLineCap::Butt;
}

NODELETE static LineCap fromCanvasLineCap(CanvasLineCap canvasLineCap)
{
    switch (canvasLineCap) {
    case CanvasLineCap::Butt:
        return LineCap::Butt;
    case CanvasLineCap::Round:
        return LineCap::Round;
    case CanvasLineCap::Square:
        return LineCap::Square;
    }
    ASSERT_NOT_REACHED();
    return LineCap::Butt;
}

NODELETE static CanvasLineJoin toCanvasLineJoin(LineJoin lineJoin)
{
    switch (lineJoin) {
    case LineJoin::Round:
        return CanvasLineJoin::Round;
    case LineJoin::Bevel:
        return CanvasLineJoin::Bevel;
    case LineJoin::Miter:
        return CanvasLineJoin::Miter;
    }
    ASSERT_NOT_REACHED();
    return CanvasLineJoin::Round;
}

NODELETE static LineJoin fromCanvasLineJoin(CanvasLineJoin canvasLineJoin)
{
    switch (canvasLineJoin) {
    case CanvasLineJoin::Round:
        return LineJoin::Round;
    case CanvasLineJoin::Bevel:
        return LineJoin::Bevel;
    case CanvasLineJoin::Miter:
        return LineJoin::Miter;
    }
    ASSERT_NOT_REACHED();
    return LineJoin::Round;
}

NODELETE static CanvasTextAlign toCanvasTextAlign(TextAlign textAlign)
{
    switch (textAlign) {
    case StartTextAlign:
        return CanvasTextAlign::Start;
    case EndTextAlign:
        return CanvasTextAlign::End;
    case LeftTextAlign:
        return CanvasTextAlign::Left;
    case RightTextAlign:
        return CanvasTextAlign::Right;
    case CenterTextAlign:
        return CanvasTextAlign::Center;
    }
    ASSERT_NOT_REACHED();
    return CanvasTextAlign::Start;
}

NODELETE static TextAlign fromCanvasTextAlign(CanvasTextAlign canvasTextAlign)
{
    switch (canvasTextAlign) {
    case CanvasTextAlign::Start:
        return StartTextAlign;
    case CanvasTextAlign::End:
        return EndTextAlign;
    case CanvasTextAlign::Left:
        return LeftTextAlign;
    case CanvasTextAlign::Right:
        return RightTextAlign;
    case CanvasTextAlign::Center:
        return CenterTextAlign;
    }
    ASSERT_NOT_REACHED();
    return StartTextAlign;
}

NODELETE static CanvasTextBaseline toCanvasTextBaseline(TextBaseline textBaseline)
{
    switch (textBaseline) {
    case TopTextBaseline:
        return CanvasTextBaseline::Top;
    case HangingTextBaseline:
        return CanvasTextBaseline::Hanging;
    case MiddleTextBaseline:
        return CanvasTextBaseline::Middle;
    case AlphabeticTextBaseline:
        return CanvasTextBaseline::Alphabetic;
    case IdeographicTextBaseline:
        return CanvasTextBaseline::Ideographic;
    case BottomTextBaseline:
        return CanvasTextBaseline::Bottom;
    }
    ASSERT_NOT_REACHED();
    return CanvasTextBaseline::Top;
}

NODELETE static TextBaseline fromCanvasTextBaseline(CanvasTextBaseline canvasTextBaseline)
{
    switch (canvasTextBaseline) {
    case CanvasTextBaseline::Top:
        return TopTextBaseline;
    case CanvasTextBaseline::Hanging:
        return HangingTextBaseline;
    case CanvasTextBaseline::Middle:
        return MiddleTextBaseline;
    case CanvasTextBaseline::Alphabetic:
        return AlphabeticTextBaseline;
    case CanvasTextBaseline::Ideographic:
        return IdeographicTextBaseline;
    case CanvasTextBaseline::Bottom:
        return BottomTextBaseline;
    }
    ASSERT_NOT_REACHED();
    return TopTextBaseline;
}

static Color parseColorWithOverrideAlpha(const String& colorString, float alpha, CanvasBase& canvasBase)
{
    auto color = parseColor(colorString, canvasBase).color();
    if (!color.isValid())
        return color;
    return color.colorWithAlpha(alpha);
}

CanvasRenderingContext2DBase::CanvasRenderingContext2DBase(CanvasBase& canvas, CanvasRenderingContext::Type type, CanvasRenderingContext2DSettings&& settings, bool usesCSSCompatibilityParseMode)
    : CanvasRenderingContext(canvas, type)
    , m_stateStack(1)
    , m_usesCSSCompatibilityParseMode(usesCSSCompatibilityParseMode)
    , m_settings(WTF::move(settings))
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    , m_canStoreEDRContent(allowExtendedColorSpace(pixelFormat()) == AllowExtendedColorSpace::Yes)
    , m_shouldShowEDRContent(m_settings.toneMapping.mode != CanvasToneMappingMode::Standard)
#endif
{
    ASSERT(is2dBase());
}

CanvasRenderingContext2DBase::~CanvasRenderingContext2DBase()
{
    stopRecordingForPrinting();
    m_unrealizedSaveCount = 0;
    size_t restoreCount = m_stateStack.size() - 1;
    for (size_t i = 0; i < restoreCount; ++i)
        restore();

    // Should only have one state now.
    ASSERT(m_stateStack.size() == 1);

    // The buffer created in buffer() is save(), so restore() here to match.
    if (RefPtr buffer = m_buffer)
        buffer->context().restore();
}

bool CanvasRenderingContext2DBase::isAccelerated() const
{
    return m_buffer && protect(m_buffer)->context().renderingMode() == RenderingMode::Accelerated;
}

RefPtr<ImageBuffer> CanvasRenderingContext2DBase::surfaceBufferToImageBuffer(SurfaceBuffer)
{
    return buffer();
}

RefPtr<NativeImage> CanvasRenderingContext2DBase::surfaceBufferToNativeImage(SurfaceBuffer)
{
    if (m_bufferNativeImage)
        return m_bufferNativeImage;
    RefPtr buffer = this->buffer();
    if (!buffer)
        return nullptr;
    m_bufferNativeImage = buffer->copyNativeImage();
    return m_bufferNativeImage;
}

bool CanvasRenderingContext2DBase::isSurfaceBufferTransparentBlack(SurfaceBuffer) const
{
    // Before the first draw (or first access to the drawing buffer), the drawing buffer is transparent black.
    // Currently the canvas does not support alpha == false.
    return !m_hasCreatedImageBuffer;
}

RefPtr<GraphicsLayerContentsDisplayDelegate> CanvasRenderingContext2DBase::layerContentsDisplayDelegate()
{
    if (RefPtr buffer = this->buffer())
        return buffer->layerContentsDisplayDelegate();
    return nullptr;
}

bool CanvasRenderingContext2DBase::hasDeferredOperations() const
{
    // At the time of writing, any draw might linger in IPC buffer or queue of the underlying graphics system, like with Accelerated
    // codepaths of GraphicsContextCG. Currently we don't use GraphicsContext IsDeferred status since that has some subtleties.
    // Lingering draws are problematic, as they might retain references to the source surface that is coming from modifiable source
    // such as a 2D context. Holding them forever is not a good idea, so participate in the canvas preparation phase after any modification.
    return m_hasDeferredOperations;
}

void CanvasRenderingContext2DBase::flushDeferredOperations()
{
    m_hasDeferredOperations = false;
    if (RefPtr buffer = this->buffer())
        buffer->flushDrawingContextAsync();
}

bool CanvasRenderingContext2DBase::drawRecordingForPrinting(GraphicsContext& context, const FloatRect& destination)
{
    return m_printRecorder && m_printRecorder->drawRecording(context, destination);
}

void CanvasRenderingContext2DBase::stopRecordingForPrinting()
{
    m_printRecorder = nullptr;
}

bool CanvasRenderingContext2DBase::shouldRecordForPrinting() const
{
    RefPtr canvas = dynamicDowncast<HTMLCanvasElement>(canvasBase());
    if (!canvas)
        return false;
    Ref document = canvas->document();
    return (document->isDispatchingBeforePrintEvent() || document->printing()) && document->quirks().needsCanvasPrintDisplayListQuirk();
}

void CanvasRenderingContext2DBase::startRecordingForPrinting()
{
    stopRecordingForPrinting();

    // Don't record when a clip or a layer kept the clear from covering the whole canvas.
    for (auto& savedState : m_stateStack) {
        if (savedState.hasClip || savedState.targetSwitcher)
            return;
    }

    Ref document = protect(downcast<HTMLCanvasElement>(canvasBase()))->document();
    RefPtr buffer = this->buffer();
    if (!buffer)
        return;
    m_printRecorder = CanvasPrintRecorder::create(*buffer);
    document->addCanvasRecordingForPrinting(*this);
}

void CanvasRenderingContext2DBase::reset()
{
    // CanvasRenderingContext2D.reset() behaves exactly like width/height self-assignment,
    // `ctx.width = ctx.width`.
    didUpdateCanvasSizeProperties(false);
    notifyCanvasEntireContentsWillChange(ShouldApplyPostProcessingToDirtyRect::No);
}

void CanvasRenderingContext2DBase::clearContentsFromLayer()
{
    if (RefPtr buffer = m_buffer)
        buffer->releaseLayerContentsDisplayDelegate();
}

void CanvasRenderingContext2DBase::didUpdateCanvasSizeProperties(bool sizeChanged)
{
    stopRecordingForPrinting();

    m_unrealizedSaveCount = 0;
    size_t restoreCount = m_stateStack.size() - 1;
    for (size_t i = 0; i < restoreCount; ++i)
        restore();
    m_stateStack.first() = State();
    m_path.clear();
    m_hasInvertibleTransform = state().transformInverse.has_value();
    m_bufferNativeImage = nullptr;
    m_cachedContents.emplace<CachedContentsTransparent>();
    m_hasDeferredOperations = false;
    clearAccumulatedDirtyRect();
    if (sizeChanged) {
        m_hasCreatedImageBuffer = false;
        if (m_buffer) {
#if ASSERT_ENABLED
            Ref { *m_buffer }->context().restore();
#endif
            m_buffer = nullptr;
            updateMemoryCost(0);
        }
        if (hasDrawableContent())
            ensureBackingStore();
        InspectorInstrumentation::didChangeCanvasSize(*this);
    } else if (RefPtr buffer = m_buffer) {
        auto& context = buffer->context();
        context.restore();
        context.save();
        context.clearRect(FloatRect { { }, canvasBase().size() });
    }
    canvasBase().setOriginClean();

    if (shouldRecordForPrinting()) [[unlikely]]
        startRecordingForPrinting();
}

CanvasRenderingContext2DBase::State::State()
    : strokeStyle(Color::black)
    , fillStyle(Color::black)
    , lineWidth(1)
    , miterLimit(10)
    , shadowColor(Color::transparentBlack)
    , globalAlpha(1)
    , transformInverse(AffineTransform { })
    , lineDashOffset(0)
    , shadowBlur(0)
    , lineCap(LineCap::Butt)
    , lineJoin(LineJoin::Miter)
    , globalComposite(CompositeOperator::SourceOver)
    , globalBlend(BlendMode::Normal)
    , imageSmoothingQuality(defaultSmoothingQuality)
    , textAlign(StartTextAlign)
    , textBaseline(AlphabeticTextBaseline)
    , direction(Direction::Inherit)
    , imageSmoothingEnabled(true)
    , filterString("none"_s)
    , filter { CSS::Keyword::None { } }
    , letterSpacing("0px"_s)
    , wordSpacing("0px"_s)
    , lang("inherit"_s)
    , unparsedFont(DefaultFont)
    , font(FontProxy::create())
{
}

auto CanvasRenderingContext2DBase::State::clone() const -> State
{
    State cloned = *this;

    // FIXME: implement copy-on-write so we only clone when it's changed.
    cloned.font = protect(this->font)->clone();

    return cloned;
}

String CanvasRenderingContext2DBase::State::fontString() const
{
    Ref fontProxy = this->font;
    if (!fontProxy->realized())
        return DefaultFont;

    StringBuilder serializedFont;
    const auto& font = fontProxy->fontDescription();

    auto italic = font.fontStyleSlope() ? "italic "_s : ""_s;
    auto smallCaps = font.variantCaps() == FontVariantCaps::Small ? "small-caps "_s : ""_s;
    serializedFont.append(italic, smallCaps);
    auto weight = static_cast<int>(font.weight());
    if (weight == boldWeightValue())
        serializedFont.append("bold "_s);
    else if (weight != normalWeightValue())
        serializedFont.append(weight, " "_s);
    serializedFont.append(font.usedSize(), "px"_s);

    for (unsigned i = 0; i < font.familyCount(); ++i) {
        auto fontFamily = font.familyAt(i);
        StringView family = fontFamily.name;
        if (family.startsWith("-webkit-"_s))
            family = family.substring(8);

        auto separator = i ? ", "_s : " "_s;
        if (fontFamily.isGeneric())
            serializedFont.append(separator, family);
        else {
            serializedFont.append(separator);
            serializeFontFamily(serializedFont, family);
        }
    }

    return serializedFont.toString();
}

CanvasLineCap CanvasRenderingContext2DBase::State::canvasLineCap() const
{
    return toCanvasLineCap(lineCap);
}

CanvasLineJoin CanvasRenderingContext2DBase::State::canvasLineJoin() const
{
    return toCanvasLineJoin(lineJoin);
}

CanvasTextAlign CanvasRenderingContext2DBase::State::canvasTextAlign() const
{
    return toCanvasTextAlign(textAlign);
}

CanvasTextBaseline CanvasRenderingContext2DBase::State::canvasTextBaseline() const
{
    return toCanvasTextBaseline(textBaseline);
}

static FontSelectionValue fontSelectionWidthValue(CanvasFontStretch fontStretch)
{
    switch (fontStretch) {
    case CanvasFontStretch::UltraCondensed:
        return ultraCondensedWidthValue();
    case CanvasFontStretch::ExtraCondensed:
        return extraCondensedWidthValue();
    case CanvasFontStretch::Condensed:
        return condensedWidthValue();
    case CanvasFontStretch::SemiCondensed:
        return semiCondensedWidthValue();
    case CanvasFontStretch::Normal:
        return normalWidthValue();
    case CanvasFontStretch::SemiExpanded:
        return semiExpandedWidthValue();
    case CanvasFontStretch::Expanded:
        return expandedWidthValue();
    case CanvasFontStretch::ExtraExpanded:
        return extraExpandedWidthValue();
    case CanvasFontStretch::UltraExpanded:
        return ultraExpandedWidthValue();
    }
    ASSERT_NOT_REACHED();
    return normalWidthValue();
}

static CanvasFontStretch toCanvasFontStretch(FontSelectionValue width)
{
    if (width == ultraCondensedWidthValue())
        return CanvasFontStretch::UltraCondensed;
    if (width == extraCondensedWidthValue())
        return CanvasFontStretch::ExtraCondensed;
    if (width == condensedWidthValue())
        return CanvasFontStretch::Condensed;
    if (width == semiCondensedWidthValue())
        return CanvasFontStretch::SemiCondensed;
    if (width == semiExpandedWidthValue())
        return CanvasFontStretch::SemiExpanded;
    if (width == expandedWidthValue())
        return CanvasFontStretch::Expanded;
    if (width == extraExpandedWidthValue())
        return CanvasFontStretch::ExtraExpanded;
    if (width == ultraExpandedWidthValue())
        return CanvasFontStretch::UltraExpanded;
    return CanvasFontStretch::Normal;
}

static FontVariantCaps toFontVariantCaps(CanvasFontVariantCaps fontVariantCaps)
{
    switch (fontVariantCaps) {
    case CanvasFontVariantCaps::Normal:
        return FontVariantCaps::Normal;
    case CanvasFontVariantCaps::SmallCaps:
        return FontVariantCaps::Small;
    case CanvasFontVariantCaps::AllSmallCaps:
        return FontVariantCaps::AllSmall;
    case CanvasFontVariantCaps::PetiteCaps:
        return FontVariantCaps::Petite;
    case CanvasFontVariantCaps::AllPetiteCaps:
        return FontVariantCaps::AllPetite;
    case CanvasFontVariantCaps::Unicase:
        return FontVariantCaps::Unicase;
    case CanvasFontVariantCaps::TitlingCaps:
        return FontVariantCaps::Titling;
    }
    ASSERT_NOT_REACHED();
    return FontVariantCaps::Normal;
}

static CanvasFontVariantCaps toCanvasFontVariantCaps(FontVariantCaps fontVariantCaps)
{
    switch (fontVariantCaps) {
    case FontVariantCaps::Normal:
        return CanvasFontVariantCaps::Normal;
    case FontVariantCaps::Small:
        return CanvasFontVariantCaps::SmallCaps;
    case FontVariantCaps::AllSmall:
        return CanvasFontVariantCaps::AllSmallCaps;
    case FontVariantCaps::Petite:
        return CanvasFontVariantCaps::PetiteCaps;
    case FontVariantCaps::AllPetite:
        return CanvasFontVariantCaps::AllPetiteCaps;
    case FontVariantCaps::Unicase:
        return CanvasFontVariantCaps::Unicase;
    case FontVariantCaps::Titling:
        return CanvasFontVariantCaps::TitlingCaps;
    }
    ASSERT_NOT_REACHED();
    return CanvasFontVariantCaps::Normal;
}

static Kerning toKerning(CanvasFontKerning fontKerning)
{
    switch (fontKerning) {
    case CanvasFontKerning::Auto:
        return Kerning::Auto;
    case CanvasFontKerning::Normal:
        return Kerning::Normal;
    case CanvasFontKerning::None:
        return Kerning::NoShift;
    }
    ASSERT_NOT_REACHED();
    return Kerning::Auto;
}

static CanvasFontKerning toCanvasFontKerning(Kerning kerning)
{
    switch (kerning) {
    case Kerning::Auto:
        return CanvasFontKerning::Auto;
    case Kerning::Normal:
        return CanvasFontKerning::Normal;
    case Kerning::NoShift:
        return CanvasFontKerning::None;
    }
    ASSERT_NOT_REACHED();
    return CanvasFontKerning::Auto;
}

static TextRenderingMode toTextRenderingMode(CanvasTextRendering textRendering)
{
    switch (textRendering) {
    case CanvasTextRendering::Auto:
        return TextRenderingMode::Auto;
    case CanvasTextRendering::OptimizeSpeed:
        return TextRenderingMode::OptimizeSpeed;
    case CanvasTextRendering::OptimizeLegibility:
        return TextRenderingMode::OptimizeLegibility;
    case CanvasTextRendering::GeometricPrecision:
        return TextRenderingMode::GeometricPrecision;
    }
    ASSERT_NOT_REACHED();
    return TextRenderingMode::Auto;
}

static CanvasTextRendering toCanvasTextRendering(TextRenderingMode textRenderingMode)
{
    switch (textRenderingMode) {
    case TextRenderingMode::Auto:
        return CanvasTextRendering::Auto;
    case TextRenderingMode::OptimizeSpeed:
        return CanvasTextRendering::OptimizeSpeed;
    case TextRenderingMode::OptimizeLegibility:
        return CanvasTextRendering::OptimizeLegibility;
    case TextRenderingMode::GeometricPrecision:
        return CanvasTextRendering::GeometricPrecision;
    }
    ASSERT_NOT_REACHED();
    return CanvasTextRendering::Auto;
}

CanvasFontKerning CanvasRenderingContext2DBase::State::canvasFontKerning() const
{
    Ref font = this->font;
    if (!font->realized())
        return CanvasFontKerning::Auto;
    return toCanvasFontKerning(font->fontDescription().kerning());
}

CanvasTextRendering CanvasRenderingContext2DBase::State::canvasTextRendering() const
{
    Ref font = this->font;
    if (!font->realized())
        return CanvasTextRendering::Auto;
    return toCanvasTextRendering(font->fontDescription().textRenderingMode());
}

CanvasFontStretch CanvasRenderingContext2DBase::State::canvasFontStretch() const
{
    Ref font = this->font;
    if (!font->realized())
        return CanvasFontStretch::Normal;
    return toCanvasFontStretch(font->fontDescription().width());
}

CanvasFontVariantCaps CanvasRenderingContext2DBase::State::canvasFontVariantCaps() const
{
    Ref font = this->font;
    if (!font->realized())
        return CanvasFontVariantCaps::Normal;
    return toCanvasFontVariantCaps(font->fontDescription().variantCaps());
}

String CanvasRenderingContext2DBase::State::globalCompositeOperationString() const
{
    return compositeOperatorName(globalComposite, globalBlend);
}

String CanvasRenderingContext2DBase::State::shadowColorString() const
{
    return serializationForHTML(shadowColor);
}

Ref<CanvasRenderingContext2DBase::FontProxy> CanvasRenderingContext2DBase::FontProxy::create()
{
    return adoptRef(*new CanvasRenderingContext2DBase::FontProxy());
}

Ref<CanvasRenderingContext2DBase::FontProxy> CanvasRenderingContext2DBase::FontProxy::clone() const
{
    return adoptRef(*new CanvasRenderingContext2DBase::FontProxy(*this));
}

CanvasRenderingContext2DBase::FontProxy::~FontProxy()
{
    if (realized())
        protect(m_font.fontSelector())->unregisterForInvalidationCallbacks(*this);
}

CanvasRenderingContext2DBase::FontProxy::FontProxy(const FontProxy& other)
    : m_font(other.m_font)
{
    if (realized())
        protect(m_font.fontSelector())->registerForInvalidationCallbacks(*this);
}

auto CanvasRenderingContext2DBase::FontProxy::operator=(const FontProxy& other) -> FontProxy&
{
    if (realized())
        protect(m_font.fontSelector())->unregisterForInvalidationCallbacks(*this);

    m_font = other.m_font;

    if (realized())
        protect(m_font.fontSelector())->registerForInvalidationCallbacks(*this);

    return *this;
}

inline void CanvasRenderingContext2DBase::FontProxy::update(FontSelector& selector)
{
    ASSERT(&selector == m_font.fontSelector()); // This is an invariant. We should only ever be registered for callbacks on m_font.m_fonts.m_fontSelector.
    if (realized())
        protect(m_font.fontSelector())->unregisterForInvalidationCallbacks(*this);
    m_font.update(&selector);
    if (realized())
        protect(m_font.fontSelector())->registerForInvalidationCallbacks(*this);
    ASSERT(&selector == m_font.fontSelector());
}

void CanvasRenderingContext2DBase::FontProxy::fontsNeedUpdate(FontSelector& selector)
{
    ASSERT_ARG(selector, &selector == m_font.fontSelector());
    ASSERT(realized());

    update(selector);
}

void CanvasRenderingContext2DBase::FontProxy::initialize(FontSelector& fontSelector, const FontCascade& fontCascade)
{
    // Beware! m_font.fontSelector() might not point to document.fontSelector()!
    ASSERT(fontCascade.fontSelector() == &fontSelector);
    if (realized())
        protect(m_font.fontSelector())->unregisterForInvalidationCallbacks(*this);
    m_font = fontCascade;
    m_font.update(&fontSelector);
    ASSERT(&fontSelector == m_font.fontSelector());
    protect(m_font.fontSelector())->registerForInvalidationCallbacks(*this);
}

void CanvasRenderingContext2DBase::FontProxy::update(NOESCAPE const ScopedLambda<void(FontCascadeDescription&)>& function)
{
    ASSERT(realized());
    RefPtr fontSelector = m_font.fontSelector();
    FontCascadeDescription description = m_font.fontDescription();
    function(description);

    FontCascade font { WTF::move(description), m_font };
    font.update(fontSelector.get());
    initialize(*fontSelector, font);
}

const FontMetrics& CanvasRenderingContext2DBase::FontProxy::metricsOfPrimaryFont() const
{
    return m_font.metricsOfPrimaryFont();
}

const FontCascadeDescription& CanvasRenderingContext2DBase::FontProxy::fontDescription() const
{
    return m_font.fontDescription();
}

float CanvasRenderingContext2DBase::FontProxy::width(const TextRun& textRun, GlyphOverflow* overflow) const
{
    return m_font.width(textRun, overflow);
}

void CanvasRenderingContext2DBase::FontProxy::drawBidiText(GraphicsContext& context, const TextRun& run, const FloatPoint& point, FontCascadeCustomFontNotReadyAction action) const
{
    GlyphPainter::drawBidiText(context, m_font, run, point, action);
}

void CanvasRenderingContext2DBase::realizeSaves()
{
    if (m_unrealizedSaveCount)
        realizeSavesLoop();

    if (m_unrealizedSaveCount) {
        static NeverDestroyed<String> consoleMessage(MAKE_STATIC_STRING_IMPL("CanvasRenderingContext2D.save() has been called without a matching restore() too many times. Ignoring save()."));

        protect(protect(canvasBase())->scriptExecutionContext())->addConsoleMessage(MessageSource::Rendering, MessageLevel::Error, consoleMessage);
    }
}

void CanvasRenderingContext2DBase::realizeSavesLoop()
{
    ASSERT(m_unrealizedSaveCount);
    ASSERT(m_stateStack.size() >= 1);
    // Set the brushes to match the styles before the saves, so that they still match after the restores. Otherwise
    // each draw between repeated save(), fill/stroke...(), restore() would set them again.
    effectiveDrawingContext();
    GraphicsContext* context = drawingContext();
    do {
        if (m_stateStack.size() > MaxSaveCount)
            break;
        m_stateStack.append(state().clone());
        if (context)
            context->save();
    } while (--m_unrealizedSaveCount);
}

void CanvasRenderingContext2DBase::restore()
{
    if (m_unrealizedSaveCount) {
        --m_unrealizedSaveCount;
        return;
    }
    ASSERT(m_stateStack.size() >= 1);
    if (m_stateStack.size() <= 1)
        return;
    if (hasInvertibleTransform())
        m_path.transform(state().transform);
    m_stateStack.removeLast();
    auto& state = this->state();
    m_hasInvertibleTransform = state.transformInverse.has_value();
    if (state.transformInverse.has_value())
        m_path.transform(*state.transformInverse);
    GraphicsContext* c = drawingContext();
    if (!c)
        return;
    c->restore();
    if (m_printRecorder) [[unlikely]]
        m_printRecorder->didRestore();
}

void CanvasRenderingContext2DBase::beginLayer()
{
    // Keep CanvasLayerContextSwitcher from holding the recorder, which can be destroyed while the layer is open.
    stopRecordingForPrinting();
    save();
    realizeSaves();

    if (m_unrealizedSaveCount)
        return;

    RefPtr<Filter> filter;
    if (!state().filter.isNone())
        filter = createFilter(backingStoreBounds());

    modifiableState().targetSwitcher = CanvasLayerContextSwitcher::create(*this, backingStoreBounds(), WTF::move(filter));

    // Reset layer rendering state to its defaults.
    auto& state = modifiableState();
    state.globalAlpha = 1;
    state.globalComposite = CompositeOperator::SourceOver;
    state.globalBlend = BlendMode::Normal;
    state.shadowOffset = { };
    state.shadowBlur = 0;
    state.shadowColor = Color::transparentBlack;
    state.filterString = "none"_s;
    state.filter = Style::Filter { CSS::Keyword::None { } };

    if (auto* c = effectiveDrawingContext()) {
        c->setAlpha(1);
        c->setCompositeOperation(CompositeOperator::SourceOver, BlendMode::Normal);
        c->setDropShadow({ { }, 0, Color::transparentBlack, ShadowRadiusMode::Legacy });
    }
}

void CanvasRenderingContext2DBase::endLayer()
{
    realizeSaves();

    willUpdateEntireContents();

    // The destructor of CanvasLayerContextSwitcher composites the layer to the destination context.
    restore();
}

void CanvasRenderingContext2DBase::setStrokeColorImpl(Color&& color, String&& unparsedColor)
{
    ASSERT(color.isValid());
    if (state().strokeStyle.color() == color)
        return;

    realizeSaves();
    auto& state = modifiableState();
    state.strokeStyle = color;
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedStrokeColor = WTF::move(unparsedColor);
}

void CanvasRenderingContext2DBase::setFillColorImpl(Color&& color, String&& unparsedColor)
{
    ASSERT(color.isValid());
    if (state().fillStyle.color() == color)
        return;

    realizeSaves();
    auto& state = modifiableState();
    state.fillStyle = color;
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedFillColor = WTF::move(unparsedColor);
}

void CanvasRenderingContext2DBase::setLineWidth(double width)
{
    if (!(std::isfinite(width) && width > 0))
        return;
    if (state().lineWidth == width)
        return;
    realizeSaves();
    modifiableState().lineWidth = width;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setStrokeThickness(width);
}

void CanvasRenderingContext2DBase::setLineCap(CanvasLineCap canvasLineCap)
{
    auto lineCap = fromCanvasLineCap(canvasLineCap);
    if (state().lineCap == lineCap)
        return;
    realizeSaves();
    modifiableState().lineCap = lineCap;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setLineCap(lineCap);
}

void CanvasRenderingContext2DBase::setLineCap(const String& stringValue)
{
    CanvasLineCap cap;
    if (stringValue == "butt"_s)
        cap = CanvasLineCap::Butt;
    else if (stringValue == "round"_s)
        cap = CanvasLineCap::Round;
    else if (stringValue == "square"_s)
        cap = CanvasLineCap::Square;
    else
        return;

    setLineCap(cap);
}

void CanvasRenderingContext2DBase::setLineJoin(CanvasLineJoin canvasLineJoin)
{
    auto lineJoin = fromCanvasLineJoin(canvasLineJoin);
    if (state().lineJoin == lineJoin)
        return;
    realizeSaves();
    modifiableState().lineJoin = lineJoin;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setLineJoin(lineJoin);
}

void CanvasRenderingContext2DBase::setLineJoin(const String& stringValue)
{
    CanvasLineJoin join;
    if (stringValue == "round"_s)
        join = CanvasLineJoin::Round;
    else if (stringValue == "bevel"_s)
        join = CanvasLineJoin::Bevel;
    else if (stringValue == "miter"_s)
        join = CanvasLineJoin::Miter;
    else
        return;

    setLineJoin(join);
}

void CanvasRenderingContext2DBase::setMiterLimit(double limit)
{
    if (!(std::isfinite(limit) && limit > 0))
        return;
    if (state().miterLimit == limit)
        return;
    realizeSaves();
    modifiableState().miterLimit = limit;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setMiterLimit(limit);
}

void CanvasRenderingContext2DBase::setShadowOffsetX(float x)
{
    if (!std::isfinite(x))
        return;
    if (state().shadowOffset.width() == x)
        return;
    realizeSaves();
    modifiableState().shadowOffset.setWidth(x);
    applyShadow();
}

void CanvasRenderingContext2DBase::setShadowOffsetY(float y)
{
    if (!std::isfinite(y))
        return;
    if (state().shadowOffset.height() == y)
        return;
    realizeSaves();
    modifiableState().shadowOffset.setHeight(y);
    applyShadow();
}

void CanvasRenderingContext2DBase::setShadowBlur(float blur)
{
    if (!(std::isfinite(blur) && blur >= 0))
        return;
    if (state().shadowBlur == blur)
        return;
    realizeSaves();
    modifiableState().shadowBlur = blur;
    applyShadow();
}

void CanvasRenderingContext2DBase::setShadowColor(const String& colorString)
{
    Color color = parseColor(colorString, protect(canvasBase())).color();
    if (!color.isValid())
        return;
    if (state().shadowColor == color)
        return;
    realizeSaves();
    modifiableState().shadowColor = color;
    applyShadow();
}

NODELETE static bool lineDashSequenceIsValid(std::span<const double> dash)
{
    for (size_t i = 0; i < dash.size(); i++) {
        if (!std::isfinite(dash[i]) || dash[i] < 0)
            return false;
    }
    return true;
}

void CanvasRenderingContext2DBase::setLineDash(const Vector<double>& dash)
{
    if (!lineDashSequenceIsValid(dash))
        return;

    realizeSaves();
    auto& state = modifiableState();
    state.lineDash = dash;
    // Spec requires the concatenation of two copies the dash list when the
    // number of elements is odd
    if (dash.size() % 2)
        state.lineDash.appendVector(dash);

    applyLineDash();
}

void CanvasRenderingContext2DBase::setWebkitLineDash(const Vector<double>& dash)
{
    if (!lineDashSequenceIsValid(dash))
        return;

    realizeSaves();
    modifiableState().lineDash = dash;

    applyLineDash();
}

void CanvasRenderingContext2DBase::setLineDashOffset(double offset)
{
    if (!std::isfinite(offset) || state().lineDashOffset == offset)
        return;

    realizeSaves();
    modifiableState().lineDashOffset = offset;
    applyLineDash();
}

void CanvasRenderingContext2DBase::applyLineDash() const
{
    GraphicsContext* c = effectiveDrawingContextNoSync();
    if (!c)
        return;
    auto& state = this->state();
    DashArray convertedLineDash(state.lineDash.size());
    for (size_t i = 0; i < state.lineDash.size(); ++i)
        convertedLineDash[i] = static_cast<DashArrayElement>(state.lineDash[i]);
    c->setLineDash(convertedLineDash, state.lineDashOffset);
}

// Sets the brushes to match the styles. The setters of the styles and CanvasGradient::addColorStop() and
// CanvasPattern::setTransform() leave the brushes as they are, and the context may also hold older brushes after
// restore(). The version is only recorded without a target switcher. A switcher's context lives only during a draw
// or a layer, and the base context can be restored when the switcher ends: TransparencyLayerContextSwitcher draws
// into the base context between a save() and a restore(). The version is recorded without realizeSaves(), because
// unrealized saves share both the state and the drawing context state with the level below.
GraphicsContext* CanvasRenderingContext2DBase::effectiveDrawingContextSync()
{
    auto* context = effectiveDrawingContextNoSync();
    if (!context)
        return nullptr;
    const auto& fillStyle = state().fillStyle;
    if (RefPtr canvasGradient = fillStyle.canvasGradient()) {
        if (Ref gradient = canvasGradient->gradient(); context->fillGradient() != gradient.ptr())
            context->setFillGradient(WTF::move(gradient));
    } else if (RefPtr canvasPattern = fillStyle.canvasPattern()) {
        if (Ref pattern = canvasPattern->pattern(); context->fillPattern() != pattern.ptr())
            context->setFillPattern(WTF::move(pattern));
    } else
        context->setFillColor(fillStyle.color());
    const auto& strokeStyle = state().strokeStyle;
    if (RefPtr canvasGradient = strokeStyle.canvasGradient()) {
        if (Ref gradient = canvasGradient->gradient(); context->strokeGradient() != gradient.ptr())
            context->setStrokeGradient(WTF::move(gradient));
    } else if (RefPtr canvasPattern = strokeStyle.canvasPattern()) {
        if (Ref pattern = canvasPattern->pattern(); context->strokePattern() != pattern.ptr())
            context->setStrokePattern(WTF::move(pattern));
    } else
        context->setStrokeColor(strokeStyle.color());
    if (!state().targetSwitcher)
        m_stateStack.last().drawingContextStyleVersion = CanvasStyle::gradientPatternVersion();
    return context;
}

RefPtr<CanvasLayerContextSwitcher> CanvasRenderingContext2DBase::setTargetSwitcherForDraw(RefPtr<CanvasLayerContextSwitcher>&& targetSwitcher)
{
    return std::exchange(m_stateStack.last().targetSwitcher, WTF::move(targetSwitcher));
}

void CanvasRenderingContext2DBase::setGlobalAlpha(double alpha)
{
    if (!(alpha >= 0 && alpha <= 1))
        return;
    if (state().globalAlpha == alpha)
        return;
    realizeSaves();
    modifiableState().globalAlpha = alpha;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setAlpha(alpha);
}

void CanvasRenderingContext2DBase::setGlobalCompositeOperation(const String& operation)
{
    CompositeOperator op = CompositeOperator::SourceOver;
    BlendMode blendMode = BlendMode::Normal;
    if (!parseCompositeAndBlendOperator(operation, op, blendMode))
        return;
    if ((state().globalComposite == op) && (state().globalBlend == blendMode))
        return;
    realizeSaves();
    modifiableState().globalComposite = op;
    modifiableState().globalBlend = blendMode;
    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return;
    c->setCompositeOperation(op, blendMode);
}

void CanvasRenderingContext2DBase::setFilterString(const String& filterString)
{
    if (state().filterString == filterString)
        return;

    // Spec: context.filter = "" should leave the current filter unchanged.
    if (filterString.isEmpty())
        return;

    // Spec: context.filter = null or context.filter = undefined should leave the current filter unchanged.
    if (filterString == "null"_s || filterString == "undefined"_s)
        return;

    auto filter = setFilterStringWithoutUpdatingStyle(filterString);
    if (!filter)
        return;

    realizeSaves();

    // Spec: context.filter = "none" filters will be disabled for the context.
    // Spec: Only parseable inputs should change the current filter.
    modifiableState().filterString = filterString;
    modifiableState().filter = WTF::move(*filter);
}

void CanvasRenderingContext2DBase::scale(double sx, double sy)
{
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    if (!std::isfinite(sx) || !std::isfinite(sy))
        return;
    float floatX = clampToFloat(sx);
    float floatY = clampToFloat(sy);
    AffineTransform newTransform = state().transform;
    newTransform.scaleNonUniform(floatX, floatY);
    if (state().transform == newTransform)
        return;

    realizeSaves();
    updateStateTransform(newTransform);
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    if (auto* c = effectiveDrawingContext())
        c->scale(FloatSize(floatX, floatY));
    m_path.transform(AffineTransform().scaleNonUniform(1.0 / floatX, 1.0 / floatY));
}

void CanvasRenderingContext2DBase::rotate(double angleInRadians)
{
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    if (!std::isfinite(angleInRadians))
        return;

    AffineTransform newTransform = state().transform;
    newTransform.rotateRadians(angleInRadians);
    if (state().transform == newTransform)
        return;

    realizeSaves();
    updateStateTransform(newTransform); // Rotate never causes non-invertible matrices.
    if (auto* c = effectiveDrawingContext())
        c->rotate(angleInRadians);
    m_path.transform(AffineTransform().rotateRadians(-angleInRadians));
}

void CanvasRenderingContext2DBase::translate(double tx, double ty)
{
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    if (!std::isfinite(tx) || !std::isfinite(ty))
        return;

    AffineTransform newTransform = state().transform;
    newTransform.translate(tx, ty);
    if (state().transform == newTransform)
        return;

    realizeSaves();
    updateStateTransform(newTransform);
    // Translate may end up making infinities which are non-invertible.
    if (!hasInvertibleTransform()) [[unlikely]]
        return;
    if (auto* c = effectiveDrawingContext())
        c->translate(tx, ty);
    m_path.transform(AffineTransform().translate(-tx, -ty));
}

void CanvasRenderingContext2DBase::transform(double m11, double m12, double m21, double m22, double dx, double dy)
{
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    if (!std::isfinite(m11) || !std::isfinite(m21) || !std::isfinite(dx) || !std::isfinite(m12) || !std::isfinite(m22) || !std::isfinite(dy))
        return;

    AffineTransform transform(m11, m12, m21, m22, dx, dy);
    AffineTransform newTransform = state().transform * transform;
    if (state().transform == newTransform)
        return;

    realizeSaves();
    updateStateTransform(newTransform);
    if (!hasInvertibleTransform()) [[unlikely]]
        return;
    if (auto* c = effectiveDrawingContext())
        c->concatCTM(transform); // Note: concat with the incoming transform, not the full transform (newTransform).
    auto inverse = transform.inverse();
    ASSERT(inverse);
    if (inverse)
        m_path.transform(*inverse);
}

Ref<DOMMatrix> CanvasRenderingContext2DBase::getTransform() const
{
    return DOMMatrix::create(state().transform.toTransformationMatrix(), DOMMatrixReadOnly::Is2D::Yes);
}

void CanvasRenderingContext2DBase::setTransform(double m11, double m12, double m21, double m22, double dx, double dy)
{
    if (!std::isfinite(m11) || !std::isfinite(m21) || !std::isfinite(dx) || !std::isfinite(m12) || !std::isfinite(m22) || !std::isfinite(dy))
        return;

    resetTransform();
    transform(m11, m12, m21, m22, dx, dy);
}

ExceptionOr<void> CanvasRenderingContext2DBase::setTransform(DOMMatrix2DInit&& matrixInit)
{
    auto transform = DOMMatrixReadOnly::toAffineTransform(matrixInit);
    if (transform.hasException())
        return transform.releaseException();

    auto matrix = transform.releaseReturnValue();
    setTransform(matrix.a(), matrix.b(), matrix.c(), matrix.d(), matrix.e(), matrix.f());
    return { };
}

void CanvasRenderingContext2DBase::resetTransform()
{
    if (hasInvertibleTransform())
        m_path.transform(state().transform);

    realizeSaves();

    if (auto* c = effectiveDrawingContext())
        c->setCTM(baseTransform());
    updateStateTransform({ });
}

void CanvasRenderingContext2DBase::setStrokeColor(String&& colorString, std::optional<float> alpha)
{
    if (alpha) {
        if (std::isnan(*alpha))
            return;

        auto color = parseColorWithOverrideAlpha(colorString, alpha.value(), protect(canvasBase()));
        if (!color.isValid())
            return;
        setStrokeColorImpl(WTF::move(color));
        return;
    }

    if (colorString == state().unparsedStrokeColor)
        return;

    auto parsedColor = parseColor(colorString, protect(canvasBase()));
    if (!parsedColor.color().isValid())
        return;

    if (!parsedColor.isCacheable())
        colorString = WTF::nullString();

    setStrokeColorImpl(WTF::move(parsedColor).color(), WTF::move(colorString));
}

void CanvasRenderingContext2DBase::setStrokeColor(float grayLevel, float alpha)
{
    if (std::isnan(grayLevel) || std::isnan(alpha))
        return;

    setStrokeColorImpl(convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(grayLevel, grayLevel, grayLevel, alpha)));
}

void CanvasRenderingContext2DBase::setStrokeColor(float r, float g, float b, float a)
{
    if (std::isnan(r) || std::isnan(g) || std::isnan(b)  || std::isnan(a))
        return;

    setStrokeColorImpl(convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(r, g, b, a)));
}

void CanvasRenderingContext2DBase::setFillColor(String&& colorString, std::optional<float> alpha)
{
    if (alpha) {
        if (std::isnan(*alpha))
            return;
        auto color = parseColorWithOverrideAlpha(colorString, alpha.value(), protect(canvasBase()));
        if (!color.isValid())
            return;
        setFillColorImpl(WTF::move(color));
        return;
    }

    if (colorString == state().unparsedFillColor)
        return;

    auto parsedColor = parseColor(colorString, protect(canvasBase()));
    if (!parsedColor.color().isValid())
        return;

    if (!parsedColor.isCacheable())
        colorString = WTF::nullString();

    setFillColorImpl(WTF::move(parsedColor).color(), WTF::move(colorString));
}

void CanvasRenderingContext2DBase::setFillColor(float grayLevel, float alpha)
{
    if (std::isnan(grayLevel) || std::isnan(alpha))
        return;

    setFillColorImpl(convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(grayLevel, grayLevel, grayLevel, alpha)));
}

void CanvasRenderingContext2DBase::setFillColor(float r, float g, float b, float a)
{
    if (std::isnan(r) || std::isnan(g) || std::isnan(b)  || std::isnan(a))
        return;

    setFillColorImpl(convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(r, g, b, a)));
}

void CanvasRenderingContext2DBase::beginPath()
{
    m_path.clear();
}

NODELETE static bool validateRectForCanvas(double& x, double& y, double& width, double& height)
{
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) || !std::isfinite(height))
        return false;

    if (!width && !height)
        return false;

    if (width < 0) {
        width = -width;
        x -= width;
    }

    if (height < 0) {
        height = -height;
        y -= height;
    }

    return true;
}

NODELETE static bool isFullCanvasCompositeMode(CompositeOperator op)
{
    // See 4.8.11.1.3 Compositing
    // CompositeOperator::SourceAtop and CompositeOperator::DestinationOut are not listed here as the platforms already
    // implement the specification's behavior.
    return op == CompositeOperator::SourceIn || op == CompositeOperator::SourceOut || op == CompositeOperator::DestinationIn || op == CompositeOperator::DestinationAtop;
}

NODELETE static WindRule toWindRule(CanvasFillRule rule)
{
    return rule == CanvasFillRule::Nonzero ? WindRule::NonZero : WindRule::EvenOdd;
}

void CanvasRenderingContext2DBase::fill(CanvasFillRule windingRule)
{
    fillInternal(m_path, windingRule);
}

void CanvasRenderingContext2DBase::stroke()
{
    strokeInternal(m_path);
}

void CanvasRenderingContext2DBase::clip(CanvasFillRule windingRule)
{
    clipInternal(m_path, windingRule);
}

void CanvasRenderingContext2DBase::fill(Path2D& path, CanvasFillRule windingRule)
{
    fillInternal(path.path(), windingRule);
}

void CanvasRenderingContext2DBase::stroke(Path2D& path)
{
    strokeInternal(path.path());
}

void CanvasRenderingContext2DBase::clip(Path2D& path, CanvasFillRule windingRule)
{
    clipInternal(path.path(), windingRule);
}

static inline IntRect computeImageDataRect(const ImageBuffer& buffer, IntSize sourceSize, IntRect& destRect, IntPoint destOffset)
{
    destRect.intersect(IntRect { { }, sourceSize });
    destRect.moveBy(destOffset);
    destRect.intersect(IntRect { { }, buffer.truncatedLogicalSize() });
    if (destRect.isEmpty())
        return destRect;
    IntRect sourceRect { destRect };
    sourceRect.moveBy(-destOffset);
    sourceRect.intersect(IntRect { { }, sourceSize });
    return sourceRect;
}

void CanvasRenderingContext2DBase::fillInternal(const Path& path, CanvasFillRule windingRule)
{
    std::unique_ptr<CanvasFilterContextSwitcher> targetSwitcher;
    if (!state().filter.isNone())
        targetSwitcher = CanvasFilterContextSwitcher::create(*this, path.fastBoundingRect());

    auto* c = effectiveDrawingContext();
    if (!c)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    // If gradient size is zero, then paint nothing.
    RefPtr gradient = c->fillGradient();
    if (gradient && gradient->isZeroSize())
        return;

    if (path.isEmpty())
        return;

    auto savedFillRule = c->fillRule();
    c->setFillRule(toWindRule(windingRule));

    if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents();
        beginCompositeLayer();
        c->fillPath(path);
        endCompositeLayer();
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        c->fillPath(path);
    } else {
#if !USE(COORDINATED_GRAPHICS)
        if (isEntireBackingStoreDirty())
            willUpdateContents(*c, std::nullopt);
        else
#endif
            willUpdateContents(*c, targetSwitcher ? targetSwitcher->expandedBounds() : path.fastBoundingRect());
        c->fillPath(path);
    }

    c->setFillRule(savedFillRule);
}

void CanvasRenderingContext2DBase::strokeInternal(const Path& path)
{
    std::unique_ptr<CanvasFilterContextSwitcher> targetSwitcher;
    if (!state().filter.isNone())
        targetSwitcher = CanvasFilterContextSwitcher::create(*this, inflatedStrokeRect(path.fastBoundingRect()));

    auto* c = effectiveDrawingContext();
    if (!c)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    // If gradient size is zero, then paint nothing.
    if (SUPPRESS_UNCOUNTED_LOCAL auto* gradient = c->strokeGradient(); gradient && gradient->isZeroSize())
        return;

    if (path.isEmpty())
        return;

    if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents();
        beginCompositeLayer();
        c->strokePath(path);
        endCompositeLayer();
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        c->strokePath(path);
    } else {
#if !USE(COORDINATED_GRAPHICS)
        if (isEntireBackingStoreDirty())
            willUpdateContents(*c, std::nullopt);
        else
#endif
            willUpdateContents(*c, targetSwitcher ? targetSwitcher->expandedBounds() : inflatedStrokeRect(path.fastBoundingRect()));
        c->strokePath(path);
    }
}

void CanvasRenderingContext2DBase::clipInternal(const Path& path, CanvasFillRule windingRule)
{
    auto* c = effectiveDrawingContext();
    if (!c)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    realizeSaves();
    c->clipPath(path, toWindRule(windingRule));
    modifiableState().hasClip = true;
}

void CanvasRenderingContext2DBase::beginCompositeLayer()
{
#if !USE(CAIRO)
    auto* context = effectiveDrawingContext();
    context->beginTransparencyLayer(state().globalComposite, state().globalBlend);
#endif
}

void CanvasRenderingContext2DBase::endCompositeLayer()
{
#if !USE(CAIRO)
    auto* context = effectiveDrawingContext();
    context->endTransparencyLayer();
#endif
}

bool CanvasRenderingContext2DBase::isPointInPath(double x, double y, CanvasFillRule windingRule)
{
    return isPointInPathInternal(m_path, x, y, windingRule);
}

bool CanvasRenderingContext2DBase::isPointInStroke(double x, double y)
{
    return isPointInStrokeInternal(m_path, x, y);
}

bool CanvasRenderingContext2DBase::isPointInPath(Path2D& path, double x, double y, CanvasFillRule windingRule)
{
    return isPointInPathInternal(path.path(), x, y, windingRule);
}

bool CanvasRenderingContext2DBase::isPointInStroke(Path2D& path, double x, double y)
{
    return isPointInStrokeInternal(path.path(), x, y);
}

bool CanvasRenderingContext2DBase::isPointInPathInternal(const Path& path, double x, double y, CanvasFillRule windingRule)
{
    if (!std::isfinite(x) || !std::isfinite(y))
        return false;

    if (!hasInvertibleTransform()) [[unlikely]]
        return false;

    auto& state = this->state();
    auto transformedPoint = valueOrDefault(state.transform.inverse()).mapPoint(FloatPoint(x, y));
    ASSERT(std::isfinite(transformedPoint.x()) && std::isfinite(transformedPoint.y()));

    return path.contains(transformedPoint, toWindRule(windingRule));
}

bool CanvasRenderingContext2DBase::isPointInStrokeInternal(const Path& path, double x, double y)
{
    if (!std::isfinite(x) || !std::isfinite(y))
        return false;

    if (!hasInvertibleTransform()) [[unlikely]]
        return false;

    auto& state = this->state();
    auto transformedPoint = valueOrDefault(state.transform.inverse()).mapPoint(FloatPoint(x, y));
    ASSERT(std::isfinite(transformedPoint.x()) && std::isfinite(transformedPoint.y()));

    return path.strokeContains(transformedPoint, [&state] (GraphicsContext& context) {
        context.setStrokeThickness(state.lineWidth);
        context.setLineCap(state.lineCap);
        context.setLineJoin(state.lineJoin);
        context.setMiterLimit(state.miterLimit);
        auto& lineDash = state.lineDash;
        DashArray convertedLineDash(lineDash.size());
        for (size_t i = 0; i < lineDash.size(); ++i)
            convertedLineDash[i] = static_cast<DashArrayElement>(lineDash[i]);
        context.setLineDash(convertedLineDash, state.lineDashOffset);
    });
}

void CanvasRenderingContext2DBase::clearRect(double x, double y, double width, double height)
{
    if (!validateRectForCanvas(x, y, width, height))
        return;
    auto* context = effectiveDrawingContext();
    if (!context)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;
    FloatRect rect(x, y, width, height);

    willUpdateContents(rect, defaultWillUpdateContentsOptionsWithoutPostProcessing());

    bool saved = false;
    if (shouldDrawShadows()) {
        context->save();
        saved = true;
        context->setDropShadow({ FloatSize(), 0, Color::transparentBlack, ShadowRadiusMode::Legacy });
    }
    if (state().globalAlpha != 1) {
        if (!saved) {
            context->save();
            saved = true;
        }
        context->setAlpha(1);
    }
    if (state().globalComposite != CompositeOperator::SourceOver) {
        if (!saved) {
            context->save();
            saved = true;
        }
        context->setCompositeOperation(CompositeOperator::SourceOver);
    }
    context->clearRect(rect);
    if (saved)
        context->restore();

    if (rectContainsCanvas(rect)) {
        if (shouldRecordForPrinting()) [[unlikely]]
            startRecordingForPrinting();
        else
            stopRecordingForPrinting();
    }
}

void CanvasRenderingContext2DBase::fillRect(double x, double y, double width, double height)
{
    if (!validateRectForCanvas(x, y, width, height))
        return;

    FloatRect rect(x, y, width, height);

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, rect);

    auto* c = effectiveDrawingContext();
    if (!c)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;

    // from the HTML5 Canvas spec:
    // If x0 = x1 and y0 = y1, then the linear gradient must paint nothing
    // If x0 = x1 and y0 = y1 and r0 = r1, then the radial gradient must paint nothing
    RefPtr gradient = c->fillGradient();
    if (gradient && gradient->isZeroSize())
        return;

    if (rectContainsCanvas(rect)) {
        willUpdateEntireContents();
#if USE(SKIA)
        const bool needsCompositeLayer = shouldDrawShadows() && isFullCanvasCompositeMode(state().globalComposite);
        if (needsCompositeLayer)
            beginCompositeLayer();
#endif
        c->fillRect(rect);
#if USE(SKIA)
        if (needsCompositeLayer)
            endCompositeLayer();
#endif
    } else if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents();
        beginCompositeLayer();
        c->fillRect(rect);
        endCompositeLayer();
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        c->fillRect(rect);
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : rect);
        c->fillRect(rect);
    }
}

void CanvasRenderingContext2DBase::strokeRect(double x, double y, double width, double height)
{
    if (!validateRectForCanvas(x, y, width, height))
        return;

    FloatRect rect(x, y, width, height);
    FloatRect inflatedStrokeRect = rect;
    inflatedStrokeRect.inflate(state().lineWidth / 2);

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, inflatedStrokeRect);

    auto* c = effectiveDrawingContext();
    if (!c)
        return;
    if (!hasInvertibleTransform()) [[unlikely]]
        return;
    if (!(state().lineWidth >= 0))
        return;

    // If gradient size is zero, then paint nothing.
    RefPtr gradient = c->strokeGradient();
    if (gradient && gradient->isZeroSize())
        return;

    if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents();
        beginCompositeLayer();
        c->strokeRect(rect, state().lineWidth);
        endCompositeLayer();
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        c->strokeRect(rect, state().lineWidth);
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : inflatedStrokeRect);
        c->strokeRect(rect, state().lineWidth);
    }
}

void CanvasRenderingContext2DBase::setShadow(float width, float height, float blur, const String& colorString, std::optional<float> alpha)
{
    if (alpha && std::isnan(*alpha))
        return;

    Color color = Color::transparentBlack;
    if (!colorString.isNull()) {
        color = parseColor(colorString, protect(canvasBase())).color();
        if (!color.isValid())
            return;
    }
    setShadow(FloatSize(width, height), blur, color.colorWithAlpha(alpha));
}

void CanvasRenderingContext2DBase::setShadow(float width, float height, float blur, float grayLevel, float alpha)
{
    if (std::isnan(grayLevel) || std::isnan(alpha))
        return;

    setShadow(FloatSize(width, height), blur, convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(grayLevel, grayLevel, grayLevel, alpha)));
}

void CanvasRenderingContext2DBase::setShadow(float width, float height, float blur, float r, float g, float b, float a)
{
    if (std::isnan(r) || std::isnan(g) || std::isnan(b)  || std::isnan(a))
        return;

    setShadow(FloatSize(width, height), blur, convertColor<SRGBA<uint8_t>>(makeFromComponentsClamping<SRGBA<float>>(r, g, b, a)));
}

void CanvasRenderingContext2DBase::clearShadow()
{
    setShadow(FloatSize(), 0, Color::transparentBlack);
}

void CanvasRenderingContext2DBase::setShadow(const FloatSize& offset, float blur, const Color& color)
{
    if (state().shadowOffset == offset && state().shadowBlur == blur && state().shadowColor == color)
        return;
    bool wasDrawingShadows = shouldDrawShadows();
    realizeSaves();
    modifiableState().shadowOffset = offset;
    modifiableState().shadowBlur = blur;
    modifiableState().shadowColor = color;
    if (!wasDrawingShadows && !shouldDrawShadows())
        return;
    applyShadow();
}

void CanvasRenderingContext2DBase::applyShadow()
{
    auto* c = effectiveDrawingContext();
    if (!c)
        return;

    if (shouldDrawShadows()) {
        auto shadowOffset = c->platformShadowOffset(state().shadowOffset);
        c->setDropShadow({ shadowOffset, state().shadowBlur, state().shadowColor, ShadowRadiusMode::Legacy });
    } else
        c->setDropShadow({ { }, 0, Color::transparentBlack, ShadowRadiusMode::Legacy });
}

bool CanvasRenderingContext2DBase::shouldDrawShadows() const
{
    return state().shadowColor.isVisible() && (state().shadowBlur || !state().shadowOffset.isZero());
}

static ConcreteObjectSize imageElementSize(auto& element, FloatSize outputBitmapSize, ApplyImageDevicePixelRatio applyImageDevicePixelRatio)
{
    RefPtr cachedImage = element.cachedImage();
    RefPtr image = cachedImage && cachedImage->hasImage() ? cachedImage->image() : nullptr;
    if (!image)
        return ConcreteObjectSize::zero();

    // Source rectangles are in image pixels, destination rectangles in CSS pixels.
    auto density = applyImageDevicePixelRatio == ApplyImageDevicePixelRatio::Yes ? element.currentPixelDensity() : 1;
    return CanvasDrawImageSizing { outputBitmapSize, density }.resolve(image->naturalDimensions(element.renditionOptionsForSourceImage(), element.orientationForSourceImage()));
}

static ConcreteObjectSize size(HTMLImageElement& element, FloatSize outputBitmapSize, ApplyImageDevicePixelRatio applyImageDevicePixelRatio = ApplyImageDevicePixelRatio::No)
{
    return imageElementSize(element, outputBitmapSize, applyImageDevicePixelRatio);
}

static ConcreteObjectSize size(SVGImageElement& element, FloatSize outputBitmapSize, ApplyImageDevicePixelRatio applyImageDevicePixelRatio = ApplyImageDevicePixelRatio::No)
{
    return imageElementSize(element, outputBitmapSize, applyImageDevicePixelRatio);
}

NODELETE static inline FloatSize size(CanvasBase& canvas)
{
    return canvas.size();
}

static inline FloatSize size(ImageBitmap& imageBitmap)
{
    return FloatSize { static_cast<float>(imageBitmap.width()), static_cast<float>(imageBitmap.height()) };
}

static inline FloatSize size(CanvasElementImageSource& source)
{
    return WTF::switchOn(source,
        [&](Ref<Element>& element) -> FloatSize {
            if (CheckedPtr renderer = element->renderer()) {
                auto boundingRect = renderer->absoluteBoundingBoxRect();

                // Cancel out the element's canvasTransform so the size reflects
                // the renderer before it was drawn.
                if (auto inverseCanvasTransform = renderer->inverseCanvasTransform())
                    boundingRect = inverseCanvasTransform->mapRect(boundingRect);
                return boundingRect.size();
            }
            return FloatSize();
        },
        [&](Ref<CanvasElementImage>& elementImage) {
            return elementImage->size();
        }
    );
}

#if ENABLE(VIDEO)

static inline FloatSize size(HTMLVideoElement& video)
{
    RefPtr player = video.player();
    if (!player)
        return { };
    return player->naturalSize();
}

#endif

// A CSS image has no element, so no orientation or density.
static inline ConcreteObjectSize size(CSSStyleImageValue& image, FloatSize outputBitmapSize)
{
    RefPtr cachedImage = image.image();
    if (!cachedImage)
        return ConcreteObjectSize::zero();

    RefPtr sourceImage = cachedImage->hasImage() ? cachedImage->image() : nullptr;
    if (!sourceImage)
        return ConcreteObjectSize::zero();
    return CanvasDrawImageSizing { outputBitmapSize }.resolve(sourceImage->naturalDimensions(image.renditionOptionsForSourceImage()));
}

#if ENABLE(WEB_CODECS)
NODELETE static inline FloatSize size(const WebCodecsVideoFrame& frame)
{
    return FloatSize { static_cast<float>(frame.displayWidth()), static_cast<float>(frame.displayHeight()) };
}
#endif

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(CanvasImageSource&& image, float dx, float dy)
{
    return WTF::switchOn(image,
        [&](Ref<HTMLImageElement>& imageElement) -> ExceptionOr<void> {
            auto destRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::Yes).size();
            auto sourceRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::No).size();
            return this->drawImage(imageElement, FloatRect { 0, 0, sourceRectSize.width(), sourceRectSize.height() }, FloatRect { dx, dy, destRectSize.width(), destRectSize.height() });
        },
        [&](Ref<SVGImageElement>& imageElement) -> ExceptionOr<void> {
            auto destRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::Yes).size();
            auto sourceRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::No).size();
            return this->drawImage(imageElement, FloatRect { 0, 0, sourceRectSize.width(), sourceRectSize.height() }, FloatRect { dx, dy, destRectSize.width(), destRectSize.height() });
        },
        [&](Ref<CSSStyleImageValue>& cssImage) -> ExceptionOr<void> {
            auto imageSize = size(cssImage, FloatSize { canvasBase().size() }).size();
            return this->drawImage(cssImage, FloatRect { 0, 0, imageSize.width(), imageSize.height() }, FloatRect { dx, dy, imageSize.width(), imageSize.height() });
        },
        [&](auto& element) -> ExceptionOr<void> {
            FloatSize elementSize = size(element);
            return this->drawImage(element, FloatRect { 0, 0, elementSize.width(), elementSize.height() }, FloatRect { dx, dy, elementSize.width(), elementSize.height() });
        }
    );
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(CanvasImageSource&& image, float dx, float dy, float dw, float dh)
{
    return WTF::switchOn(image,
        [&](Ref<HTMLImageElement>& imageElement) -> ExceptionOr<void> {
            auto sourceRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::No).size();
            return this->drawImage(imageElement, FloatRect { 0, 0, sourceRectSize.width(), sourceRectSize.height() }, FloatRect { dx, dy, dw, dh });
        },
        [&](Ref<SVGImageElement>& imageElement) -> ExceptionOr<void> {
            auto sourceRectSize = size(imageElement, FloatSize { canvasBase().size() }, ApplyImageDevicePixelRatio::No).size();
            return this->drawImage(imageElement, FloatRect { 0, 0, sourceRectSize.width(), sourceRectSize.height() }, FloatRect { dx, dy, dw, dh });
        },
        [&](Ref<CSSStyleImageValue>& cssImage) -> ExceptionOr<void> {
            auto imageSize = size(cssImage, FloatSize { canvasBase().size() }).size();
            return this->drawImage(cssImage, FloatRect { 0, 0, imageSize.width(), imageSize.height() }, FloatRect { dx, dy, dw, dh });
        },
        [&](auto& element) -> ExceptionOr<void> {
            FloatSize elementSize = size(element);
            return this->drawImage(element, FloatRect { 0, 0, elementSize.width(), elementSize.height() }, FloatRect { dx, dy, dw, dh });
        }
    );
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(CanvasImageSource&& image, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh)
{
    return WTF::switchOn(image,
        [&](auto& element) -> ExceptionOr<void> {
            return this->drawImage(element, FloatRect { sx, sy, sw, sh }, FloatRect { dx, dy, dw, dh });
        }
    );
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(HTMLImageElement& imageElement, const FloatRect& srcRect, const FloatRect& dstRect)
{
    return drawImage(imageElement, srcRect, dstRect, state().globalComposite, state().globalBlend);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(HTMLImageElement& imageElement, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator& op, const BlendMode& blendMode)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageElement);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    auto drawableImage = imageElement.drawableImageForSourceImage(CanvasDrawImageSizing { FloatSize { canvasBase().size() } });
    if (!drawableImage)
        return { };

    auto result = drawImage(protect(imageElement.document()).get(), *drawableImage, srcRect, dstRect, op, blendMode);

    if (!result.hasException())
        checkOrigin(&imageElement);
    return result;
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(SVGImageElement& imageElement, const FloatRect& srcRect, const FloatRect& dstRect)
{
    return drawImage(imageElement, srcRect, dstRect, state().globalComposite, state().globalBlend);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(SVGImageElement& imageElement, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator& op, const BlendMode& blendMode)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageElement);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    auto drawableImage = imageElement.drawableImageForSourceImage(CanvasDrawImageSizing { FloatSize { canvasBase().size() } });
    if (!drawableImage)
        return { };

    auto result = drawImage(protect(imageElement.document()).get(), *drawableImage, srcRect, dstRect, op, blendMode);

    if (!result.hasException())
        checkOrigin(&imageElement);
    return result;
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(CSSStyleImageValue& image, const FloatRect& srcRect, const FloatRect& dstRect)
{
    RefPtr imageDocument = image.document();
    auto drawableImage = image.drawableImage(CanvasDrawImageSizing { FloatSize { canvasBase().size() } });
    if (!imageDocument || !drawableImage)
        return { };

    auto result = drawImage(*imageDocument, *drawableImage, srcRect, dstRect, state().globalComposite, state().globalBlend);

    if (!result.hasException())
        checkOrigin(image);
    return result;
}

#if ENABLE(WEB_CODECS)
ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(WebCodecsVideoFrame& frame, const FloatRect&, const FloatRect& dstRect)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(frame);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    auto* context = effectiveDrawingContext();
    if (!context)
        return { };
    if (!hasInvertibleTransform()) [[unlikely]]
        return { };

    RefPtr scriptContext = protect(canvasBase())->scriptExecutionContext();
    if (!scriptContext)
        return { };

    RefPtr internalFrame = frame.internalFrameForRendering(*scriptContext);
    if (!internalFrame)
        return { };

    auto normalizedDstRect = normalizeRect(dstRect);
    auto compositeOperator = state().globalComposite;

    RasterDrawingOptions options = {
        internalFrame->orientation(),
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        (canStoreEDRContent() && usesITUR2100TF(internalFrame->colorSpace())) ? DrawsHDRContent::Yes : DrawsHDRContent::No,
#endif
        compositeOperator,
        state().globalBlend
    };

    auto draw = [&](GraphicsContext& drawingContext, const FloatRect& destination, RasterDrawingOptions drawingOptions) {
        // FIXME: Add support for srcRect
        drawingContext.drawVideoFrame(*internalFrame, destination, ShouldDiscardAlpha::No, drawingOptions);
    };

    // FIXME: Can we avoid post-processing in any cases?
    if (rectContainsCanvas(normalizedDstRect)) {
        willUpdateEntireContents();
        draw(*context, normalizedDstRect, options);
    } else if (isFullCanvasCompositeMode(compositeOperator)) {
        willUpdateEntireContents();
        fullCanvasCompositedDraw(normalizedDstRect, compositeOperator, [&](GraphicsContext& bufferContext, const FloatRect& destination) {
            draw(bufferContext, destination, { options, CompositeOperator::SourceOver, BlendMode::Normal });
        });
    } else if (compositeOperator == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        draw(*context, normalizedDstRect, options);
    } else {
        willUpdateContents(normalizedDstRect);
        draw(*context, normalizedDstRect, options);
    }

    return { };
}
#endif

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(Document& document, const DrawableImage& drawableImage, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator& op, const BlendMode& blendMode)
{
    if (!std::isfinite(dstRect.x()) || !std::isfinite(dstRect.y()) || !std::isfinite(dstRect.width()) || !std::isfinite(dstRect.height())
        || !std::isfinite(srcRect.x()) || !std::isfinite(srcRect.y()) || !std::isfinite(srcRect.width()) || !std::isfinite(srcRect.height()))
        return { };

    if (!srcRect.width() || !srcRect.height())
        return { };

    if (!dstRect.width() || !dstRect.height())
        return { };

    auto normalizedSrcRect = normalizeRect(srcRect);
    auto normalizedDstRect = normalizeRect(dstRect);

    if (normalizedSrcRect.isEmpty())
        return { };

    if (normalizedDstRect.isEmpty())
        return { };

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, normalizedDstRect);

    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return { };
    if (!hasInvertibleTransform()) [[unlikely]]
        return { };

    Ref sourceImage = drawableImage.image;
    auto orientation = drawableImage.descriptor.orientation;
    ImageObserverDisableScope imageObserverDisabler(sourceImage, sourceImage->isSVGImage());

    RefPtr<NativeImage> firstFrame;
    auto shouldPostProcess { true };

    if (RefPtr bitmapImage = dynamicDowncast<BitmapImage>(sourceImage)) {
        // Drawing an animated image to a canvas should draw the first frame (except for a few layout tests)
        if (bitmapImage->isAnimated() && !document.settings().animatedImageDebugCanvasDrawingEnabled()) {
            // FIXME: This draws the SDR base image, so an animated HDR image loses its HDR content.
            firstFrame = bitmapImage->nativeImage();
            if (!firstFrame)
                return { };

            // FIXME: This ignores the orientation of the first frame.
            if (orientation == ImageOrientation::Orientation::FromImage)
                orientation = ImageOrientation::Orientation::None;
        }

        shouldPostProcess = false;
    }

    ImageDrawDescriptor descriptor {
        drawableImage.descriptor,
        op,
        blendMode,
        orientation,
        document.settings().imageSubsamplingEnabled() ? AllowImageSubsampling::Yes : AllowImageSubsampling::No,
        document.settings().showDebugBorders() ? ShowDebugBackground::Yes : ShowDebugBackground::No,
#if ENABLE(ADAPTIVE_DARK_MODE)
        InvertContent::No,
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        (canStoreEDRContent() && !firstFrame && sourceImage->hasHDRContent()) ? DrawsHDRContent::Yes : DrawsHDRContent::No,
        document.settings().hdrAcceleratedApplyGainMapEnabled() ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No,
#endif
    };

    auto draw = [&](GraphicsContext& context, const FloatRect& destination, const ImageDrawDescriptor& descriptor) {
        if (!firstFrame)
            sourceImage->draw(context, descriptor, destination, normalizedSrcRect);
        else if (auto color = firstFrame->singlePixelSolidColor())
            Image::fillWithSolidColor(context, destination, *color, descriptor.compositeOperator);
        else
            context.drawNativeImage(*firstFrame, destination, normalizedSrcRect, descriptor.rasterDrawingOptions());
    };

    auto willUpdateContentsOptions = shouldPostProcess ? defaultWillUpdateContentsOptions() : defaultWillUpdateContentsOptionsWithoutPostProcessing();

    if (rectContainsCanvas(normalizedDstRect)) {
        willUpdateEntireContents(willUpdateContentsOptions);
        draw(*c, normalizedDstRect, descriptor);
    } else if (isFullCanvasCompositeMode(op)) {
        willUpdateEntireContents(willUpdateContentsOptions);
        fullCanvasCompositedDraw(normalizedDstRect, op, [&](GraphicsContext& context, const FloatRect& destination) {
            draw(context, destination, { descriptor, CompositeOperator::SourceOver });
        });
    } else if (op == CompositeOperator::Copy) {
        willUpdateEntireContents(willUpdateContentsOptions);
        clearCanvas();
        draw(*c, normalizedDstRect, descriptor);
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : normalizedDstRect, willUpdateContentsOptions);
        draw(*c, normalizedDstRect, descriptor);
    }

    return { };
}

// "When the source rectangle is outside the source image, the source rectangle must be clipped to the source image
// and the destination rectangle must be clipped in the same proportion."
// Both rects must be normalized. Returns false if the source rect is entirely outside the source image.
static bool clipToSourceImage(FloatRect& srcRect, FloatRect& dstRect, const FloatSize& sourceImageSize)
{
    auto clippedSrcRect = intersection(srcRect, FloatRect { { }, sourceImageSize });
    if (clippedSrcRect.isEmpty())
        return false;
    if (clippedSrcRect == srcRect)
        return true;

    auto scale = dstRect.size() / srcRect.size();
    dstRect = { dstRect.location() + (clippedSrcRect.location() - srcRect.location()) * scale, clippedSrcRect.size() * scale };
    srcRect = clippedSrcRect;
    return true;
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(CanvasBase& sourceCanvas, const FloatRect& srcRect, const FloatRect& dstRect)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(sourceCanvas);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    if (!srcRect.width() || !srcRect.height())
        return { };

    auto normalizedSrcRect = normalizeRect(srcRect);
    auto normalizedDstRect = normalizeRect(dstRect);

    if (normalizedSrcRect.isEmpty())
        return { };

    if (normalizedDstRect.isEmpty())
        return { };

    if (!clipToSourceImage(normalizedSrcRect, normalizedDstRect, FloatSize { sourceCanvas.size() }))
        return { };

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, normalizedDstRect);

    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return { };
    if (!hasInvertibleTransform()) [[unlikely]]
        return { };

    Ref protectedCanvas { sourceCanvas };
    checkOrigin(&sourceCanvas);

    RefPtr<ImageBuffer> copy;
    RefPtr image = sourceCanvas.copyNativeImage();
    if (!image)
        return { };

    auto normalizedImageSrcRect = normalizedSrcRect;
    if (&sourceCanvas == &canvasBase() && c->renderingMode() == RenderingMode::Accelerated) {
        // Currently sourcing the draw target, i.e. draw from self, is slow. Draw to a copy, source
        // the copy.
        copy = createCompatibleImageBuffer(*c, normalizedSrcRect.size());
        if (!copy)
            return { };
        copy->context().drawNativeImage(*image, FloatRect { -normalizedSrcRect.location(), FloatSize { image->size() } }, FloatRect { { }, FloatSize { image->size() } });
        image = copy->copyNativeImage();
        if (!image)
            return { };
        // The copy holds only normalizedSrcRect, so source it from the origin.
        normalizedImageSrcRect = { { }, normalizedSrcRect.size() };
    }

    auto shouldUseDrawOptionsWithoutPostProcessing = sourceCanvas.renderingContext() && sourceCanvas.renderingContext()->is2d() && !sourceCanvas.havePendingCanvasNoiseInjection();
    auto willUpdateContentsOptions = shouldUseDrawOptionsWithoutPostProcessing ? defaultWillUpdateContentsOptionsWithoutPostProcessing() : defaultWillUpdateContentsOptions();

    if (rectContainsCanvas(normalizedDstRect)) {
        willUpdateEntireContents(willUpdateContentsOptions);
        c->drawNativeImage(*image, normalizedDstRect, normalizedImageSrcRect, { state().globalComposite, state().globalBlend });
    } else if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents(willUpdateContentsOptions);
        fullCanvasCompositedDraw(normalizedDstRect, state().globalComposite, [&](GraphicsContext& context, const FloatRect& destination) {
            context.drawNativeImage(*image, destination, normalizedImageSrcRect);
        });
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents(willUpdateContentsOptions);
        clearCanvas();
        c->drawNativeImage(*image, normalizedDstRect, normalizedImageSrcRect, { state().globalComposite, state().globalBlend });
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : normalizedDstRect, willUpdateContentsOptions);
        c->drawNativeImage(*image, normalizedDstRect, normalizedImageSrcRect, { state().globalComposite, state().globalBlend });
    }

    if (copy) {
        // Avoid pending image copies when copy gets destroyed.
        if (RefPtr targetBuffer = buffer())
            targetBuffer->flushDrawingContextAsync();
    }

    return { };
}

#if ENABLE(VIDEO)

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(HTMLVideoElement& video, const FloatRect& srcRect, const FloatRect& dstRect)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(video);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    if (!srcRect.width() || !srcRect.height())
        return { };

    auto normalizedSrcRect = normalizeRect(srcRect);
    auto normalizedDstRect = normalizeRect(dstRect);

    if (normalizedSrcRect.isEmpty())
        return { };

    if (normalizedDstRect.isEmpty())
        return { };

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, normalizedDstRect);

    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return { };
    if (!hasInvertibleTransform()) [[unlikely]]
        return { };

    checkOrigin(&video);

    auto draw = [&](GraphicsContext& drawingContext, const FloatRect& destination, RasterDrawingOptions options) {
#if USE(CG)
        if (drawingContext.hasPlatformContext() && video.shouldGetNativeImageForCanvasDrawing()) {
            if (auto image = video.nativeImageForCurrentTime()) {
                drawingContext.drawNativeImage(*image, destination, normalizedSrcRect, options);
                return;
            }
        }
#endif

        auto paintCurrentFrame = [&](GraphicsContext& targetContext, const FloatRect& targetDestination) {
            GraphicsContextStateSaver stateSaver(targetContext);
            targetContext.clip(targetDestination);
            targetContext.translate(targetDestination.location());
            targetContext.scale(FloatSize(targetDestination.width() / normalizedSrcRect.width(), targetDestination.height() / normalizedSrcRect.height()));
            targetContext.translate(-normalizedSrcRect.location());
            video.paintCurrentFrameInContext(targetContext, FloatRect(FloatPoint(), size(video)));
        };

        if (options.compositeOperator() == CompositeOperator::SourceOver && options.blendMode() == BlendMode::Normal) {
            paintCurrentFrame(drawingContext, destination);
            return;
        }

        // paintCurrentFrameInContext() always draws with source-over, so draw the frame into a buffer, and draw that with options.
        auto bufferSize = destination.size().expandedTo({ 1, 1 });
        RefPtr buffer = createCompatibleImageBuffer(drawingContext, bufferSize);
        if (!buffer)
            return;
        paintCurrentFrame(buffer->context(), FloatRect { { }, bufferSize });
        drawingContext.drawImageBuffer(*buffer, destination, FloatRect { { }, bufferSize }, options);
    };

    auto compositeOperator = state().globalComposite;
    RasterDrawingOptions options = { compositeOperator, state().globalBlend };

    if (rectContainsCanvas(normalizedDstRect)) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        draw(*c, normalizedDstRect, options);
    } else if (isFullCanvasCompositeMode(compositeOperator)) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        fullCanvasCompositedDraw(normalizedDstRect, compositeOperator, [&](GraphicsContext& bufferContext, const FloatRect& destination) {
            draw(bufferContext, destination, { });
        });
    } else if (compositeOperator == CompositeOperator::Copy) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        clearCanvas();
        draw(*c, normalizedDstRect, options);
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : normalizedDstRect, defaultWillUpdateContentsOptionsWithoutPostProcessing());
        draw(*c, normalizedDstRect, options);
    }

    return { };
}

#endif

ExceptionOr<void> CanvasRenderingContext2DBase::drawImage(ImageBitmap& imageBitmap, const FloatRect& srcRect, const FloatRect& dstRect)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageBitmap);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return (without drawing anything).
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return { };

    auto normalizedSrcRect = normalizeRect(srcRect);
    auto normalizedDstRect = normalizeRect(dstRect);

    if (normalizedSrcRect.isEmpty())
        return { };

    if (normalizedDstRect.isEmpty())
        return { };

    if (!clipToSourceImage(normalizedSrcRect, normalizedDstRect, FloatSize(imageBitmap.width(), imageBitmap.height())))
        return { };

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, normalizedDstRect);

    GraphicsContext* c = effectiveDrawingContext();
    if (!c)
        return { };
    if (!hasInvertibleTransform()) [[unlikely]]
        return { };

    RefPtr buffer = imageBitmap.buffer();
    if (!buffer)
        return { };

    checkOrigin(&imageBitmap);

    if (rectContainsCanvas(normalizedDstRect)) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        c->drawImageBuffer(*buffer, normalizedDstRect, normalizedSrcRect, { state().globalComposite, state().globalBlend });
    } else if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        fullCanvasCompositedDraw(normalizedDstRect, state().globalComposite, [&](GraphicsContext& context, const FloatRect& destination) {
            context.drawImageBuffer(*buffer, destination, normalizedSrcRect);
        });
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents(defaultWillUpdateContentsOptionsWithoutPostProcessing());
        clearCanvas();
        c->drawImageBuffer(*buffer, normalizedDstRect, normalizedSrcRect, { state().globalComposite, state().globalBlend });
    } else {
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : normalizedDstRect, defaultWillUpdateContentsOptionsWithoutPostProcessing());
        c->drawImageBuffer(*buffer, normalizedDstRect, normalizedSrcRect, { state().globalComposite, state().globalBlend });
    }

    return { };
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementImage(CanvasElementImageSource&& source, float dx, float dy, std::optional<CanvasDrawElementImageOptions> options)
{
    RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(canvasBase());
    if (!canvasElement)
        return Exception { ExceptionCode::InvalidStateError, "drawElementImage: Canvas is disconnected."_s };

    auto sourceSize = size(source);
    auto paintSize = sourceSize * canvasElement->paintScaleFactor();

    return drawElementImage(
        WTF::move(source),
        FloatRect { 0.0f, 0.0f, sourceSize.width(), sourceSize.height() },
        FloatRect { dx, dy, paintSize.width(), paintSize.height() },
        options);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementImage(CanvasElementImageSource&& source, float dx, float dy, float dwidth, float dheight, std::optional<CanvasDrawElementImageOptions> options)
{
    FloatSize sourceSize = size(source);
    return drawElementImage(
        WTF::move(source),
        FloatRect { 0.0f, 0.0f, sourceSize.width(), sourceSize.height() },
        FloatRect { dx, dy, dwidth, dheight }, options);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementImage(CanvasElementImageSource&& source, float sx, float sy, float swidth, float sheight, float dx, float dy, std::optional<CanvasDrawElementImageOptions> options)
{
    return drawElementImage(
        WTF::move(source),
        FloatRect { sx, sy, swidth, sheight },
        FloatRect { dx, dy, swidth, sheight },
        options);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementImage(CanvasElementImageSource&& source, float sx, float sy, float swidth, float sheight, float dx, float dy, float dwidth, float dheight, std::optional<CanvasDrawElementImageOptions> options)
{
    return drawElementImage(
        WTF::move(source),
        FloatRect { sx, sy, swidth, sheight },
        FloatRect { dx, dy, dwidth, dheight },
        options);
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementImage(CanvasElementImageSource&& source, const FloatRect& srcRect, const FloatRect& dstRect, std::optional<CanvasDrawElementImageOptions> options)
{
    RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(canvasBase());
    if (!canvasElement)
        return Exception { ExceptionCode::InvalidStateError, "drawElementImage: canvas is disconnected."_s };

    return WTF::switchOn(source,
        [&](Ref<Element>& element) -> ExceptionOr<void> {
            if (auto snapshot = canvasElement->canvasDrawableSnapshot(element))
                return drawElementSnapshot(canvasElement.releaseNonNull(), Ref { element }, *snapshot, srcRect, dstRect, options);
            return Exception { ExceptionCode::InvalidStateError, "drawElementImage: element is not canvas drawable."_s };
        },
        [&](Ref<CanvasElementImage>& elementImage) -> ExceptionOr<void> {
            const auto& snapshot = elementImage->snapshot();
            if (!snapshot)
                return Exception { ExceptionCode::InvalidStateError, "drawElementImage: elementImage is closed."_s };
            RefPtr element = elementImage->element();
            if (!element)
                return Exception { ExceptionCode::InvalidStateError, "drawElementImage: element of elementImage was deleted."_s };
            if (!element->isCanvasDrawableIntoCanvas(*canvasElement))
                return Exception { ExceptionCode::InvalidStateError, "drawElementImage: element of elementImage is not canvas drawable."_s };
            return drawElementSnapshot(canvasElement.releaseNonNull(), element.releaseNonNull(), *snapshot, srcRect, dstRect, options);
        }
    );
}

ExceptionOr<void> CanvasRenderingContext2DBase::drawElementSnapshot(Ref<HTMLCanvasElement>&& canvasElement, Ref<Element>&& element, const CanvasElementSnapshot& snapshot, const FloatRect& srcRect, const FloatRect& dstRect, std::optional<CanvasDrawElementImageOptions> options)
{
    auto isValidRect = [](const FloatRect& rect) {
        return std::isfinite(rect.x())
            && std::isfinite(rect.y())
            && std::isfinite(rect.width())
            && std::isfinite(rect.height())
            && rect.width()
            && rect.height();
    };

    if (!isValidRect(srcRect))
        return { };

    if (!isValidRect(dstRect))
        return { };

    auto normalizedDstRect = normalizeRect(dstRect);
    if (normalizedDstRect.isEmpty())
        return { };

    auto snapshotRect = FloatRect { { }, snapshot.size };
    auto normalizedSrcRect = intersection(normalizeRect(srcRect), snapshotRect);
    if (normalizedSrcRect.isEmpty())
        return { };

    auto localCanvasTransform = drawElementSnapshot(snapshot, normalizedSrcRect, normalizedDstRect);
    if (localCanvasTransform.hasException())
        return localCanvasTransform.releaseException();

    if (options && options->preserveElementGeometry)
        return { };

    bool preserveHitTestOrder = false;
    auto paintScaleFactor = canvasElement->paintScaleFactor();

    // FIXME: Handle the CSS used zoom in the effective canvasTransform.
    auto canvasTransform = [&] {
        // Map the bitmap pixels of the drawable element to CSS pixels.
        auto canvasTransform = AffineTransform::makeTranslation(canvasElement->paintOffset());
        canvasTransform.scale(1 / paintScaleFactor);
        canvasTransform.multiply(state().transform);
        canvasTransform.multiply(localCanvasTransform.releaseReturnValue());
        return canvasTransform;
    }();

    // FIXME: Pass the canvasClip also to updateElementGeometry().
    return canvasElement->updateElementGeometry(WTF::move(element), canvasTransform, preserveHitTestOrder);
}

ExceptionOr<AffineTransform> CanvasRenderingContext2DBase::drawElementSnapshot(const CanvasElementSnapshot& snapshot, const FloatRect& srcRect, const FloatRect& dstRect)
{
    auto* c = effectiveDrawingContext();
    if (!c)
        return Exception { ExceptionCode::InvalidStateError, "drawElementImage: failed to create a drawing context."_s };

    auto scale = dstRect.size() / srcRect.size();

    if (rectContainsCanvas(dstRect))
        willUpdateEntireContents();
    else
        willUpdateContents(dstRect);

    AffineTransform localCanvasTransform;
    localCanvasTransform.translate(dstRect.location());
    localCanvasTransform.scale(scale);
    localCanvasTransform.translate(-srcRect.location());

    c->save();
    c->clip(dstRect);
    c->concatCTM(localCanvasTransform);
    c->drawDisplayList(protect(snapshot.displayList));
    c->restore();

    return localCanvasTransform;
}

void CanvasRenderingContext2DBase::clearCanvas()
{
    auto* c = effectiveDrawingContext();
    if (!c)
        return;

    c->save();
    c->setCTM(baseTransform());
    c->clearRect(backingStoreBounds());
    c->restore();
}

Path CanvasRenderingContext2DBase::transformAreaToDevice(const Path& path) const
{
    Path transformed(path);
    transformed.transform(baseTransform() * state().transform);
    return transformed;
}

Path CanvasRenderingContext2DBase::transformAreaToDevice(const FloatRect& rect) const
{
    Path path;
    path.addRect(rect);
    return transformAreaToDevice(path);
}

bool CanvasRenderingContext2DBase::rectContainsCanvas(const FloatRect& rect) const
{
    auto& transform = state().transform;
    // FloatQuad::containsQuad() can reject a quad equal to its own, so compare rects when possible.
    if (transform.preservesAxisAlignment())
        return transform.mapRect(rect).contains(backingStoreBounds());
    return transform.mapQuad(FloatQuad(rect)).containsQuad(FloatQuad(backingStoreBounds()));
}

template<class T> IntRect CanvasRenderingContext2DBase::calculateCompositingBufferRect(const T& area, IntSize* croppedOffset)
{
    IntRect canvasRect(enclosingIntRect(backingStoreBounds()));
    canvasRect = baseTransform().mapRect(canvasRect);
    Path path = transformAreaToDevice(area);
    IntRect bufferRect = enclosingIntRect(path.fastBoundingRect());
    IntPoint originalLocation = bufferRect.location();
    bufferRect.intersect(canvasRect);
    if (croppedOffset)
        *croppedOffset = originalLocation - bufferRect.location();
    return bufferRect;
}

void CanvasRenderingContext2DBase::compositeBuffer(ImageBuffer& buffer, const IntRect& bufferRect, CompositeOperator op)
{
    IntRect canvasRect(enclosingIntRect(backingStoreBounds()));
    canvasRect = baseTransform().mapRect(canvasRect);

    auto* c = effectiveDrawingContext();
    if (!c)
        return;

    c->save();
    c->setCTM(AffineTransform());
    c->setCompositeOperation(op);

    c->save();
    c->clipOut(bufferRect);
    c->clearRect(canvasRect);
    c->restore();
    c->drawImageBuffer(buffer, bufferRect.location(), { state().globalComposite });
    c->restore();
}

void CanvasRenderingContext2DBase::fullCanvasCompositedDraw(const FloatRect& dest, CompositeOperator op, const auto& draw)
{
    ASSERT(isFullCanvasCompositeMode(op));

    IntSize croppedOffset;
    auto bufferRect = calculateCompositingBufferRect(dest, &croppedOffset);
    if (bufferRect.isEmpty()) {
        clearCanvas();
        return;
    }

    auto* c = effectiveDrawingContext();
    if (!c)
        return;

    auto buffer = createCompatibleImageBuffer(*c, bufferRect.size());
    if (!buffer)
        return;

    FloatRect adjustedDest = dest;
    adjustedDest.setLocation(FloatPoint(0, 0));
    AffineTransform effectiveTransform = c->getCTM();
    IntRect transformedAdjustedRect = enclosingIntRect(effectiveTransform.mapRect(adjustedDest));
    buffer->context().translate(-transformedAdjustedRect.location());
    buffer->context().translate(croppedOffset);
    buffer->context().concatCTM(effectiveTransform);
    draw(buffer->context(), adjustedDest);

    compositeBuffer(*buffer, bufferRect, op);
}

static CanvasRenderingContext2DBase::StyleVariant toStyleVariant(const CanvasStyle& style)
{
    return style.visit(
        [](const String& string) -> CanvasRenderingContext2DBase::StyleVariant { return string; },
        [](const Ref<CanvasGradient>& gradient) -> CanvasRenderingContext2DBase::StyleVariant { return gradient; },
        [](const Ref<CanvasPattern>& pattern) -> CanvasRenderingContext2DBase::StyleVariant { return pattern; }
    );
}

CanvasRenderingContext2DBase::StyleVariant CanvasRenderingContext2DBase::strokeStyle() const
{
    return toStyleVariant(state().strokeStyle);
}

void CanvasRenderingContext2DBase::setStrokeStyle(String&& colorString)
{
    if (colorString == state().unparsedStrokeColor)
        return;

    auto parsedColor = parseColor(colorString, protect(canvasBase()));
    if (!parsedColor.color().isValid())
        return;

    if (!parsedColor.isCacheable())
        colorString = WTF::nullString();

    setStrokeColorImpl(WTF::move(parsedColor).color(), WTF::move(colorString));
}

void CanvasRenderingContext2DBase::setStrokeStyle(Ref<CanvasGradient>&& gradient)
{
    realizeSaves();
    auto& state = modifiableState();
    state.strokeStyle = WTF::move(gradient);
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedStrokeColor = String();
}

void CanvasRenderingContext2DBase::setStrokeStyle(Ref<CanvasPattern>&& pattern)
{
    checkOrigin(pattern.ptr());
    realizeSaves();
    auto& state = modifiableState();
    state.strokeStyle = WTF::move(pattern);
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedStrokeColor = String();
}

CanvasRenderingContext2DBase::StyleVariant CanvasRenderingContext2DBase::fillStyle() const
{
    return toStyleVariant(state().fillStyle);
}

void CanvasRenderingContext2DBase::setFillStyle(String&& colorString)
{
    if (colorString == state().unparsedFillColor)
        return;

    auto parsedColor = parseColor(colorString, protect(canvasBase()));
    if (!parsedColor.color().isValid())
        return;

    if (!parsedColor.isCacheable())
        colorString = WTF::nullString();

    setFillColorImpl(WTF::move(parsedColor).color(), WTF::move(colorString));
}

void CanvasRenderingContext2DBase::setFillStyle(Ref<CanvasGradient>&& gradient)
{
    realizeSaves();
    auto& state = modifiableState();
    state.fillStyle = WTF::move(gradient);
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedFillColor = String();
}

void CanvasRenderingContext2DBase::setFillStyle(Ref<CanvasPattern>&& pattern)
{
    checkOrigin(pattern.ptr());
    realizeSaves();
    auto& state = modifiableState();
    state.fillStyle = WTF::move(pattern);
    state.drawingContextStyleVersion = std::nullopt;
    state.unparsedFillColor = String();
}

ExceptionOr<Ref<CanvasGradient>> CanvasRenderingContext2DBase::createLinearGradient(float x0, float y0, float x1, float y1)
{
    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1) || !std::isfinite(y1))
        return Exception { ExceptionCode::NotSupportedError };

    return CanvasGradient::create(FloatPoint(x0, y0), FloatPoint(x1, y1));
}

ExceptionOr<Ref<CanvasGradient>> CanvasRenderingContext2DBase::createRadialGradient(float x0, float y0, float r0, float x1, float y1, float r1)
{
    if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(r0) || !std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(r1))
        return Exception { ExceptionCode::NotSupportedError };

    if (r0 < 0 || r1 < 0)
        return Exception { ExceptionCode::IndexSizeError };

    return CanvasGradient::create(FloatPoint(x0, y0), r0, FloatPoint(x1, y1), r1);
}

ExceptionOr<Ref<CanvasGradient>> CanvasRenderingContext2DBase::createConicGradient(float angleInRadians, float x, float y)
{
    if (!std::isfinite(angleInRadians) || !std::isfinite(x) || !std::isfinite(y))
        return Exception { ExceptionCode::NotSupportedError };

    // Angle starts from x-axis for consistency within canvas methods. See https://html.spec.whatwg.org/multipage/canvas.html#dom-context-2d-createconicgradient
    angleInRadians = normalizeAngleInRadians(angleInRadians) + piOverTwoFloat;
    return CanvasGradient::create(FloatPoint(x, y), angleInRadians);
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(CanvasImageSource&& image, const String& repetition)
{
    bool repeatX, repeatY;
    if (!CanvasPattern::parseRepetitionType(repetition, repeatX, repeatY))
        return Exception { ExceptionCode::SyntaxError };

    return WTF::switchOn(image,
        [&](auto& element) -> ExceptionOr<RefPtr<CanvasPattern>> {
            return this->createPattern(element, repeatX, repeatY);
        }
    );
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(const DrawableImage& drawableImage, bool originClean, bool repeatX, bool repeatY)
{
    // FIXME: SVG images with animations can switch between clean and dirty (leaking cross-origin
    // data). We should either:
    //   1) Take a fixed snapshot of an SVG image when creating a pattern and determine then whether
    //      the origin is clean.
    //   2) Dynamically verify the origin checks at draw time, and dirty the canvas accordingly.
    // To be on the safe side, taint the origin for all patterns containing SVG images for now.
    Ref image = drawableImage.image;
    if (image->isSVGImage())
        originClean = false;

    RefPtr nativeImage = image->nativeImage(drawableImage.descriptor);
    if (!nativeImage)
        return Exception { ExceptionCode::InvalidStateError };

    return RefPtr<CanvasPattern> { CanvasPattern::create(nativeImage.releaseNonNull(), repeatX, repeatY, originClean) };
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(HTMLImageElement& imageElement, bool repeatX, bool repeatY)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageElement);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return null.
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return nullptr;

    auto drawableImage = imageElement.drawableImageForSourceImage(CanvasPatternSizing { });
    if (!drawableImage)
        return nullptr;

    auto naturalDimensions = protect(drawableImage->image)->naturalDimensions(drawableImage->descriptor.rendition);
    if (!naturalDimensions.width.value_or(0) || !naturalDimensions.height.value_or(0))
        return nullptr;

    bool originClean = isOriginClean(imageElement, *protect(protect(canvasBase())->securityOrigin()));
    return createPattern(*drawableImage, originClean, repeatX, repeatY);
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(SVGImageElement& imageElement, bool repeatX, bool repeatY)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageElement);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return null.
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return nullptr;

    auto drawableImage = imageElement.drawableImageForSourceImage(CanvasPatternSizing { });
    if (!drawableImage)
        return nullptr;

    auto naturalDimensions = protect(drawableImage->image)->naturalDimensions(drawableImage->descriptor.rendition);
    if (!naturalDimensions.width.value_or(0) || !naturalDimensions.height.value_or(0))
        return nullptr;

    bool originClean = isOriginClean(imageElement, *protect(protect(canvasBase())->securityOrigin()));
    return createPattern(*drawableImage, originClean, repeatX, repeatY);
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(CanvasBase& canvas, bool repeatX, bool repeatY)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(canvas);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return null.
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return nullptr;

    RefPtr nativeImage = canvas.copyNativeImage();
    if (!nativeImage)
        return Exception { ExceptionCode::InvalidStateError };

    return RefPtr<CanvasPattern> { CanvasPattern::create(nativeImage.releaseNonNull(), repeatX, repeatY, canvas.originClean()) };
}

#if ENABLE(VIDEO)

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(HTMLVideoElement& videoElement, bool repeatX, bool repeatY)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(videoElement);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return null.
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return nullptr;

    checkOrigin(&videoElement);
    bool originClean = canvasBase().originClean();

#if USE(CG)
    if (auto nativeImage = videoElement.nativeImageForCurrentTime())
        return RefPtr<CanvasPattern> { CanvasPattern::create(nativeImage.releaseNonNull(), repeatX, repeatY, originClean) };
#endif

    auto renderingMode = drawingContext() ? drawingContext()->renderingMode() : RenderingMode::Unaccelerated;
    auto imageBuffer = videoElement.createBufferForPainting(size(videoElement), renderingMode, colorSpace(), { pixelFormat() });
    if (!imageBuffer)
        return nullptr;

    videoElement.paintCurrentFrameInContext(imageBuffer->context(), FloatRect(FloatPoint(), size(videoElement)));

    RefPtr nativeImage = ImageBuffer::sinkIntoNativeImage(WTF::move(imageBuffer));
    if (!nativeImage)
        return nullptr;

    return RefPtr<CanvasPattern> { CanvasPattern::create(nativeImage.releaseNonNull(), repeatX, repeatY, originClean) };
}

#endif

#if ENABLE(WEB_CODECS)
ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(WebCodecsVideoFrame& frame, bool repeatX, bool repeatY)
{
    UNUSED_PARAM(frame);
    UNUSED_PARAM(repeatX);
    UNUSED_PARAM(repeatY);
    // FIXME: Implement.
    return Exception { ExceptionCode::TypeError };
}
#endif

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(ImageBitmap& imageBitmap, bool repeatX, bool repeatY)
{
    // Let usability be the result of checking the usability of image.
    auto usability = checkUsability(imageBitmap);
    if (usability.hasException())
        return usability.releaseException();

    // If usability is bad, then return null.
    if (usability.returnValue() == CanvasImageSourceUsability::Bad)
        return nullptr;

    RefPtr buffer = imageBitmap.buffer();
    if (!buffer)
        return Exception { ExceptionCode::InvalidStateError };

    RefPtr nativeImage = buffer->copyNativeImage();
    if (!nativeImage)
        return Exception { ExceptionCode::InvalidStateError };

    return RefPtr<CanvasPattern> { CanvasPattern::create(nativeImage.releaseNonNull(), repeatX, repeatY, imageBitmap.originClean()) };
}

ExceptionOr<RefPtr<CanvasPattern>> CanvasRenderingContext2DBase::createPattern(CSSStyleImageValue&, bool, bool)
{
    // FIXME: Implement.
    return Exception { ExceptionCode::TypeError };
}

void CanvasRenderingContext2DBase::willUpdateEntireContents(OptionSet<WillUpdateContentsOption> options)
{
    if (isEntireBackingStoreDirty()) {
        willUpdateContents(std::nullopt, options);
        return;
    }
    // backingStoreBounds() is already in backing store coordinates, so neither the current
    // transform nor the shadow expand it.
    options.remove({ WillUpdateContentsOption::ApplyTransform, WillUpdateContentsOption::ApplyShadow });
    willUpdateContents(backingStoreBounds(), options);
}

void CanvasRenderingContext2DBase::willUpdateContents(std::optional<FloatRect> rect, OptionSet<WillUpdateContentsOption> options)
{
    auto* context = effectiveDrawingContext();
    if (!context) {
        invalidateCachedContents(options);
        return;
    }
    willUpdateContents(*context, rect, options);
}

void CanvasRenderingContext2DBase::invalidateCachedContents(OptionSet<WillUpdateContentsOption> options)
{
    m_bufferNativeImage = nullptr;
    if (!options.contains(WillUpdateContentsOption::PreserveCachedContents))
        m_cachedContents.emplace<CachedContentsUnknown>();
}

void CanvasRenderingContext2DBase::notifyCanvasEntireContentsWillChange(ShouldApplyPostProcessingToDirtyRect shouldApplyPostProcessing)
{
    // Skip repeats until the canvas is next prepared for display.
    if (isInPreparationForDisplayOrFlush() && canvasBase().hasPendingEntireContentsUpdate(shouldApplyPostProcessing))
        return;
    protect(canvasBase())->willUpdateContents(std::nullopt, shouldApplyPostProcessing);
}

void CanvasRenderingContext2DBase::willUpdateContents(GraphicsContext& context, std::optional<FloatRect> rect, OptionSet<WillUpdateContentsOption> options)
{
    ASSERT(&context == effectiveDrawingContext());
    invalidateCachedContents(options);

    m_hasDeferredOperations = true;

    auto shouldApplyPostProcessing = options.contains(WillUpdateContentsOption::ApplyPostProcessing) ? ShouldApplyPostProcessingToDirtyRect::Yes : ShouldApplyPostProcessingToDirtyRect::No;

    if (!rect) {
        notifyCanvasEntireContentsWillChange(shouldApplyPostProcessing);
        return;
    }

    auto dirtyRect = rect.value();
    if (dirtyRect.isEmpty())
        return;

    if (options.contains(WillUpdateContentsOption::ApplyTransform)) {
        if (!hasInvertibleTransform()) [[unlikely]]
            return;
        dirtyRect = state().transform.mapRect(dirtyRect);
    }

    if (options.contains(WillUpdateContentsOption::ApplyShadow) && state().shadowColor.isVisible()) {
        // The shadow gets applied after transformation.
        auto shadowRect = dirtyRect;
        shadowRect.move(state().shadowOffset);
        shadowRect.inflate(Style::paintingExtent(state().shadowBlur));
        dirtyRect.unite(shadowRect);
    }

#if !USE(COORDINATED_GRAPHICS)
    // FIXME: This does not apply the clip because we have no way of reading the clip out of the GraphicsContext.
    if (m_dirtyRect.contains(dirtyRect))
        notifyCanvasEntireContentsWillChange(shouldApplyPostProcessing);
    else
#endif
    {
        // Inflate dirty rect to cover antialiasing on image buffers.
        if (context.shouldAntialias())
            dirtyRect.inflate(1);
#if USE(COORDINATED_GRAPHICS)
        // In COORDINATED_GRAPHICS graphics layer is tiled and tiling logic handles dirty rects
        // internally and thus no unification of rects is needed here because that causes
        // unnecessary invalidation of tiles which are actually not dirty
        m_dirtyRect = dirtyRect;
#else
        m_dirtyRect.unite(dirtyRect);
#endif
        protect(canvasBase())->willUpdateContents(m_dirtyRect, shouldApplyPostProcessing);
    }
}

void CanvasRenderingContext2DBase::clearAccumulatedDirtyRect()
{
    m_dirtyRect = { };
}

bool CanvasRenderingContext2DBase::isEntireBackingStoreDirty() const
{
#if USE(COORDINATED_GRAPHICS)
    return m_dirtyRect == backingStoreBounds();
#else
    return m_dirtyRect.contains(backingStoreBounds());
#endif
}

const Vector<CanvasRenderingContext2DBase::State, 1>& CanvasRenderingContext2DBase::stateStack()
{
    realizeSaves();
    return m_stateStack;
}

GraphicsContext* CanvasRenderingContext2DBase::drawingContext() const
{
    if (auto* paintContext = dynamicDowncast<PaintRenderingContext2D>(*this)) [[unlikely]]
        return paintContext->drawingContext();
    if (m_printRecorder) [[unlikely]]
        return m_printRecorder.get();
    if (SUPPRESS_UNCOUNTED_LOCAL auto* buffer = this->buffer())
        return &buffer->context();
    return nullptr;
}

GraphicsContext* CanvasRenderingContext2DBase::effectiveDrawingContextNoSync() const
{
    auto context = drawingContext();
    if (!context)
        return nullptr;
    if (auto targetSwitcher = state().targetSwitcher)
        return targetSwitcher->drawingContext();
    return context;
}

AffineTransform CanvasRenderingContext2DBase::baseTransform() const
{
    if (auto* paintContext = dynamicDowncast<PaintRenderingContext2D>(*this)) [[unlikely]]
        return paintContext->baseTransform();
    ASSERT(m_hasCreatedImageBuffer);
    return protect(buffer())->baseTransform();
}

void CanvasRenderingContext2DBase::prepareForDisplay()
{
    if (RefPtr buffer = this->buffer())
        buffer->prepareForDisplay();
}

bool CanvasRenderingContext2DBase::hasDrawableContent() const
{
    RefPtr canvas = dynamicDowncast<HTMLCanvasElement>(canvasBase());
    return canvas && canvas->hasDrawableContent();
}

bool CanvasRenderingContext2DBase::delegatesDisplay() const
{
#if !USE(SKIA)
    // FIXME: Delegate display of all accelerated 2D canvases.
    if (!hasDrawableContent())
        return false;
#endif
    return isAccelerated();
}

bool CanvasRenderingContext2DBase::needsPreparationForDisplay() const
{
    RefPtr canvas = dynamicDowncast<HTMLCanvasElement>(canvasBase());
    return canvas && canvas->usesContentsAsLayerContents();
}

ExceptionOr<Ref<ImageData>> CanvasRenderingContext2DBase::createImageData(ImageData& existingImageData) const
{
    return ImageData::create(existingImageData.width(), existingImageData.height(), existingImageData.colorSpace());
}

ExceptionOr<Ref<ImageData>> CanvasRenderingContext2DBase::createImageData(int sw, int sh, std::optional<ImageDataSettings> settings) const
{
    if (!sw || !sh)
        return Exception { ExceptionCode::IndexSizeError };

    if (RefPtr context = protect(canvasBase())->scriptExecutionContext(); context && settings && settings->colorSpace && !isPredefinedColorSpaceEnabled(*settings->colorSpace, *context))
        return unsupportedPredefinedColorSpaceException();

    return ImageData::create(std::abs(sw), std::abs(sh), m_settings.colorSpace, settings);
}

void CanvasRenderingContext2DBase::evictCachedImageData()
{
    m_cachedContents.emplace<CachedContentsUnknown>();
}

CanvasRenderingContext2DBase::CachedContentsImageData::CachedContentsImageData(CanvasRenderingContext2DBase& context, Ref<ArrayPixelBuffer> imageData)
    : imageData(WTF::move(imageData))
    , evictionTimer(context, &CanvasRenderingContext2DBase::evictCachedImageData, 5_s)
{
}

RefPtr<ArrayPixelBuffer> CanvasRenderingContext2DBase::cacheImageDataIfPossible(const ImageData& imageData, const IntRect& sourceRect, const IntPoint& destinationPosition)
{
    if (!destinationPosition.isZero() || !sourceRect.location().isZero() || sourceRect.size() != imageData.size() || sourceRect.size() != canvasBase().size())
        return nullptr;

    auto size = imageData.size();
    if (size.unclampedArea() > putImageDataCacheAreaLimit)
        return nullptr;

    if (imageData.colorSpace() != m_settings.colorSpace)
        return nullptr;

    // Consider:
    //   * Real putImageData needs premultiply step.
    //   * Retrieve from cache needs to ensure premultiply + unpremultiply was made to simulate the real putImageData.
    //   * Caching needs at least a memcpy here.
    // Instead of doing the plain memcpy, copy by doing premultiply here.
    // This computation can be used for cache retrieval as well as the real putImageData.
    // We're not doing RGBA -> BGRA swizzle here, as that is not needed for cache retrieval and
    // the swizzle copy can be made at the putImageData copy site.
    auto pixelFormat = toPixelFormat(imageData.pixelFormat());
    auto colorSpace = toColorSpace(imageData.colorSpace(), allowExtendedColorSpace(pixelFormat));
    unsigned bytesPerRow = static_cast<unsigned>(size.width()) * PixelBuffer::bytesPerPixel(pixelFormat);
    PixelBufferFormat cachedFormat { AlphaPremultiplication::Premultiplied, pixelFormat, colorSpace };
    auto cachedBuffer = ArrayPixelBuffer::tryCreate(cachedFormat, size);
    if (!cachedBuffer)
        return nullptr;
    ConstPixelBufferConversionView source {
        .format = { AlphaPremultiplication::Unpremultiplied, pixelFormat, colorSpace },
        .bytesPerRow = bytesPerRow,
        .rows = imageData.data().arrayBufferView().span(),
    };
    Ref cachedData = cachedBuffer->data();
    PixelBufferConversionView destination {
        .format = cachedFormat,
        .bytesPerRow = bytesPerRow,
        .rows = cachedData->mutableSpan(),
    };
    convertImagePixels(source, destination, size);
    m_cachedContents.emplace<CachedContentsImageData>(*this, *cachedBuffer);
    return cachedBuffer;
}

RefPtr<ImageData> CanvasRenderingContext2DBase::makeImageDataIfContentsCached(const IntRect& sourceRect, PixelFormat pixelFormat, PredefinedColorSpace colorSpace) const
{
    if (std::holds_alternative<CachedContentsTransparent>(m_cachedContents))
        return ImageData::create(sourceRect.size(), colorSpace);
    if (std::holds_alternative<CachedContentsUnknown>(m_cachedContents))
        return nullptr;
    static_assert(WTF::VariantSizeV<decltype(m_cachedContents)> == 3); // Written this way to avoid dangling references during visit.
    // Always consume the cached image data.
    Ref pixelBuffer = WTF::move(std::get<CachedContentsImageData>(m_cachedContents).imageData);
    m_cachedContents.emplace<CachedContentsUnknown>();

    if (sourceRect != IntRect { { }, canvasBase().size() })
        return nullptr;

    if (canvasBase().size() != pixelBuffer->size())
        return nullptr;

    if (pixelFormat != pixelBuffer->format().pixelFormat)
        return nullptr;

    if (colorSpace != m_settings.colorSpace)
        return nullptr;

    auto size = pixelBuffer->size();
    auto format = pixelBuffer->format();
    auto data = WTF::move(pixelBuffer.get()).takeData();
    unsigned bytesPerRow = static_cast<unsigned>(size.width()) * PixelBuffer::bytesPerPixel(pixelFormat);
    ConstPixelBufferConversionView source {
        .format = format,
        .bytesPerRow = bytesPerRow,
        .rows = data->span(),
    };
    PixelBufferConversionView destination {
        .format = { AlphaPremultiplication::Unpremultiplied, pixelFormat, pixelBuffer->format().colorSpace },
        .bytesPerRow = bytesPerRow,
        .rows = data->mutableSpan(),
    };
    convertImagePixels(source, destination, size);
    return ImageData::create(size, Ref<JSC::ArrayBufferView>(WTF::move(data)), m_settings.colorSpace);
}

ExceptionOr<Ref<ImageData>> CanvasRenderingContext2DBase::getImageData(int sx, int sy, int sw, int sh, std::optional<ImageDataSettings> settings) const
{
    if (!sw || !sh)
        return Exception { ExceptionCode::IndexSizeError };

    RefPtr scriptContext = protect(canvasBase())->scriptExecutionContext();
    if (scriptContext && settings && settings->colorSpace && !isPredefinedColorSpaceEnabled(*settings->colorSpace, *scriptContext))
        return unsupportedPredefinedColorSpaceException();

    if (!canvasBase().originClean()) {
        static NeverDestroyed<String> consoleMessage(MAKE_STATIC_STRING_IMPL("Unable to get image data from canvas because the canvas has been tainted by cross-origin data."));
        scriptContext->addConsoleMessage(MessageSource::Security, MessageLevel::Error, consoleMessage);
        return Exception { ExceptionCode::SecurityError };
    }

    if (sw < 0) {
        sx += sw;
        sw = -sw;
    }
    if (sh < 0) {
        sy += sh;
        sh = -sh;
    }

    IntRect imageDataRect { sx, sy, sw, sh };
    auto outputImageDataPixelFormat = settings ? settings->pixelFormat : ImageDataPixelFormat::RgbaUnorm8;
    auto outputPixelFormat = toPixelFormat(outputImageDataPixelFormat);
    auto computedColorSpace = ImageData::computeColorSpace(settings, m_settings.colorSpace);

    if (scriptContext && scriptContext->requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory::Canvas)) {
        RefPtr buffer = protect(canvasBase())->createImageForNoiseInjection();
        if (!buffer)
            return Exception { ExceptionCode::InvalidStateError };

        auto format = PixelBufferFormat { AlphaPremultiplication::Unpremultiplied, outputPixelFormat, toColorSpace(computedColorSpace, allowExtendedColorSpace(outputPixelFormat)) };
        RefPtr pixelBuffer = dynamicDowncast<ArrayPixelBuffer>(buffer->getPixelBuffer(format, imageDataRect));
        if (!pixelBuffer)
            return Exception { ExceptionCode::InvalidStateError };

        return { { ImageData::create(pixelBuffer.releaseNonNull(), outputImageDataPixelFormat) } };
    }

    if (outputImageDataPixelFormat == ImageDataPixelFormat::RgbaUnorm8) {
        if (auto imageData = makeImageDataIfContentsCached(imageDataRect, outputPixelFormat, computedColorSpace))
            return imageData.releaseNonNull();
    }

    RefPtr<ImageBuffer> buffer = protect(canvasBase())->makeRenderingResultsAvailable();
    if (!buffer)
        return ImageData::create(imageDataRect.width(), imageDataRect.height(), m_settings.colorSpace, settings);

    PixelBufferFormat format { AlphaPremultiplication::Unpremultiplied, outputPixelFormat, toColorSpace(computedColorSpace, allowExtendedColorSpace(outputPixelFormat)) };
    RefPtr pixelBuffer = buffer->getPixelBuffer(format, imageDataRect);
    if (!pixelBuffer) {
        scriptContext->addConsoleMessage(MessageSource::Rendering, MessageLevel::Error,
            makeString("Unable to get image data from canvas. Requested size was "_s, imageDataRect.width(), " x "_s, imageDataRect.height()));
        return Exception { ExceptionCode::InvalidStateError };
    }

    ASSERT(pixelBuffer->format().colorSpace == toColorSpace(computedColorSpace, allowExtendedColorSpace(outputPixelFormat)));

    if (RefPtr imageData = ImageData::create(pixelBuffer.releaseNonNull(), outputImageDataPixelFormat))
        return { { imageData.releaseNonNull() } };

    return Exception { ExceptionCode::InvalidStateError };
}

void CanvasRenderingContext2DBase::putImageData(ImageData& data, int dx, int dy)
{
    putImageData(data, dx, dy, 0, 0, data.width(), data.height());
}

void CanvasRenderingContext2DBase::putImageData(ImageData& data, int dx, int dy, int dirtyX, int dirtyY, int dirtyWidth, int dirtyHeight)
{
    RefPtr buffer = this->buffer();
    if (!buffer)
        return;

    if (data.data().isDetached())
        return;

    if (dirtyWidth < 0) {
        dirtyX += dirtyWidth;
        dirtyWidth = -dirtyWidth;
    }

    if (dirtyHeight < 0) {
        dirtyY += dirtyHeight;
        dirtyHeight = -dirtyHeight;
    }

    IntPoint destOffset { dx, dy };
    IntRect destRect { dirtyX, dirtyY, dirtyWidth, dirtyHeight };
    IntRect sourceRect = computeImageDataRect(*buffer, data.size(), destRect, destOffset);

    if (sourceRect.isEmpty())
        return;
    OptionSet<WillUpdateContentsOption> options;
    RefPtr<PixelBuffer> pixelBuffer = cacheImageDataIfPossible(data, sourceRect, destOffset);
    if (pixelBuffer)
        options.add(WillUpdateContentsOption::PreserveCachedContents);
    else
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        pixelBuffer = data.pixelBuffer();
#else
        pixelBuffer = data.byteArrayPixelBuffer();
#endif
    willUpdateContents(FloatRect { destRect }, options);
    stopRecordingForPrinting();
    buffer->putPixelBuffer(*pixelBuffer, sourceRect, destOffset);
}

FloatRect CanvasRenderingContext2DBase::inflatedStrokeRect(const FloatRect& rect) const
{
    // Fast approximation of the stroke's bounding rect.
    // This yields a slightly oversized rect but is very fast
    // compared to Path::strokeBoundingRect().
    auto inflatedStrokeRect = rect;
    inflatedStrokeRect.inflate(strokeOutsetScale(state().lineCap, state().lineJoin, state().miterLimit) * state().lineWidth / 2);
    return inflatedStrokeRect;
}

NODELETE static inline InterpolationQuality smoothingToInterpolationQuality(ImageSmoothingQuality quality)
{
    switch (quality) {
    case ImageSmoothingQuality::Low:
        return InterpolationQuality::Low;
    case ImageSmoothingQuality::Medium:
        return InterpolationQuality::Medium;
    case ImageSmoothingQuality::High:
        return InterpolationQuality::High;
    }

    ASSERT_NOT_REACHED();
    return InterpolationQuality::Low;
};

void CanvasRenderingContext2DBase::setImageSmoothingQuality(ImageSmoothingQuality quality)
{
    if (quality == state().imageSmoothingQuality)
        return;

    realizeSaves();
    modifiableState().imageSmoothingQuality = quality;

    if (!state().imageSmoothingEnabled)
        return;

    if (auto* context = effectiveDrawingContext())
        context->setImageInterpolationQuality(smoothingToInterpolationQuality(quality));
}

void CanvasRenderingContext2DBase::setImageSmoothingEnabled(bool enabled)
{
    if (enabled == state().imageSmoothingEnabled)
        return;

    realizeSaves();
    modifiableState().imageSmoothingEnabled = enabled;
    auto* c = effectiveDrawingContext();
    if (c)
        c->setImageInterpolationQuality(enabled ? smoothingToInterpolationQuality(state().imageSmoothingQuality) : InterpolationQuality::DoNotInterpolate);
}

void CanvasRenderingContext2DBase::setPath(Path2D& path)
{
    m_path = path.path();
}

Ref<Path2D> CanvasRenderingContext2DBase::getPath() const
{
    return Path2D::create(m_path);
}

void CanvasRenderingContext2DBase::setTextAlign(CanvasTextAlign canvasTextAlign)
{
    auto textAlign = fromCanvasTextAlign(canvasTextAlign);
    if (state().textAlign == textAlign)
        return;
    realizeSaves();
    modifiableState().textAlign = textAlign;
}

void CanvasRenderingContext2DBase::setTextBaseline(CanvasTextBaseline canvasTextBaseline)
{
    auto textBaseline = fromCanvasTextBaseline(canvasTextBaseline);
    if (state().textBaseline == textBaseline)
        return;
    realizeSaves();
    modifiableState().textBaseline = textBaseline;
}

void CanvasRenderingContext2DBase::setDirection(Direction direction)
{
    if (state().direction == direction)
        return;

    realizeSaves();
    modifiableState().direction = direction;
}

bool CanvasRenderingContext2DBase::canDrawText(double x, double y, bool fill, std::optional<double> maxWidth)
{
    if (!protect(fontProxy())->realized())
        return false;

    auto* c = effectiveDrawingContext();
    if (!c)
        return false;
    if (!hasInvertibleTransform()) [[unlikely]]
        return false;
    if (!std::isfinite(x) || !std::isfinite(y))
        return false;
    if (maxWidth && (!std::isfinite(maxWidth.value()) || maxWidth.value() <= 0))
        return false;

    // If gradient size is zero, nothing would be painted.
    RefPtr gradient = fill ? c->fillGradient() : c->strokeGradient();
    if (gradient && gradient->isZeroSize())
        return false;

    return true;
}

NODELETE static inline bool isSpaceThatNeedsReplacing(char16_t c)
{
    // According to specification all space characters should be replaced with 0x0020 space character.
    // http://www.whatwg.org/specs/web-apps/current-work/multipage/the-canvas-element.html#text-preparation-algorithm
    // The space characters according to specification are : U+0020, U+0009, U+000A, U+000C, and U+000D.
    // http://www.whatwg.org/specs/web-apps/current-work/multipage/common-microsyntaxes.html#space-character
    // This function returns true for 0x000B also, so that this is backward compatible.
    // Otherwise, the test LayoutTests/canvas/philip/tests/2d.text.draw.space.collapse.space.html will fail
    return c >= 0x0009 && c <= 0x000D;
}

template<typename CharacterType>
static inline String createStringByNormalizingSpaces(std::span<const CharacterType> characters, size_t indexOfFirstSpace)
{
    ASSERT(indexOfFirstSpace < characters.size());

    std::span<CharacterType> normalized;
    auto result = String::createUninitialized(characters.size(), normalized);

    memcpySpan(normalized, characters.first(indexOfFirstSpace));
    for (size_t i = indexOfFirstSpace; i != characters.size(); ++i) {
        auto character = characters[i];
        normalized[i] = isSpaceThatNeedsReplacing(character) ? CharacterType { ' ' } : character;
    }
    return result;
}

String CanvasRenderingContext2DBase::normalizeSpaces(const String& text)
{
    size_t indexOfFirstSpace = text.find(isSpaceThatNeedsReplacing);
    if (indexOfFirstSpace == notFound)
        return text;

    if (text.is8Bit())
        return createStringByNormalizingSpaces(text.span8(), indexOfFirstSpace);
    return createStringByNormalizingSpaces(text.span16(), indexOfFirstSpace);
}

static bool canUseCachedShapedText(const TextRun& textRun)
{
#if PLATFORM(COCOA)
    return textRun.ltr() && !Layout::TextUtil::containsStrongDirectionalityText(textRun.text());
#else
    UNUSED_PARAM(textRun);
    // FIXME: Shaped text caching is currently limited to Apple (COCOA) platforms due to potential
    // platform-specific differences in text shaping between CoreText and HarfBuzz.
    // Differences can be seen on the bots but it requires further investigation on GTK/WPE platforms.
    return false;
#endif
}

void CanvasRenderingContext2DBase::drawTextUnchecked(const TextRun& textRun, double x, double y, bool fill, std::optional<double> maxWidth)
{
    RefPtr fontProxy = this->fontProxy();
    auto& fontCascade = fontProxy->fontCascade();

    auto* cachedShapedText = [&] -> ShapedTextAndDisplayList* {
        if (!canUseCachedShapedText(textRun))
            return nullptr;

        RefPtr fonts = fontCascade.fonts();
        ASSERT(fonts);
        return fonts->getOrCreateCachedShapedTextAndDisplayList(textRun, fontCascade);
    }();

    float fontWidth = cachedShapedText ? cachedShapedText->shapedText.width : fontCascade.width(textRun);

    bool useMaxWidth = maxWidth && maxWidth.value() < fontWidth;
    float width = useMaxWidth ? maxWidth.value() : fontWidth;
    FloatPoint location(x, y);
    location += textOffset(width, textRun.direction());

    // The slop built in to this mask rect matches the heuristic used in FontCGWin.cpp for GDI text.
    FloatRect textRect = [&] () {
        CheckedRef fontMetrics = fontProxy->metricsOfPrimaryFont();
        return FloatRect(
            location.x() - fontMetrics->intHeight() / 2,
            location.y() - fontMetrics->intAscent() - fontMetrics->intLineGap(),
            width + fontMetrics->intHeight(),
            fontMetrics->intLineSpacing()
        );
    }();
    if (!fill)
        textRect = inflatedStrokeRect(textRect);

    auto targetSwitcher = CanvasFilterContextSwitcher::create(*this, textRect);

    auto* c = effectiveDrawingContext();

    bool cachedDisplayListNeedsStateSave = false;
    // Any shadow could add display list items to draw glyphs a 2nd time with different context attributes.
    if (cachedShapedText && !cachedShapedText->displayList && !cachedShapedText->shapedText.glyphBuffer.isEmpty() && !c->dropShadow()) {
        cachedShapedText->displayList = GlyphPainter::displayListForGlyphBuffer(*c, fontCascade, cachedShapedText->shapedText.glyphBuffer, FontCascadeCustomFontNotReadyAction::UseFallbackIfFontNotReady);

        if (cachedShapedText->displayList) {
            for (auto& item : cachedShapedText->displayList->items()) {
                if (std::holds_alternative<DisplayList::SetInlineFillColor>(item)
                    || std::holds_alternative<DisplayList::SetInlineStroke>(item)) {
                    cachedDisplayListNeedsStateSave = true;
                    break;
                }
            }
        }
    }

    auto drawText = [&](GraphicsContext& context, const FloatPoint& point) {
        if (cachedShapedText) {
            const auto& glyphBuffer = cachedShapedText->shapedText.glyphBuffer;
            if (!cachedShapedText->shapedText.glyphBuffer.isEmpty()) {
                if (cachedShapedText->displayList && !context.hasDropShadow()) {
                    if (cachedDisplayListNeedsStateSave) {
                        GraphicsContextStateSaver stateSaver(context);
                        context.translate(point);
                        context.drawDisplayList(protect(*cachedShapedText->displayList));
                    } else {
                        context.translate(point);
                        context.drawDisplayList(protect(*cachedShapedText->displayList));
                        context.translate(-point);
                    }
                } else {
                    FloatPoint startPoint = point + WebCore::size(glyphBuffer.initialAdvance());
                    GlyphPainter::drawGlyphBuffer(context, fontCascade, glyphBuffer, startPoint, FontCascadeCustomFontNotReadyAction::UseFallbackIfFontNotReady);
                }
            }
        } else
            fontProxy->drawBidiText(context, textRun, point, FontCascadeCustomFontNotReadyAction::UseFallbackIfFontNotReady);
    };

#if USE(CG)
    const CanvasStyle& drawStyle = fill ? state().fillStyle : state().strokeStyle;
    if (drawStyle.isGradientOrPattern()) {
        IntRect maskRect = enclosingIntRect(textRect);

        auto maskImage = c->createAlignedImageBuffer(maskRect.size());
        if (!maskImage)
            return;

        auto& maskImageContext = maskImage->context();

        if (fill)
            maskImageContext.setFillColor(Color::black);
        else {
            maskImageContext.setStrokeColor(Color::black);
            maskImageContext.setStrokeThickness(c->strokeThickness());
        }

        maskImageContext.setTextDrawingMode(fill ? TextDrawingMode::Fill : TextDrawingMode::Stroke);

        if (useMaxWidth) {
            maskImageContext.translate(location - maskRect.location());
            // We draw when fontWidth is 0 so compositing operations (eg, a "copy" op) still work.
            maskImageContext.scale(FloatSize((fontWidth > 0 ? (width / fontWidth) : 0), 1));
            drawText(maskImageContext, FloatPoint(0, 0));
        } else {
            maskImageContext.translate(-maskRect.location());
            drawText(maskImageContext, location);
        }

        RefPtr maskNativeImage = ImageBuffer::sinkIntoNativeImage(WTF::move(maskImage));
        if (!maskNativeImage)
            return;

        auto drawShadowAndMaskedFill = [&] {
            // If we have a shadow, we need to draw it before the mask operation.
            // Follow a procedure similar to paintTextWithShadows in TextPainter.

            if (shouldDrawShadows()) {
                GraphicsContextStateSaver stateSaver(*c);

                FloatSize offset(0, 2 * maskRect.height());

                auto shadow = c->dropShadow();
                ASSERT(shadow);

                FloatRect shadowRect(maskRect);
                shadowRect.inflate(shadow->radius * 1.4);
                shadowRect.move(shadow->offset * -1);
                c->clip(shadowRect);

                c->setDropShadow({ shadow->offset + offset, shadow->radius, shadow->color, ShadowRadiusMode::Legacy });

                if (fill)
                    c->setFillColor(Color::black);
                else
                    c->setStrokeColor(Color::black);

                drawText(*c, location + offset);
            }

            GraphicsContextStateSaver stateSaver(*c);
            c->clipToNativeImage(*maskNativeImage, maskRect);
            if (RefPtr gradient = drawStyle.canvasGradient())
                c->setFillGradient(gradient->gradient());
            else
                c->setFillPattern(drawStyle.canvasPattern()->pattern());
            c->fillRect(maskRect);
        };

        if (isFullCanvasCompositeMode(state().globalComposite)) {
            willUpdateEntireContents();
            beginCompositeLayer();
            drawShadowAndMaskedFill();
            endCompositeLayer();
        } else if (state().globalComposite == CompositeOperator::Copy) {
            willUpdateEntireContents();
            clearCanvas();
            drawShadowAndMaskedFill();
        } else {
            willUpdateContents(FloatRect { maskRect });
            drawShadowAndMaskedFill();
        }
        return;
    }
#endif

    c->setTextDrawingMode(fill ? TextDrawingMode::Fill : TextDrawingMode::Stroke);

    GraphicsContextStateSaver stateSaver(*c);
    if (useMaxWidth) {
        c->translate(location);
        // We draw when fontWidth is 0 so compositing operations (eg, a "copy" op) still work.
        c->scale(FloatSize((fontWidth > 0 ? (width / fontWidth) : 0), 1));
        location = FloatPoint();
    }

    if (isFullCanvasCompositeMode(state().globalComposite)) {
        willUpdateEntireContents();
        beginCompositeLayer();
        drawText(*c, location);
        endCompositeLayer();
    } else if (state().globalComposite == CompositeOperator::Copy) {
        willUpdateEntireContents();
        clearCanvas();
        drawText(*c, location);
    } else {
        auto clipBounds = c->clipBounds();
        if ((clipBounds.isEmpty() || (!useMaxWidth && !textRect.isEmpty() && !clipBounds.intersects(enclosingIntRect(textRect)))) && !shouldDrawShadows())
            return;
        willUpdateContents(targetSwitcher ? targetSwitcher->expandedBounds() : textRect);
        drawText(*c, location);
    }
}

static std::pair<float, float> emHeightAscentAndDescent(const FontCascade& font)
{
    CheckedRef fontMetrics = font.metricsOfPrimaryFont();
    auto ascent = fontMetrics->ascent();
    auto height = ascent + fontMetrics->descent();
    auto emHeight = font.fontDescription().computedSize();
    auto emHeightAscent = height > 0 ? emHeight * ascent / height : emHeight;
    return { emHeightAscent, emHeight - emHeightAscent };
}

static void measureInkOfVisuallyOrderedSubruns(const CanvasRenderingContext2DBase::FontProxy& fontProxy, const TextRun& textRun, float width, GlyphOverflow& glyphOverflow)
{
    auto subruns = textRun.visuallyOrderedSubruns();
    if (subruns.size() == 1 && subruns[0].direction() == textRun.direction())
        return;

    float inkMinX = std::numeric_limits<float>::max();
    float inkMaxX = std::numeric_limits<float>::lowest();
    float subrunPosition = 0;
    for (auto& subrun : borrow(subruns)) {
        GlyphOverflow subrunOverflow;
        subrunOverflow.computeBounds = GlyphOverflow::Bounds::VerticalAndHorizontal;
        float subrunWidth = fontProxy.width(subrun, &subrunOverflow);
        float subrunInkMinX = -subrunOverflow.left;
        float subrunInkMaxX = subrunWidth + subrunOverflow.right;
        if (subrunInkMaxX - subrunInkMinX > LayoutUnit::epsilon()) {
            inkMinX = std::min(inkMinX, subrunPosition + subrunInkMinX);
            inkMaxX = std::max(inkMaxX, subrunPosition + subrunInkMaxX);
        }
        subrunPosition += subrunWidth;
    }
    bool hasInk = inkMinX <= inkMaxX;
    glyphOverflow.left = hasInk ? -inkMinX : 0;
    glyphOverflow.right = hasInk ? inkMaxX - width : -width;
}

Ref<TextMetrics> CanvasRenderingContext2DBase::measureTextInternal(const TextRun& textRun)
{
    Ref<TextMetrics> metrics = TextMetrics::create();

    RefPtr fontProxy = this->fontProxy();
    if (!fontProxy->realized())
        return metrics;

    GlyphOverflow glyphOverflow;
    glyphOverflow.computeBounds = GlyphOverflow::Bounds::VerticalAndHorizontal;
    float fontWidth = fontProxy->width(textRun, &glyphOverflow);
    metrics->setWidth(fontWidth);

    if (textRun.mayNeedVisualReordering())
        measureInkOfVisuallyOrderedSubruns(*fontProxy, textRun, fontWidth, glyphOverflow);

    FloatPoint offset = textOffset(fontWidth, textRun.direction());
    auto [emHeightAscent, emHeightDescent] = emHeightAscentAndDescent(fontProxy->fontCascade());

    // Bind the primary font's metrics only after width() has run, since it can rebuild the font cache.
    CheckedRef fontMetrics = fontProxy->metricsOfPrimaryFont();

    metrics->setActualBoundingBoxAscent(glyphOverflow.top - offset.y());
    metrics->setActualBoundingBoxDescent(glyphOverflow.bottom + offset.y());
    metrics->setFontBoundingBoxAscent(fontMetrics->intAscent() - offset.y());
    metrics->setFontBoundingBoxDescent(fontMetrics->intDescent() + offset.y());
    metrics->setEmHeightAscent(emHeightAscent - offset.y());
    metrics->setEmHeightDescent(emHeightDescent + offset.y());
    metrics->setHangingBaseline(emHeightAscent - offset.y());
    metrics->setAlphabeticBaseline(-offset.y());
    metrics->setIdeographicBaseline(-emHeightDescent - offset.y());

    metrics->setActualBoundingBoxLeft(glyphOverflow.left - offset.x());
    metrics->setActualBoundingBoxRight(fontWidth + glyphOverflow.right + offset.x());

    return metrics;
}

void CanvasRenderingContext2DBase::updateStateTransform(const AffineTransform& transform)
{
    auto& state = modifiableState();
    auto inverse = transform.inverse();
    // m_path is kept in user space while the transform is invertible, and in device space otherwise.
    if (m_hasInvertibleTransform && !inverse)
        m_path.transform(state.transform);
    state.transform = transform;
    state.transformInverse = inverse;
    m_hasInvertibleTransform = inverse.has_value();
}

FloatPoint CanvasRenderingContext2DBase::textOffset(float width, TextDirection direction)
{
    auto [emHeightAscent, emHeightDescent] = emHeightAscentAndDescent(protect(fontProxy())->fontCascade());

    FloatPoint offset;

    switch (state().textBaseline) {
    case TopTextBaseline:
    case HangingTextBaseline:
        offset.setY(emHeightAscent);
        break;
    case BottomTextBaseline:
    case IdeographicTextBaseline:
        offset.setY(-emHeightDescent);
        break;
    case MiddleTextBaseline:
        offset.setY((emHeightAscent - emHeightDescent) / 2);
        break;
    case AlphabeticTextBaseline:
    default:
        break;
    }

    bool isRTL = direction == TextDirection::RTL;
    auto align = state().textAlign;
    if (align == StartTextAlign)
        align = isRTL ? RightTextAlign : LeftTextAlign;
    else if (align == EndTextAlign)
        align = isRTL ? LeftTextAlign : RightTextAlign;

    switch (align) {
    case CenterTextAlign:
        offset.setX(-width / 2);
        break;
    case RightTextAlign:
        offset.setX(-width);
        break;
    default:
        break;
    }
    return offset;
}

PixelFormat CanvasRenderingContext2DBase::pixelFormat() const
{
    // FIXME: Take m_settings.alpha into account here and add PixelFormat::BGRX8.
    switch (m_settings.colorType) {
    case CanvasRenderingContext2DSettings::ColorType::Unorm8:
        return PixelFormat::BGRA8;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case CanvasRenderingContext2DSettings::ColorType::Float16:
        return PixelFormat::RGBA16F;
#endif
    }
    RELEASE_ASSERT_NOT_REACHED();
}

NODELETE static constexpr AllowExtendedColorSpace allowExtendedColorSpace(CanvasRenderingContext2DSettings::ColorType colorType)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (colorType == CanvasRenderingContext2DSettings::ColorType::Float16)
        return AllowExtendedColorSpace::Yes;
#else
    UNUSED_PARAM(colorType);
#endif

    return AllowExtendedColorSpace::No;
}

ColorSpace CanvasRenderingContext2DBase::colorSpace() const
{
    return toColorSpace(m_settings.colorSpace, allowExtendedColorSpace(m_settings.colorType));
}

bool CanvasRenderingContext2DBase::willReadFrequently() const
{
    return m_settings.willReadFrequently;
}

#if ENABLE(PIXEL_FORMAT_RGBA16F)

void CanvasRenderingContext2DBase::setDynamicRangeLimit(PlatformDynamicRangeLimit dynamicRangeLimit)
{
    m_dynamicRangeLimit = dynamicRangeLimit;
}

namespace {
struct DisplayEDRState {
    float headroom { 1.f };
    bool suppressEDR { false };
};
}

static DisplayEDRState displayEDRState(const CanvasBase& canvas)
{
    RefPtr document = dynamicDowncast<Document>(canvas.scriptExecutionContext());
    RefPtr page = document ? document->page() : nullptr;
    if (!page)
        return { };

    DisplayEDRState state;
    state.suppressEDR = page->shouldSuppressHDR();
#if HAVE(SUPPORT_HDR_DISPLAY)
    state.headroom = currentEDRHeadroomForDisplay(page->displayID());
    state.suppressEDR |= suppressEDRForDisplay(page->displayID());
#endif
    return state;
}

PlatformDynamicRangeLimit CanvasRenderingContext2DBase::effectiveDynamicRangeLimit() const
{
    return WebCore::effectiveDynamicRangeLimit(m_dynamicRangeLimit, displayEDRState(protect(canvasBase())).suppressEDR);
}

std::optional<double> CanvasRenderingContext2DBase::getEffectiveDynamicRangeLimitValue() const
{
    return effectiveDynamicRangeLimit().value();
}

bool CanvasRenderingContext2DBase::isHDR() const
{
    // The displayed headroom is the lesser of the bitmap's (none with "standard" tone mapping) and the one
    // allowed by the dynamic range limit (none with "standard").
    // https://html.spec.whatwg.org/multipage/canvas.html#colour-spaces-and-colour-correction
    // The display state is only queried for canvases that could be HDR.
    return canStoreEDRContent() && shouldShowEDRContent() && effectiveDynamicRangeLimit() > PlatformDynamicRangeLimit::standard();
}

RasterDrawingOptions CanvasRenderingContext2DBase::drawingOptionsForDisplay() const
{
    if (!canStoreEDRContent())
        return { };

    auto dynamicRangeLimit = isHDR() ? m_dynamicRangeLimit : PlatformDynamicRangeLimit::standard();
    if (dynamicRangeLimit == PlatformDynamicRangeLimit::noLimit())
        return { };

    auto display = displayEDRState(protect(canvasBase()));

    return {
        Headroom(headroomForDynamicRangeLimit(dynamicRangeLimit, display.headroom, display.suppressEDR)),
        dynamicRangeLimit,
        DrawsHDRContent::Yes
    };
}

#endif // ENABLE(PIXEL_FORMAT_RGBA16F)

std::optional<RenderingMode> CanvasRenderingContext2DBase::renderingModeForTesting() const
{
    return m_settings.renderingModeForTesting;
}

std::optional<CanvasRenderingContext2DBase::RenderingMode> CanvasRenderingContext2DBase::getEffectiveRenderingModeForTesting()
{
    if (RefPtr buffer = this->buffer()) {
        if (auto renderingMode = buffer->getEffectiveRenderingModeForTesting())
            return *renderingMode;
    }
    return std::nullopt;
}

// FIXME: The HTML spec currently doesn't define how <length> units should be resolved, so we only
// allow units where the resolution is straightforward. See https://github.com/whatwg/html/issues/10893.
NODELETE static bool unitAllowedForSpacing(CSS::LengthUnit lenghtUnit)
{
    using enum CSS::LengthUnit;

    switch (lenghtUnit) {
    case Px:
    case Cm:
    case Mm:
    case Q:
    case In:
    case Pt:
    case Pc:
    case Em:
    case QuirkyEm:
    case Ex:
    case Cap:
    case Ch:
    case Ic:
    case Rcap:
    case Rch:
    case Rem:
    case Rex:
    case Ric:
        return true;

    case Lh:
    case Rlh:
    case Vw:
    case Vh:
    case Vmin:
    case Vmax:
    case Vb:
    case Vi:
    case Svw:
    case Svh:
    case Svmin:
    case Svmax:
    case Svb:
    case Svi:
    case Lvw:
    case Lvh:
    case Lvmin:
    case Lvmax:
    case Lvb:
    case Lvi:
    case Dvw:
    case Dvh:
    case Dvmin:
    case Dvmax:
    case Dvb:
    case Dvi:
    case Cqw:
    case Cqh:
    case Cqi:
    case Cqb:
    case Cqmin:
    case Cqmax:
        return false;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void CanvasRenderingContext2DBase::setLetterSpacing(const String& letterSpacing)
{
    if (state().letterSpacing == letterSpacing)
        return;
    realizeSaves();
    auto parserContext = CSSParserContext { HTMLStandardMode };
    auto parserState = CSS::PropertyParserState { .context = parserContext, .pool = protect(protect(canvasBase())->scriptExecutionContext())->cssValuePool() };

    auto parsedValue = CSSPropertyParserHelpers::MetaParser<CSS::Length<>>::parse(letterSpacing, parserState);
    if (!parsedValue)
        return;
    auto rawLength = parsedValue->raw();
    if (!rawLength)
        return;
    if (!unitAllowedForSpacing(rawLength->unit))
        return;

    RefPtr fontProxy = this->fontProxy();
    auto& fontCascade = fontProxy->fontCascade();
    // FIXME: Passing the context's font as the root font means root font relative units ('rem', 'rex', ...) still
    //        resolve against the font of the context here, even though unitAllowedForSpacing() admits
    //        them. Fixing it needs this setter to update style first, so it is done separately.
    double pixels = Style::resolveLength(rawLength->value, rawLength->unit, CSSPropertyID::LetterSpacing, fontCascade, fontCascade, nullptr);

    modifiableState().letterSpacing = CSS::serializationForCSS(CSS::defaultSerializationContext(), *rawLength);
    protect(modifiableState().font)->setLetterSpacing(pixels);
}

void CanvasRenderingContext2DBase::setWordSpacing(const String& wordSpacing)
{
    if (state().wordSpacing == wordSpacing)
        return;
    realizeSaves();
    auto parserContext = CSSParserContext { HTMLStandardMode };
    auto parserState = CSS::PropertyParserState { .context = parserContext, .pool = protect(protect(canvasBase())->scriptExecutionContext())->cssValuePool() };

    auto parsedValue = CSSPropertyParserHelpers::MetaParser<CSS::Length<>>::parse(wordSpacing, parserState);
    if (!parsedValue)
        return;
    auto rawLength = parsedValue->raw();
    if (!rawLength)
        return;
    if (!unitAllowedForSpacing(rawLength->unit))
        return;

    RefPtr fontProxy = this->fontProxy();
    auto& fontCascade = fontProxy->fontCascade();
    // FIXME: Passing the context's font as the root font means root font relative units ('rem', 'rex', ...) still
    //        resolve against the font of the context here, even though unitAllowedForSpacing() admits
    //        them. Fixing it needs this setter to update style first, so it is done separately.
    double pixels = Style::resolveLength(rawLength->value, rawLength->unit, CSSPropertyID::WordSpacing, fontCascade, fontCascade, nullptr);

    modifiableState().wordSpacing = CSS::serializationForCSS(CSS::defaultSerializationContext(), *rawLength);
    protect(modifiableState().font)->setWordSpacing(pixels);
}

void CanvasRenderingContext2DBase::carryOverKerningAndTextRendering(FontCascadeDescription& description) const
{
    description.setKerning(toKerning(state().canvasFontKerning()));
    description.setTextRenderingMode(toTextRenderingMode(state().canvasTextRendering()));
}

AtomString CanvasRenderingContext2DBase::effectiveLanguage() const
{
    return state().lang == "inherit"_s ? inheritedLanguage() : AtomString { state().lang };
}

void CanvasRenderingContext2DBase::setLang(const String& lang)
{
    if (state().lang == lang)
        return;

    realizeSaves();
    modifiableState().lang = lang;
    if (!protect(state().font)->realized())
        return;

    protect(modifiableState().font)->update([language = effectiveLanguage()](FontCascadeDescription& description) {
        description.setComputedLocale(language);
    });
}

void CanvasRenderingContext2DBase::setFontKerning(CanvasFontKerning fontKerning)
{
    if (state().canvasFontKerning() == fontKerning)
        return;

    if (!protect(fontProxy())->realized())
        return;

    realizeSaves();
    protect(modifiableState().font)->update([&](FontCascadeDescription& description) {
        description.setKerning(toKerning(fontKerning));
    });
}

void CanvasRenderingContext2DBase::setTextRendering(CanvasTextRendering textRendering)
{
    if (state().canvasTextRendering() == textRendering)
        return;

    if (!protect(fontProxy())->realized())
        return;

    realizeSaves();
    protect(modifiableState().font)->update([&](FontCascadeDescription& description) {
        description.setTextRenderingMode(toTextRenderingMode(textRendering));
    });
}

void CanvasRenderingContext2DBase::setFontStretch(CanvasFontStretch fontStretch)
{
    if (state().canvasFontStretch() == fontStretch)
        return;

    if (!protect(fontProxy())->realized())
        return;

    realizeSaves();

    protect(modifiableState().font)->update([&](FontCascadeDescription& description) {
        description.setWidth(fontSelectionWidthValue(fontStretch));
    });
}

void CanvasRenderingContext2DBase::setFontVariantCaps(CanvasFontVariantCaps fontVariantCaps)
{
    if (state().canvasFontVariantCaps() == fontVariantCaps)
        return;

    if (!protect(fontProxy())->realized())
        return;

    realizeSaves();
    protect(modifiableState().font)->update([&](FontCascadeDescription& description) {
        description.setVariantCaps(toFontVariantCaps(fontVariantCaps));
    });
}

bool CanvasRenderingContext2DBase::ensureBackingStore()
{
    if (m_hasCreatedImageBuffer)
        return true;
    RefPtr buffer = allocateImageBuffer();
    if (!buffer)
        return false;
    m_hasCreatedImageBuffer = true;
    auto& context = buffer->context();
    context.setShadowsIgnoreTransforms(true);
    context.setImageInterpolationQuality(defaultInterpolationQuality);
    context.setStrokeThickness(1);
    // Save the initial state, so that `reset()` can restore it.
    context.save();
    updateMemoryCost(buffer->memoryCost());
    m_buffer = buffer;

#if USE(CA) || USE(SKIA)
    // Recalculate compositing requirements if acceleration state changed.
    if (RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(canvasBase())) {
        canvasElement->invalidateStyleAndLayerComposition();
        if (CheckedPtr renderer = canvasElement->renderBox()) {
            if (renderer->hasAcceleratedCompositing() && delegatesDisplay())
                renderer->contentChanged(ContentChangeType::Canvas);
        }
    }
#endif
    return true;
}

ImageBuffer* CanvasRenderingContext2DBase::buffer() const
{
    if (const_cast<CanvasRenderingContext2DBase&>(*this).ensureBackingStore())
        return m_buffer;
    return nullptr;
}

RefPtr<ImageBuffer> CanvasRenderingContext2DBase::allocateImageBuffer() const
{
    if (!protect(canvasBase())->validateArea())
        return nullptr;
    RefPtr scriptExecutionContext = protect(canvasBase())->scriptExecutionContext();
    if (!scriptExecutionContext)
        return nullptr;
    RenderingMode renderingMode = !willReadFrequently() && protect(canvasBase())->shouldAccelerate() ? RenderingMode::Accelerated : RenderingMode::Unaccelerated;
    if (auto renderingModeForTesting = this->renderingModeForTesting())
        renderingMode = *renderingModeForTesting;
    return ImageBuffer::create(canvasBase().size(), renderingMode, RenderingPurpose::Canvas, 1, colorSpace(), pixelFormat(), scriptExecutionContext->graphicsClient());
}

RefPtr<ImageBuffer> CanvasRenderingContext2DBase::createCompatibleImageBuffer(GraphicsContext& context, const FloatSize& size) const
{
    return context.createImageBuffer(size, colorSpace(), pixelFormat());
}

} // namespace WebCore
