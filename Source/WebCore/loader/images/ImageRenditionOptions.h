/*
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/ColorAppearance.h>
#include <WebCore/GraphicsTypes.h>
#include <WebCore/ImageContentSettings.h>
#include <WebCore/ImageDrawDescriptorTypes.h>
#include <WebCore/ImageTypes.h>
#include <WebCore/ParsedImageURL.h>
#include <WebCore/PlatformDynamicRangeLimit.h>
#include <WebCore/StyleLinkParameters.h>
#include <wtf/text/ASCIILiteral.h>

namespace WebCore {

class Document;
struct CSSParserContext;

namespace Style {
class ComputedStyle;
}

// The parts of an ImageDrawDescriptor that change what an image draws, rather than where or how it is
// composited. Caches of an image's output are keyed on these.
struct ImageRenditionOptions {
    ParsedImageURL parsedURL;
    Style::LinkParameters linkParameters { CSS::Keyword::None { } };
    float deviceScaleFactor { 1 };
    IgnoreRootPreserveAspectRatio ignoreRootPreserveAspectRatio { IgnoreRootPreserveAspectRatio::No };
    InterpolationQuality interpolationQuality { InterpolationQuality::Default };
    DrawsHDRContent drawsHDRContent { DrawsHDRContent::No };
    Headroom headroom { Headroom::FromImage };
    PlatformDynamicRangeLimit dynamicRangeLimit { PlatformDynamicRangeLimit::initialValue() };
    UseDarkAppearance useDarkAppearance { UseDarkAppearance::No };
    UseElevatedUserInterfaceLevel useElevatedUserInterfaceLevel { UseElevatedUserInterfaceLevel::No };
    std::optional<ImageContentSettings> contentSettings { };
#if ENABLE(ADAPTIVE_DARK_MODE)
    InvertContent invertContent { InvertContent::FromResource };
#endif

    // Used to create an ImageRenditionOptions when there is no associated URL available. This should be rare, so callers must pass a reason string documenting why it's needed.
    static ImageRenditionOptions withoutURL(ASCIILiteral) { return { }; }

    // Fills in the appearance and settings of the document drawing the image, and the URL of the image with its param() modifiers.
    WEBCORE_EXPORT static ImageRenditionOptions forDocument(const Document&, URL, std::span<const CSS::ParamFunction> urlLinkParameters = { });

    // Like forDocument(), but takes the color-scheme and link-parameters from the style, when there is one.
    WEBCORE_EXPORT static ImageRenditionOptions forStyle(const Document&, const Style::ComputedStyle*, URL, std::span<const CSS::ParamFunction> urlLinkParameters = { });
    WEBCORE_EXPORT static ImageRenditionOptions forStyle(const Document&, const Style::ComputedStyle*, ParsedImageURL, std::span<const CSS::ParamFunction> urlLinkParameters = { });

    // For when there is no document drawing the image. Fills in only the URL of the image with its param() modifiers.
    WEBCORE_EXPORT static ImageRenditionOptions forParserContext(const CSSParserContext&, URL, std::span<const CSS::ParamFunction> urlLinkParameters = { });

    bool operator==(const ImageRenditionOptions&) const = default;

private:
    void setParsedURL(ParsedImageURL, std::span<const CSS::ParamFunction> urlLinkParameters, const Style::LinkParameters& linkParametersProperty = CSS::Keyword::None { });
};

} // namespace WebCore
