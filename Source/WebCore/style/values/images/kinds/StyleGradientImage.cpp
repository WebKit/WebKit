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

#include "config.h"
#include "StyleGradientImage.h"

#include "CSSGradientValue.h"
#include "DeprecatedCSSOMValue.h"
#include "GeneratedImage.h"
#include "GradientImage.h"
#include "NodeRenderStyle.h"
#include "RenderElement.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StylePrimitiveNumericTypes+Conversions.h"

namespace WebCore {
namespace Style {

GradientImage::GradientImage(Gradient&& gradient)
    : GeneratedImage { Type::GradientImage, GradientImage::isFixedSize }
    , m_gradient { WTF::move(gradient) }
    , m_stopsAreCacheable { stopsAreCacheable(m_gradient) }
{
}

GradientImage::~GradientImage() = default;

bool GradientImage::operator==(const Image& other) const
{
    auto* otherGradientImage = dynamicDowncast<GradientImage>(other);
    return otherGradientImage && equals(*otherGradientImage);
}

bool GradientImage::equals(const GradientImage& other) const
{
    return m_gradient == other.m_gradient;
}

Ref<CSSValue> GradientImage::computedStyleValue(const Style::ComputedStyle& style) const
{
    return CSSGradientValue::create(toCSS(m_gradient, style));
}

Ref<DeprecatedCSSOMValue> GradientImage::computedStyleDeprecatedCSSOMValue(CSSValuePool&, const Style::ComputedStyle& style, CSSStyleDeclaration& owner) const
{
    return computedStyleValue(style)->createDeprecatedCSSOMWrapper(owner);
}

bool GradientImage::isPending() const
{
    return false;
}

void GradientImage::load(CachedResourceLoader&, const ResourceLoaderOptions&)
{
}

RefPtr<WebCore::Image> GradientImage::image(const RenderElement* renderer, const FloatSize& size, const GraphicsContext&, bool isForFirstLine) const
{
    if (!renderer)
        return &WebCore::Image::nullImage();

    if (size.isEmpty())
        return nullptr;

    CheckedRef style = isForFirstLine ? renderer->firstLineStyle() : renderer->style();

    auto& colorFilter = style->appleColorFilter();
    if (m_stopsAreCacheable) {
        if (auto* result = const_cast<GradientImage&>(*this).cachedImageForSize(size, colorFilter))
            return result;
    }

    auto gradient = createPlatformGradient(m_gradient, size, style);

    auto newImage = WebCore::GradientImage::create(WTF::move(gradient), size);
    if (m_stopsAreCacheable)
        const_cast<GradientImage&>(*this).saveCachedImageForSize(size, colorFilter, newImage);
    return newImage;
}

auto GradientImage::cachedGradientsForTesting() const -> Vector<CachedGradientForTesting>
{
    Vector<CachedGradientForTesting> result;
    forEachCachedImageForTesting([&](FloatSize size, bool hasColorFilter, WebCore::GeneratedImage& image) {
        auto patternBufferIdentifier = protect(downcast<WebCore::GradientImage>(image))->patternBufferIdentifierForTesting();
        result.append({
            size.width(),
            size.height(),
            hasColorFilter,
            patternBufferIdentifier ? patternBufferIdentifier->toUInt64() : 0,
        });
    });
    std::ranges::stable_sort(result, [](auto& a, auto& b) {
        return std::pair { a.width, a.height } < std::pair { b.width, b.height };
    });
    return result;
}

bool GradientImage::knownToBeOpaque(const RenderElement& renderer) const
{
    return isOpaque(m_gradient, renderer.style());
}

FloatSize GradientImage::fixedSize(const RenderElement&) const
{
    return { };
}

} // namespace Style
} // namespace WebCore
