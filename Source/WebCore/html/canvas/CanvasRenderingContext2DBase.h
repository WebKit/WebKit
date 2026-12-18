/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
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

#include "AffineTransform.h"
#include "CanvasDirection.h"
#include "CanvasDrawElementImageOptions.h"
#include "CanvasElementImage.h"
#include "CanvasFillRule.h"
#include "CanvasImageSource.h"
#include "CanvasLineCap.h"
#include "CanvasLineJoin.h"
#include "CanvasPath.h"
#include "CanvasRenderingContext.h"
#include "CanvasRenderingContext2DSettings.h"
#include "CanvasStyle.h"
#include "CanvasTextAlign.h"
#include "CanvasTextBaseline.h"
#include "Color.h"
#include "Filter.h"
#include "FloatSize.h"
#include "FontCascade.h"
#include "FontSelectorClient.h"
#include "GraphicsContext.h"
#include "GraphicsTypes.h"
#include "ImageBuffer.h"
#include "ImageDataSettings.h"
#include "ImageSmoothingQuality.h"
#include "Path.h"
#include "PlatformLayer.h"
#include "StyleFilter.h"
#include "Timer.h"
#include "TypedArrayPixelBuffer.h"
#include <wtf/ScopedLambda.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace JSC {
struct Uint8ClampedAdaptor;
}

namespace WebCore {

class CanvasLayerContextSwitcher;
class CanvasGradient;
class CanvasPrintRecorder;
class ConcreteObjectSize;
class DOMMatrix;
class FloatRect;
class GraphicsContext;
class ImageData;
class OffscreenCanvas;
class Path2D;
class RenderElement;
class SVGImageElement;
class TextMetrics;
class WebCodecsVideoFrame;

struct DOMMatrix2DInit;
struct DrawableImage;
struct GlyphOverflow;

enum class CanvasFontKerning : uint8_t;
enum class CanvasFontStretch : uint8_t;
enum class CanvasFontVariantCaps : uint8_t;
enum class CanvasTextRendering : uint8_t;

class CanvasRenderingContext2DBase : public CanvasRenderingContext, public CanvasPath {
    WTF_MAKE_TZONE_ALLOCATED(CanvasRenderingContext2DBase);
    friend class CanvasFilterContextSwitcher;
    friend class CanvasLayerContextSwitcher;
protected:
    CanvasRenderingContext2DBase(CanvasBase&, CanvasRenderingContext::Type, CanvasRenderingContext2DSettings&&, bool usesCSSCompatibilityParseMode);

public:
    virtual ~CanvasRenderingContext2DBase();

    bool isAccelerated() const;

    const CanvasRenderingContext2DSettings& getContextAttributes() const LIFETIME_BOUND { return m_settings; }
    using RenderingMode = WebCore::RenderingMode;
    std::optional<RenderingMode> renderingModeForTesting() const final;
    std::optional<RenderingMode> getEffectiveRenderingModeForTesting();

    double lineWidth() const { return state().lineWidth; }
    void setLineWidth(double);

    CanvasLineCap lineCap() const { return state().canvasLineCap(); }
    void setLineCap(CanvasLineCap);
    void setLineCap(const String&);

    CanvasLineJoin lineJoin() const { return state().canvasLineJoin(); }
    void setLineJoin(CanvasLineJoin);
    void setLineJoin(const String&);

    double miterLimit() const { return state().miterLimit; }
    void setMiterLimit(double);

    const Vector<double>& getLineDash() const LIFETIME_BOUND { return state().lineDash; }
    void setLineDash(const Vector<double>&);

    const Vector<double>& webkitLineDash() const LIFETIME_BOUND { return getLineDash(); }
    void setWebkitLineDash(const Vector<double>&);

    double lineDashOffset() const { return state().lineDashOffset; }
    void setLineDashOffset(double);

    float shadowOffsetX() const { return state().shadowOffset.width(); }
    void setShadowOffsetX(float);

    float shadowOffsetY() const { return state().shadowOffset.height(); }
    void setShadowOffsetY(float);

    float shadowBlur() const { return state().shadowBlur; }
    void setShadowBlur(float);

    String shadowColor() const { return state().shadowColorString(); }
    void setShadowColor(const String&);

    double globalAlpha() const { return state().globalAlpha; }
    void setGlobalAlpha(double);

    String globalCompositeOperation() const { return state().globalCompositeOperationString(); }
    void setGlobalCompositeOperation(const String&);

    String filterString() const { return state().filterString; }
    void setFilterString(const String&);

    String letterSpacing() const { return state().letterSpacing; }
    void setLetterSpacing(const String&);

    String wordSpacing() const { return state().wordSpacing; }
    void setWordSpacing(const String&);

    String lang() const { return state().lang; }
    void setLang(const String&);

    CanvasFontKerning fontKerning() const { return state().canvasFontKerning(); }
    void setFontKerning(CanvasFontKerning);

    CanvasFontStretch fontStretch() const { return state().canvasFontStretch(); }
    void setFontStretch(CanvasFontStretch);

    CanvasFontVariantCaps fontVariantCaps() const { return state().canvasFontVariantCaps(); }
    void setFontVariantCaps(CanvasFontVariantCaps);

    CanvasTextRendering textRendering() const { return state().canvasTextRendering(); }
    void setTextRendering(CanvasTextRendering);

    void save() { ++m_unrealizedSaveCount; }
    void restore();

    void beginLayer();
    void endLayer();

    void scale(double sx, double sy);
    void rotate(double angleInRadians);
    void translate(double tx, double ty);
    void transform(double m11, double m12, double m21, double m22, double dx, double dy);

    Ref<DOMMatrix> getTransform() const;
    void setTransform(double m11, double m12, double m21, double m22, double dx, double dy);
    ExceptionOr<void> setTransform(DOMMatrix2DInit&&);
    void resetTransform();

    void setStrokeColor(String&& color, std::optional<float> alpha = std::nullopt);
    void setStrokeColor(float grayLevel, float alpha = 1.0);
    void setStrokeColor(float r, float g, float b, float a);

    void setFillColor(String&& color, std::optional<float> alpha = std::nullopt);
    void setFillColor(float grayLevel, float alpha = 1.0f);
    void setFillColor(float r, float g, float b, float a);

    void beginPath();

    void fill(CanvasFillRule = CanvasFillRule::Nonzero);
    void stroke();
    void clip(CanvasFillRule = CanvasFillRule::Nonzero);

    void fill(Path2D&, CanvasFillRule = CanvasFillRule::Nonzero);
    void stroke(Path2D&);
    void clip(Path2D&, CanvasFillRule = CanvasFillRule::Nonzero);

    bool isPointInPath(double x, double y, CanvasFillRule = CanvasFillRule::Nonzero);
    bool isPointInStroke(double x, double y);

    bool isPointInPath(Path2D&, double x, double y, CanvasFillRule = CanvasFillRule::Nonzero);
    bool isPointInStroke(Path2D&, double x, double y);

    void clearRect(double x, double y, double width, double height);
    void fillRect(double x, double y, double width, double height);
    void strokeRect(double x, double y, double width, double height);

    void setShadow(float width, float height, float blur, const String& color = String(), std::optional<float> alpha = std::nullopt);
    void setShadow(float width, float height, float blur, float grayLevel, float alpha = 1.0);
    void setShadow(float width, float height, float blur, float r, float g, float b, float a);

    void clearShadow();

    ExceptionOr<void> drawImage(CanvasImageSource&&, float dx, float dy);
    ExceptionOr<void> drawImage(CanvasImageSource&&, float dx, float dy, float dw, float dh);
    ExceptionOr<void> drawImage(CanvasImageSource&&, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh);

    ExceptionOr<void> drawElementImage(CanvasElementImageSource&&, float dx, float dy, std::optional<CanvasDrawElementImageOptions>);
    ExceptionOr<void> drawElementImage(CanvasElementImageSource&&, float dx, float dy, float dw, float dh, std::optional<CanvasDrawElementImageOptions>);
    ExceptionOr<void> drawElementImage(CanvasElementImageSource&&, float sx, float sy, float sw, float sh, float dx, float dy, std::optional<CanvasDrawElementImageOptions>);
    ExceptionOr<void> drawElementImage(CanvasElementImageSource&&, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, std::optional<CanvasDrawElementImageOptions>);

    void clearCanvas();

    using StyleVariant = Variant<String, Ref<CanvasGradient>, Ref<CanvasPattern>>;
    StyleVariant strokeStyle() const;
    void setStrokeStyle(String&&);
    void setStrokeStyle(Ref<CanvasGradient>&&);
    void setStrokeStyle(Ref<CanvasPattern>&&);
    StyleVariant fillStyle() const;
    void setFillStyle(String&&);
    void setFillStyle(Ref<CanvasGradient>&&);
    void setFillStyle(Ref<CanvasPattern>&&);

    ExceptionOr<Ref<CanvasGradient>> createLinearGradient(float x0, float y0, float x1, float y1);
    ExceptionOr<Ref<CanvasGradient>> createRadialGradient(float x0, float y0, float r0, float x1, float y1, float r1);
    ExceptionOr<Ref<CanvasGradient>> createConicGradient(float angleInRadians, float x, float y);
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(CanvasImageSource&&, const String& repetition);

    ExceptionOr<Ref<ImageData>> createImageData(ImageData&) const;
    ExceptionOr<Ref<ImageData>> createImageData(int width, int height, std::optional<ImageDataSettings>) const;
    ExceptionOr<Ref<ImageData>> getImageData(int sx, int sy, int sw, int sh, std::optional<ImageDataSettings>) const;
    void putImageData(ImageData&, int dx, int dy);
    void putImageData(ImageData&, int dx, int dy, int dirtyX, int dirtyY, int dirtyWidth, int dirtyHeight);

    void reset();

    bool imageSmoothingEnabled() const { return state().imageSmoothingEnabled; }
    void setImageSmoothingEnabled(bool);

    ImageSmoothingQuality imageSmoothingQuality() const { return state().imageSmoothingQuality; }
    void setImageSmoothingQuality(ImageSmoothingQuality);

    void setPath(Path2D&);
    Ref<Path2D> getPath() const;

    String font() const { return state().fontString(); }

    CanvasTextAlign textAlign() const { return state().canvasTextAlign(); }
    void setTextAlign(CanvasTextAlign);

    CanvasTextBaseline textBaseline() const { return state().canvasTextBaseline(); }
    void setTextBaseline(CanvasTextBaseline);

    using Direction = CanvasDirection;
    Direction direction() const { return state().direction; }
    void setDirection(Direction);

    class FontProxy final : public RefCounted<FontProxy>, public FontSelectorClient {
    public:
        static Ref<FontProxy> create();
        Ref<FontProxy> clone() const;

        virtual ~FontProxy();

        bool realized() const { return m_font.hasFontSelector(); }
        void initialize(FontSelector&, const FontCascade&);
        const FontMetrics& metricsOfPrimaryFont() const LIFETIME_BOUND;
        NODELETE const FontCascadeDescription& fontDescription() const LIFETIME_BOUND;
        float width(const TextRun&, GlyphOverflow* = 0) const;
        void drawBidiText(GraphicsContext&, const TextRun&, const FloatPoint&, FontCascade::CustomFontNotReadyAction) const;

#if ASSERT_ENABLED
        bool isPopulated() const { return m_font.fonts(); }
#endif

        const FontCascade& fontCascade() const LIFETIME_BOUND { return m_font; }

        float letterSpacing() const { return m_font.letterSpacing(); }
        void setLetterSpacing(float letterSpacing) { m_font.setLetterSpacing(letterSpacing); }

        float wordSpacing() const { return m_font.wordSpacing(); }
        void setWordSpacing(float wordSpacing) { m_font.setWordSpacing(wordSpacing); }

        void update(NOESCAPE const ScopedLambda<void(FontCascadeDescription&)>&);

    private:
        FontProxy() = default;

        // Use clone() to create a ref-counted copy.
        FontProxy(const FontProxy&);
        FontProxy& operator=(const FontProxy&);

        void update(FontSelector&);
        void fontsNeedUpdate(FontSelector&) final;

        FontCascade m_font;
    };

    struct State final {
        State();

        State clone() const;

        // Explicit copy constructor definition inhibits these,
        // so we have to explicitly define them.
        State(State&&) = default;
        State& operator=(State&&) = default;

        // If the current stroke/fill style is a color, this is the color string before
        // parsing. We avoid re-parsing if the stroke/fill style is set to the same color.
        // NOTE: they're set only if the color is cacheable (i.e anything not involving
        // currentColor or color-scheme dependant colors). Otherwise it's null.
        String unparsedStrokeColor;
        String unparsedFillColor;

        CanvasStyle strokeStyle;
        CanvasStyle fillStyle;
        // CanvasStyle::gradientPatternVersion() when the drawing context brushes were last set to match the fill and
        // stroke styles, or no version after a style was set. The initial brushes match the initial styles.
        Markable<CanvasStyleVersion> drawingContextStyleVersion { CanvasStyleVersion { } };
        double lineWidth;
        double miterLimit;
        FloatSize shadowOffset;
        Color shadowColor;
        double globalAlpha;
        AffineTransform transform;
        std::optional<AffineTransform> transformInverse;
        Vector<double> lineDash;
        double lineDashOffset;
        float shadowBlur;
        LineCap lineCap;
        LineJoin lineJoin;
        CompositeOperator globalComposite;
        BlendMode globalBlend;
        ImageSmoothingQuality imageSmoothingQuality;
        TextAlign textAlign;
        TextBaseline textBaseline;
        Direction direction;
        bool imageSmoothingEnabled;
        bool hasClip { false };

        String filterString;
        Style::Filter filter;

        String letterSpacing;
        String wordSpacing;
        String lang;

        String unparsedFont;
        Ref<FontProxy> font;
        // The font description `unparsedFont` was resolved against. Relative values in the font
        // shorthand depend on it, so `font` is stale once it no longer matches the canvas element.
        FontCascadeDescription fontResolutionBase;
        // Likewise for the root element's font, which root font relative values depend on.
        FontCascadeDescription rootFontResolutionBase;

        RefPtr<CanvasLayerContextSwitcher> targetSwitcher;

        CanvasLineCap canvasLineCap() const;
        CanvasLineJoin canvasLineJoin() const;
        CanvasTextAlign canvasTextAlign() const;
        CanvasTextBaseline canvasTextBaseline() const;
        CanvasFontKerning canvasFontKerning() const;
        CanvasFontStretch canvasFontStretch() const;
        CanvasFontVariantCaps canvasFontVariantCaps() const;
        CanvasTextRendering canvasTextRendering() const;
        String fontString() const;
        String globalCompositeOperationString() const;
        String shadowColorString() const;

    private:
        // Use clone() to make a copy instead.
        State(const State&) = default;
    };
    const Vector<State, 1>& stateStack() LIFETIME_BOUND;

protected:
    static constexpr auto DefaultFontSize = 10;
    static constexpr auto DefaultFontFamily = "sans-serif"_s;

    const State& state() const LIFETIME_BOUND { return m_stateStack.last(); }
    void realizeSaves();
    State& modifiableState() LIFETIME_BOUND { ASSERT(!m_unrealizedSaveCount || m_stateStack.size() >= MaxSaveCount); return m_stateStack.last(); }

    void carryOverKerningAndTextRendering(FontCascadeDescription&) const;
    AtomString effectiveLanguage() const;

    GraphicsContext* drawingContext() const;
    // The drawing context, or the context of the target switcher, with the fill and stroke brushes set to match the
    // fill and stroke styles.
    GraphicsContext* effectiveDrawingContext();
    // The same context without setting the brushes, for uses that don't depend on them.
    GraphicsContext* effectiveDrawingContextNoSync() const;
    AffineTransform baseTransform() const;

    enum class WillUpdateContentsOption {
        ApplyTransform = 1 << 0,
        ApplyShadow = 1 << 1,
        ApplyClip = 1 << 2,
        ApplyPostProcessing = 1 << 3,
        PreserveCachedContents = 1 << 4,
    };

    static constexpr OptionSet<WillUpdateContentsOption> defaultWillUpdateContentsOptions()
    {
        return {
            WillUpdateContentsOption::ApplyTransform,
            WillUpdateContentsOption::ApplyShadow,
            WillUpdateContentsOption::ApplyClip,
            WillUpdateContentsOption::ApplyPostProcessing,
        };
    }

    static constexpr OptionSet<WillUpdateContentsOption> defaultWillUpdateContentsOptionsWithoutPostProcessing()
    {
        return {
            WillUpdateContentsOption::ApplyTransform,
            WillUpdateContentsOption::ApplyShadow,
            WillUpdateContentsOption::ApplyClip,
        };
    }
    void willUpdateContents(std::optional<FloatRect>, OptionSet<WillUpdateContentsOption> = defaultWillUpdateContentsOptions());
    void willUpdateContents(GraphicsContext& effectiveContext, std::optional<FloatRect>, OptionSet<WillUpdateContentsOption> = defaultWillUpdateContentsOptions());
    void willUpdateEntireContents(OptionSet<WillUpdateContentsOption> options = defaultWillUpdateContentsOptions());

    virtual std::optional<Style::Filter> setFilterStringWithoutUpdatingStyle(const String&) { return std::nullopt; }

    virtual RefPtr<Filter> createFilter(const FloatRect&) const { return nullptr; }
    virtual IntOutsets calculateFilterOutsets(const FloatRect&) const { return { }; }

    static String normalizeSpaces(const String&);

    bool canDrawText(double x, double y, bool fill, std::optional<double> maxWidth = std::nullopt);
    void drawTextUnchecked(const TextRun&, double x, double y, bool fill, std::optional<double> maxWidth = std::nullopt);

    Ref<TextMetrics> measureTextInternal(const TextRun&);

    bool usesCSSCompatibilityParseMode() const { return m_usesCSSCompatibilityParseMode; }

    void updateStateTransform(const AffineTransform&);

    RefPtr<ImageBuffer> allocateImageBuffer() const;
    RefPtr<ImageBuffer> createCompatibleImageBuffer(GraphicsContext&, const FloatSize&) const;
    bool hasCreatedImageBuffer() const { return m_hasCreatedImageBuffer; }
    ImageBuffer* buffer() const;
    RefPtr<ImageBuffer> makeRenderingResultsAvailable(ShouldApplyPostProcessingToDirtyRect = ShouldApplyPostProcessingToDirtyRect::Yes);
    RefPtr<ImageBuffer> createImageForNoiseInjection() const;
    void didUpdateCanvasSizeProperties(bool) override;

private:
    struct CachedContentsTransparent {
    };
    struct CachedContentsUnknown {
    };
    struct CachedContentsImageData {
        CachedContentsImageData(CanvasRenderingContext2DBase&, Ref<ArrayPixelBuffer>);

        Ref<ArrayPixelBuffer> imageData;
        DeferrableOneShotTimer evictionTimer;
    };

    void applyLineDash() const;
    void invalidateCachedContents(OptionSet<WillUpdateContentsOption>);
    void notifyCanvasEntireContentsWillChange(ShouldApplyPostProcessingToDirtyRect);
    GraphicsContext* effectiveDrawingContextSync();
    // For CanvasFilterContextSwitcher, which sets a target switcher for one draw and then sets back the previous
    // one. The draw does not save() or restore(), so the target switcher is set without realizeSaves(), in the
    // state that unrealized saves share with the level below.
    void setTargetSwitcherForDraw(RefPtr<CanvasLayerContextSwitcher>&&);
    void setShadow(const FloatSize& offset, float blur, const Color&);
    void applyShadow();
    NODELETE bool shouldDrawShadows() const;

    bool delegatesDisplay() const final;
    bool needsPreparationForDisplay() const final;
    void prepareForDisplay() final;

    void clearAccumulatedDirtyRect() final;
    NODELETE bool isEntireBackingStoreDirty() const;
    FloatRect backingStoreBounds() const { return FloatRect { { }, FloatSize { canvasBase().size() } }; }

    PixelFormat pixelFormat() const final;
    ColorSpace colorSpace() const final;
    bool willReadFrequently() const final;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    bool canStoreEDRContent() const { return m_canStoreEDRContent; }
    bool shouldShowEDRContent() const { return m_shouldShowEDRContent; }
    PlatformDynamicRangeLimit effectiveDynamicRangeLimit() const;
    bool isHDR() const final;
#endif

#if ENABLE(PIXEL_FORMAT_RGBA16F)
    void setDynamicRangeLimit(PlatformDynamicRangeLimit) final;
    std::optional<double> getEffectiveDynamicRangeLimitValue() const final;
    RasterDrawingOptions drawingOptionsForDisplay() const final;
#endif

    void realizeSavesLoop();
    void setStrokeColorImpl(Color&& color, String&& unparsedColor = { });
    void setFillColorImpl(Color&& color, String&& unparsedColor = { });

    ExceptionOr<RefPtr<CanvasPattern>> createPattern(const DrawableImage&, bool originClean, bool repeatX, bool repeatY);
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(HTMLImageElement&, bool repeatX, bool repeatY);
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(SVGImageElement&, bool repeatX, bool repeatY);
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(CanvasBase&, bool repeatX, bool repeatY);
#if ENABLE(VIDEO)
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(HTMLVideoElement&, bool repeatX, bool repeatY);
#endif
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(ImageBitmap&, bool repeatX, bool repeatY);
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(CSSStyleImageValue&, bool repeatX, bool repeatY);
#if ENABLE(WEB_CODECS)
    ExceptionOr<RefPtr<CanvasPattern>> createPattern(WebCodecsVideoFrame&, bool repeatX, bool repeatY);
#endif

    ExceptionOr<void> drawImage(HTMLImageElement&, const FloatRect& srcRect, const FloatRect& dstRect);
    ExceptionOr<void> drawImage(HTMLImageElement&, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator&, const BlendMode&);
    ExceptionOr<void> drawImage(SVGImageElement&, const FloatRect& srcRect, const FloatRect& dstRect);
    ExceptionOr<void> drawImage(SVGImageElement&, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator&, const BlendMode&);
    ExceptionOr<void> drawImage(CanvasBase&, const FloatRect& srcRect, const FloatRect& dstRect);
    ExceptionOr<void> drawImage(Document&, const DrawableImage&, const FloatRect& srcRect, const FloatRect& dstRect, const CompositeOperator&, const BlendMode&);
#if ENABLE(VIDEO)
    ExceptionOr<void> drawImage(HTMLVideoElement&, const FloatRect& srcRect, const FloatRect& dstRect);
#endif
    ExceptionOr<void> drawImage(CSSStyleImageValue&, const FloatRect& srcRect, const FloatRect& dstRect);
    ExceptionOr<void> drawImage(ImageBitmap&, const FloatRect& srcRect, const FloatRect& dstRect);
#if ENABLE(WEB_CODECS)
    ExceptionOr<void> drawImage(WebCodecsVideoFrame&, const FloatRect& srcRect, const FloatRect& dstRect);
#endif

    // A missing source rect is the element's border box; a missing destination size is the source size in canvas grid coordinates.
    ExceptionOr<void> drawElementImage(const CanvasElementImageSource&, std::optional<FloatRect> srcRect, const FloatPoint& dstLocation, std::optional<FloatSize> dstSize, std::optional<CanvasDrawElementImageOptions>);
    ExceptionOr<void> drawElementSnapshot(RefPtr<HTMLCanvasElement>, RefPtr<Element>, const CanvasElementSnapshot&, const FloatRect& srcRect, const FloatRect& dstRect, bool hasExplicitSourceRect, std::optional<CanvasDrawElementImageOptions>);
    ExceptionOr<AffineTransform> drawElementSnapshot(const CanvasElementSnapshot&, const FloatRect& srcRect, const FloatRect& dstRect);

    void beginCompositeLayer();
    void endCompositeLayer();

    void fillInternal(const Path&, CanvasFillRule);
    void strokeInternal(const Path&);
    void clipInternal(const Path&, CanvasFillRule);

    bool isPointInPathInternal(const Path&, double x, double y, CanvasFillRule);
    bool isPointInStrokeInternal(const Path&, double x, double y);

    Path transformAreaToDevice(const Path&) const;
    Path transformAreaToDevice(const FloatRect&) const;
    NODELETE bool rectContainsCanvas(const FloatRect&) const;

    template<class T> IntRect calculateCompositingBufferRect(const T&, IntSize*);
    void compositeBuffer(ImageBuffer&, const IntRect&, CompositeOperator);

    NODELETE FloatRect inflatedStrokeRect(const FloatRect&) const;

    void fullCanvasCompositedDraw(const FloatRect& destination, CompositeOperator, const auto& draw);

    RefPtr<ImageBuffer> surfaceBufferToImageBuffer(SurfaceBuffer) final;
    RefPtr<NativeImage> surfaceBufferToNativeImage(SurfaceBuffer) final;
    bool isSurfaceBufferTransparentBlack(SurfaceBuffer) const override;
    RefPtr<GraphicsLayerContentsDisplayDelegate> layerContentsDisplayDelegate() override;
    void clearContentsFromLayer() final;
    bool hasDeferredOperations() const final;
    void flushDeferredOperations() final;

    bool drawRecordingForPrinting(GraphicsContext&, const FloatRect&) final;
    void stopRecordingForPrinting() final;
    bool shouldRecordForPrinting() const;
    // Call only right after the whole canvas is cleared.
    void startRecordingForPrinting();

    // The relationship between FontCascade and CanvasRenderingContext2D::FontProxy must hold certain invariants.
    // Therefore, all font operations must pass through the proxy.
    virtual const FontProxy* fontProxy() { return nullptr; }
    virtual AtomString inheritedLanguage() const { return nullAtom(); }

    FloatPoint textOffset(float width, TextDirection);

    RefPtr<ArrayPixelBuffer> cacheImageDataIfPossible(const ImageData&, const IntRect& sourceRect, const IntPoint& destinationPosition);
    RefPtr<ImageData> makeImageDataIfContentsCached(const IntRect& sourceRect, PixelFormat, PredefinedColorSpace) const;
    void evictCachedImageData();

    static constexpr unsigned MaxSaveCount = 1024 * 16;
    mutable RefPtr<ImageBuffer> m_buffer;
    RefPtr<NativeImage> m_bufferNativeImage;
    std::unique_ptr<CanvasPrintRecorder> m_printRecorder;

    // When layers are opened, m_stateStack contains target switchers where the top
    // targetSwitcher on the stack draws to the targetSwitcher under it, ... until
    // it eventually draws to m_buffer. So m_stateStack has to be freed in the stack
    // order (top in stack/last in vector first, bottom in stack/first in vector last),
    // then m_buffer can be freed after.
    Vector<State, 1> m_stateStack;

    FloatRect m_dirtyRect;
    unsigned m_unrealizedSaveCount { 0 };
    bool m_usesCSSCompatibilityParseMode;
    mutable Variant<CachedContentsTransparent, CachedContentsUnknown, CachedContentsImageData> m_cachedContents;
    const CanvasRenderingContext2DSettings m_settings;
    bool m_hasDeferredOperations { false };
    mutable bool m_hasCreatedImageBuffer { false };
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    const bool m_canStoreEDRContent;
    const bool m_shouldShowEDRContent;
    PlatformDynamicRangeLimit m_dynamicRangeLimit { PlatformDynamicRangeLimit::initialValue() };
#endif
};

// While the version matches, the brushes of the effective drawing context match the styles: a target switcher context
// copies the brushes of the context it draws into, or draws into it.
inline GraphicsContext* CanvasRenderingContext2DBase::effectiveDrawingContext()
{
    if (state().drawingContextStyleVersion == CanvasStyle::gradientPatternVersion()) [[likely]]
        return effectiveDrawingContextNoSync();
    return effectiveDrawingContextSync();
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_CANVASRENDERINGCONTEXT(WebCore::CanvasRenderingContext2DBase, is2dBase())
