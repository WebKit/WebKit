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
#include "StyleNamedImage.h"

#include "CSSNamedImageValue.h"
#include "DeprecatedCSSOMValue.h"
#include "NamedImageGeneratedImage.h"
#include "RenderElement.h"

#if ENABLE(AX_CUSTOM_COLOR_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

#if ENABLE(AX_CUSTOM_COLOR_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {
namespace Style {

NamedImage::NamedImage(CustomIdent&& name)
    : GeneratedImage { Type::NamedImage, NamedImage::isFixedSize }
    , m_name { WTF::move(name) }
{
}

NamedImage::~NamedImage() = default;

bool NamedImage::operator==(const Image& other) const
{
    auto* otherNamedImage = dynamicDowncast<NamedImage>(other);
    return otherNamedImage && equals(*otherNamedImage);
}

bool NamedImage::equals(const NamedImage& other) const
{
    return m_name == other.m_name;
}

Ref<CSSValue> NamedImage::computedStyleValue(const Style::ComputedStyle& style) const
{
    return CSSNamedImageValue::create(toCSS(m_name, style));
}

Ref<DeprecatedCSSOMValue> NamedImage::computedStyleDeprecatedCSSOMValue(CSSValuePool&, const Style::ComputedStyle& style, CSSStyleDeclaration& owner) const
{
    return computedStyleValue(style)->createDeprecatedCSSOMWrapper(owner);
}

bool NamedImage::isPending() const
{
    return false;
}

void NamedImage::load(CachedResourceLoader&, const ResourceLoaderOptions&)
{
}

static WTF::String adjustNamedImage(const RenderElement& renderer, const AtomString& name)
{
#if ENABLE(AX_CUSTOM_COLOR_MODE)
    return AXCustomColorModeController::adjustNamedImage(renderer, name);
#else
    UNUSED_PARAM(renderer);
    return name;
#endif
}

RefPtr<WebCore::Image> NamedImage::image(const RenderElement* renderer, const FloatSize& size, const GraphicsContext&, bool) const
{
    if (!renderer)
        return &WebCore::Image::nullImage();

    if (size.isEmpty())
        return nullptr;

    return NamedImageGeneratedImage::create(adjustNamedImage(*renderer, m_name.value), size);
}

bool NamedImage::knownToBeOpaque(const RenderElement&) const
{
    return false;
}

FloatSize NamedImage::fixedSize(const RenderElement&) const
{
    return { };
}

} // namespace Style
} // namespace WebCore
