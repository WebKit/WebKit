/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/FontSizeAdjust.h>
#include <WebCore/StylePrimitiveNumericTypes.h>

namespace WebCore::Style {

// <'font-size-adjust'> = none | [ [ ex-height | cap-height | ch-width | ic-width | ic-height ]? [ from-font | <number [0,inf]> ] ]
// FIXME: Current spec grammar is `none | <number [0,∞]>`
// https://drafts.csswg.org/css-fonts-4/#propdef-font-size-adjust
struct FontSizeAdjust {
    using Number = Style::Number<CSS::Nonnegative>;
    using Metric = WebCore::FontSizeAdjust::Metric;

    FontSizeAdjust(CSS::Keyword::None)
    {
    }

    FontSizeAdjust(Metric metric, CSS::Keyword::FromFont)
        : m_metric { metric }
        , m_isFromFont { true }
    {
    }

    FontSizeAdjust(Metric metric, Number metricValue)
        : m_metric { metric }
        , m_value { static_cast<float>(metricValue.value) }
    {
    }

    bool isNone() const { return !m_value && !m_isFromFont; }
    bool isFromFont() const { return m_isFromFont; }

    Metric metric() const { return m_metric; }
    std::optional<float> metricValue() const { return m_value; }
    std::optional<float> resolvedMetricValue(const Style::ComputedStyle&) const;

    bool shouldResolveFromFont() const { return m_isFromFont && !m_value; }
    void resolveFromFontIfNeeded(float computedSize, const FontMetrics&);

    bool operator==(const FontSizeAdjust&) const = default;

private:
    Metric m_metric { Metric::ExHeight };
    bool m_isFromFont { false };
    Markable<float> m_value;
};

inline void add(Hasher& hasher, const FontSizeAdjust& fontSizeAdjust)
{
    add(hasher, fontSizeAdjust.metric(), fontSizeAdjust.isFromFont(), fontSizeAdjust.metricValue());
}

// MARK: - Conversion

template<> struct CSSValueConversion<FontSizeAdjust> { auto operator()(BuilderState&, const CSSValue&) -> FontSizeAdjust; };
// NOTE: `FontSizeAdjust` is special-cased to allow resolution of `from-font`.
template<> struct CSSValueCreation<FontSizeAdjust> { auto operator()(CSSValuePool&, const Style::ComputedStyle&, const FontSizeAdjust&) -> Ref<CSSValue>; };

// MARK: - Serialization

// NOTE: `FontSizeAdjust` is special-cased to allow resolution of `from-font`.
template<> struct Serialize<FontSizeAdjust> { void operator()(StringBuilder&, const CSS::SerializationContext&, const Style::ComputedStyle&, const FontSizeAdjust&); };

// MARK: - Platform

template<> struct ToPlatform<FontSizeAdjust> { WebCore::FontSizeAdjust operator()(const FontSizeAdjust& value) { return { value.metric(), value.metricValue() }; } };

inline void FontSizeAdjust::resolveFromFontIfNeeded(float computedSize, const FontMetrics& fontMetrics)
{
    if (shouldResolveFromFont())
        m_value = toPlatform(*this).aspectValue(computedSize, fontMetrics);
}

// MARK: - Blending

template<> struct Blending<FontSizeAdjust> {
    NODELETE bool canBlend(const FontSizeAdjust&, const FontSizeAdjust&);
    NODELETE FontSizeAdjust blend(const FontSizeAdjust&, const FontSizeAdjust&, const BlendingContext&);
};

// MARK: - Logging

TextStream& operator<<(TextStream&, const FontSizeAdjust&);

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontSizeAdjust)
