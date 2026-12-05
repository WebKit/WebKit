/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials
 *    provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER “AS IS” AND ANY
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
#include "CSSStyleImageValue.h"

#include "CSSParserContext.h"
#include "CSSSerializationContext.h"
#include "CachedImage.h"
#include "Document.h"
#include "ImageSizingContext.h"
#include <wtf/Borrow.h>

#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSSStyleImageValue);

CSSStyleImageValue::CSSStyleImageValue(Ref<CSSImageValue>&& cssValue, Document& document)
    : m_cssValue(WTF::move(cssValue))
    , m_document(&document)
{
}

void CSSStyleImageValue::serialize(StringBuilder& builder, OptionSet<SerializationArguments>) const
{
    builder.append(m_cssValue->cssText(CSS::defaultSerializationContext()));
}

Document* CSSStyleImageValue::document() const
{
    return m_document.get();
}

std::optional<DrawableImage> CSSStyleImageValue::drawableImage(const ImageSizingContext& sizing) const
{
    RefPtr cachedImage = m_cssValue->cachedImage();
    RefPtr image = cachedImage ? cachedImage->image() : nullptr;
    if (!image)
        return std::nullopt;

    auto rendition = [&] {
        auto& url = m_cssValue->url();
        if (RefPtr document = m_document) {
            auto rendition = ImageRenditionOptions::forDocument(*document);
            rendition.setImageURL(*document, url.resolved, borrow(url.modifiers.linkParameters.value)->span());
            return rendition;
        }
        ImageRenditionOptions rendition;
        rendition.setImageURL(strictCSSParserContext(), url.resolved, borrow(url.modifiers.linkParameters.value)->span());
        return rendition;
    }();
    auto concreteObjectSize = sizing.resolve(image->naturalDimensions());
    return DrawableImage { image.releaseNonNull(), ImageDrawDescriptor { concreteObjectSize, WTF::move(rendition) } };
}

RefPtr<CSSValue> CSSStyleImageValue::toCSSValue() const
{
    return m_cssValue.copyRef();
}

} // namespace WebCore
