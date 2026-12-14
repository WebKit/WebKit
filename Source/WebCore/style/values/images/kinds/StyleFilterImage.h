/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF
 * THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#pragma once

#include "StyleFilter.h"
#include "StyleGeneratedImage.h"
#include "StyleWrappingImageClient.h"

namespace WebCore {

class ImageBuffer;

namespace Style {

class FilterImage final : public GeneratedImage, private WrappingImageClient<FilterImage> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(FilterImage);
public:
    static Ref<FilterImage> create(RefPtr<Image> image, Filter filter)
    {
        return adoptRef(*new FilterImage(WTF::move(image), WTF::move(filter)));
    }
    virtual ~FilterImage();

    // ImageClient.
    void ref() const override final { GeneratedImage::ref(); }
    void deref() const override final { GeneratedImage::deref(); }

    bool operator==(const Image& other) const final;
    bool equals(const FilterImage&) const;
    bool equalInputImages(const FilterImage&) const;

    RefPtr<Image> inputImage() const { return m_image; }
    const Filter& filter() const LIFETIME_BOUND { return m_filter; }

private:
    explicit FilterImage(RefPtr<Image>&&, Filter&&);

    Ref<CSSValue> computedStyleValue(const Style::ComputedStyle&, PropertyValueType) const final;
    Ref<DeprecatedCSSOMValue> computedStyleDeprecatedCSSOMValue(CSSValuePool&, const Style::ComputedStyle&, CSSStyleDeclaration&) const final;
    bool isPending() const final;
    void load(CachedResourceLoader&, const ResourceLoaderOptions&) final;
    bool isOriginClean(SecurityOrigin&) const final;
    ImageDrawResult draw(GraphicsContext&, const RenderElement&, const ImageDrawDescriptor&, const FloatRect& destination, const FloatRect& source, bool isForFirstLine) const final;
    ImageDrawResult drawAsPattern(GraphicsContext&, const RenderElement&, const ImageDrawDescriptor&, const FloatRect& destination, const FloatRect& tile, const AffineTransform&, const FloatPoint& phase, const FloatSize& spacing, bool isForFirstLine) const final;
    ImageDrawResult drawTiled(GraphicsContext&, const RenderElement&, const ImageDrawDescriptor&, const FloatRect& destination, const FloatPoint& phase, const FloatSize& tileSize, const FloatSize& spacing, bool isForFirstLine) const final;
    ImageDrawResult drawNinePiece(GraphicsContext&, const RenderElement&, const ImageDrawDescriptor&, const NinePieceGeometry&) const final;
    bool knownToBeOpaque(const RenderElement&) const final;
    bool containsCurrentColor() const final;
    bool canDrawAtSize(const RenderElement&, const FloatSize&) const final;
    DecodingMode decodingModeForImageDraw(const RenderBoxModelObject&, const PaintInfo&) const final;
    InterpolationQuality interpolationQualityForImageDraw(GraphicsContext&, const RenderElement&, ConcreteObjectSize, const void* layer, const LayoutSize&) const final;
    NaturalDimensions naturalDimensions(const RenderElement&, const ImageSizingContext&) const final;
    bool isAnimated() const override final;
    bool hasAnimation() const override final;
    void startAnimation() override final;
    void stopAnimation() override final;
    void clearAnimationOverride() override final;
    void resetAnimation() override final;
    bool hasHDRContent() const override final;
    void sendInitialNotifications(ImageClient&, const Image& shownImage) const override final;
    void didAddClient(ImageClient&) override final { updateIsClientOfInput(); }
    void didRemoveClient(ImageClient&) override final { updateIsClientOfInput(); }
    void updateIsClientOfInput();

    friend class WrappingImageClient<FilterImage>;
    static constexpr bool wrapsImageUnchanged = false;

    RefPtr<ImageBuffer> resolvedImage(const RenderElement&, const FloatSize&, const GraphicsContext& destinationContext, bool isForFirstLine) const;

    const RefPtr<Image> m_image;
    Filter m_filter;
    bool m_isClientOfInput { false };
};

} // namespace Style
} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_STYLE_IMAGE(FilterImage, isFilterImage)
