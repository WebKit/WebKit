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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/RenderStyleConstants.h>
#include <WebCore/StyleCounterStyle.h>
#include <WebCore/StyleImageWrapper.h>
#include <WebCore/StyleString.h>
#include <WebCore/StyleValueTypes.h>

namespace WebCore {

namespace CSS {
struct Content;
}

namespace Style {

// <leader()>            = leader( <leader-type> )
// <target>              = <target-counter()> | <target-counters()> | <target-text()>
// <counter>             = <counter()> | <counters()>
// <quote>               = open-quote | close-quote | no-open-quote | no-close-quote
// <content-replacement> = <image>
// <content-list>        = [ <string> | contents | <image> | <counter> | <quote> | <target> | <leader()> ]+
// <alt-content>         = [ <string> | <counter> ]+

// <'content'>           = normal | none | [ <content-replacement> | <content-list> ] [/ <alt-content> ]?
// https://www.w3.org/TR/css-content-3/#propdef-content

// MISSING from <content-list>:
//    contents
//    <leader()>
//    <target>

struct ContentText {
    String text;

    bool operator==(const ContentText&) const = default;
};
DEFINE_TYPE_WRAPPER_GET(ContentText, text);

struct ContentImage {
    ImageWrapper image;

    bool operator==(const ContentImage&) const = default;
};
DEFINE_TYPE_WRAPPER_GET(ContentImage, image);

struct ContentCounter {
    using CounterFunction = FunctionNotation<CSSValueID::Counter, CommaSeparatedTuple<CustomIdent, std::optional<CounterStyle>>>;
    using CountersFunction = FunctionNotation<CSSValueID::Counters, CommaSeparatedTuple<CustomIdent, String, std::optional<CounterStyle>>>;

    CustomIdent identifier;
    String separator;
    CounterStyle style;

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&...) const;

    bool operator==(const ContentCounter&) const = default;
};

struct ContentQuote {
    QuoteType quote;

    bool operator==(const ContentQuote&) const = default;
};
DEFINE_TYPE_WRAPPER_GET(ContentQuote, quote);

struct ContentGlyph {
    SynthesizedGlyph glyph;

    bool operator==(const ContentGlyph&) const = default;
};
DEFINE_TYPE_WRAPPER_GET(ContentGlyph, glyph);

struct Content {
    using Text = ContentText;
    using Image = ContentImage;
    using Counter = ContentCounter;
    using Quote = ContentQuote;
    using Glyph = ContentGlyph;
    using VisibleContentListItem = Variant<Text, Image, Counter, Quote, Glyph>;
    using VisibleContentList = SpaceSeparatedFixedVector<VisibleContentListItem>;
    using AltContentListItem = Variant<Text, Counter>;
    using AltContentList = SpaceSeparatedFixedVector<AltContentListItem>;

    // FIXME: This struct could be optimized down to a pointer when unused by using TrailingArray.
    struct Data {
        VisibleContentList visible;
        std::optional<AltContentList> alt;

        bool operator==(const Data&) const = default;
    };

    Content(CSS::Keyword::None keyword)
        : m_value { keyword }
    {
    }

    Content(CSS::Keyword::Normal keyword)
        : m_value { keyword }
    {
    }

    Content(Data&& data)
        : m_value { WTF::move(data) }
    {
    }

    bool isNone() const { return WTF::holdsAlternative<CSS::Keyword::None>(m_value); }
    bool isNormal() const { return WTF::holdsAlternative<CSS::Keyword::Normal>(m_value); }
    bool isData() const { return WTF::holdsAlternative<Data>(m_value); }

    const Data* tryData() const LIFETIME_BOUND
    {
        return std::get_if<Data>(&m_value);
    }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        return WTF::switchOn(m_value, std::forward<F>(f)...);
    }

    // Null when there is no alternative text. Counters are left out, RenderCounter::altText() resolves them.
    WTF::String altText() const;
    const AltContentList* tryAltContent() const LIFETIME_BOUND;

    // css-content-3 <content-replacement>: a single image and nothing else.
    // Whether the box is actually replaced depends on what it is, see ComputedStyle::contentReplacementImage().
    NODELETE Style::Image* tryReplacementImage() const;

    bool operator==(const Content&) const = default;

private:
    // FIXME: If Data is converted to be pointer sized when unused using TrailingArray (see above), this can be converted to use a CompactVariant.
    Variant<CSS::Keyword::None, CSS::Keyword::Normal, Data> m_value;
};

template<size_t I> const auto& get(const Content::Data& value LIFETIME_BOUND)
{
    if constexpr (!I)
        return value.visible;
    else if constexpr (I == 1)
        return value.alt;
}

template<typename... F> decltype(auto) ContentCounter::switchOn(NOESCAPE F&&... f) const
{
    auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

    if (separator.value.isEmpty()) {
        return visitor(CounterFunction {
            .parameters = {
                identifier,
                style != CSSValueID::Decimal ? std::make_optional(style) : std::nullopt
            }
        });
    } else {
        return visitor(CountersFunction {
            .parameters = {
                identifier,
                separator,
                style != CSSValueID::Decimal ? std::make_optional(style) : std::nullopt
            }
        });
    }
}

// MARK: - Conversion

template<> struct ToCSS<Content> { auto operator()(const Content&, const Style::ComputedStyle&) -> CSS::Content; };
template<> struct ToStyle<CSS::Content> { auto operator()(const CSS::Content&, const BuilderState&) -> Content; };

template<> struct CSSValueConversion<Content> { auto operator()(BuilderState&, const CSSValue&) -> Content; };
template<> struct CSSValueCreation<Content> { Ref<CSSValue> operator()(CSSValuePool&, const Style::ComputedStyle&, const Content&); };

} // namespace Style
} // namespace WebCore

DEFINE_SLASH_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::Style::Content::Data, 2)
DEFINE_TUPLE_LIKE_CONFORMANCE_FOR_TYPE_WRAPPER(WebCore::Style::Content::Text)
DEFINE_TUPLE_LIKE_CONFORMANCE_FOR_TYPE_WRAPPER(WebCore::Style::Content::Image)
DEFINE_TUPLE_LIKE_CONFORMANCE_FOR_TYPE_WRAPPER(WebCore::Style::Content::Quote)
DEFINE_TUPLE_LIKE_CONFORMANCE_FOR_TYPE_WRAPPER(WebCore::Style::Content::Glyph)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::Content::Counter)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::Content)
