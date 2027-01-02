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

#include "config.h"
#include "StyleContent.h"

#include "CSSContentValue.h"
#include "CSSKeywordValue.h"
#include "StyleBuilderChecking.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleInvalidImage.h"
#include "StyleValueTypes+CSSValueConversion.h"

namespace WebCore::Style {

const Content::AltContentList* Content::tryAltContent() const
{
    auto* contentData = tryData();
    return contentData && contentData->alt ? &*contentData->alt : nullptr;
}

WTF::String Content::altText() const
{
    auto* altContent = tryAltContent();
    if (!altContent)
        return { };

    StringBuilder builder;
    for (auto& item : *altContent) {
        if (auto* text = std::get_if<Text>(&item))
            builder.append(text->text.value);
    }
    return builder.toString();
}

Style::Image* Content::tryReplacementImage() const
{
    auto* contentData = tryData();
    if (!contentData || contentData->visible.size() != 1)
        return nullptr;
    auto* image = std::get_if<Image>(&contentData->visible[0]);
    if (!image)
        return nullptr;
    return image->image.value.ptr();
}

// MARK: - Conversion

template<> struct ToCSS<Content::Data> { auto operator()(const Content::Data&, const Style::ComputedStyle&) -> CSS::Content::Data; };
template<> struct ToStyle<CSS::Content::Data> { auto operator()(const CSS::Content::Data&, const BuilderState&) -> Content::Data; };

template<typename ListItem> static ListItem counterToCSS(const Content::Counter& counter, const Style::ComputedStyle& style)
{
    if (counter.separator.value.isEmpty()) {
        return CSS::Content::CounterFunction {
            .parameters = {
                toCSS(counter.identifier, style),
                toCSS(counter.style, style),
            }
        };
    }
    return CSS::Content::CountersFunction {
        .parameters = {
            toCSS(counter.identifier, style),
            toCSS(counter.separator, style),
            toCSS(counter.style, style),
        }
    };
}

static Content::Counter counterToStyle(const CSS::Content::CounterFunction& counterFunction, const BuilderState& state)
{
    return {
        toStyle(counterFunction->identifier, state),
        String { nullString() },
        toStyle(counterFunction->style, state),
    };
}

static Content::Counter counterToStyle(const CSS::Content::CountersFunction& countersFunction, const BuilderState& state)
{
    return {
        toStyle(countersFunction->identifier, state),
        toStyle(countersFunction->separator, state),
        toStyle(countersFunction->style, state),
    };
}

auto ToCSS<Content::Data>::operator()(const Content::Data& value, const Style::ComputedStyle& style) -> CSS::Content::Data
{
    auto computeVisibleContentList = [&] -> CSS::Content::VisibleContentList {
        return CSS::Content::VisibleContentList::map(value.visible, [&](const auto& item) -> CSS::Content::VisibleContentListItem {
            return WTF::switchOn(item,
                [&](const Content::Text& text) -> CSS::Content::VisibleContentListItem {
                    return CSS::Content::Text { toCSS(text.text, style) };
                },
                [&](const Content::Image& image) -> CSS::Content::VisibleContentListItem {
                    return CSS::Content::Image { toCSS(image.image, style) };
                },
                [&](const Content::Counter& counter) -> CSS::Content::VisibleContentListItem {
                    return counterToCSS<CSS::Content::VisibleContentListItem>(counter, style);
                },
                [&](const Content::Quote& quote) -> CSS::Content::VisibleContentListItem {
                    switch (quote.quote) {
                    case QuoteType::OpenQuote:
                        return CSS::Content::Quote { CSS::Keyword::OpenQuote { } };
                    case QuoteType::CloseQuote:
                        return CSS::Content::Quote { CSS::Keyword::CloseQuote { } };
                    case QuoteType::NoOpenQuote:
                        return CSS::Content::Quote { CSS::Keyword::NoOpenQuote { } };
                    case QuoteType::NoCloseQuote:
                        return CSS::Content::Quote { CSS::Keyword::NoCloseQuote { } };
                    }
                    RELEASE_ASSERT_NOT_REACHED();
                },
                [&](const Content::Glyph& glyphItem) -> CSS::Content::VisibleContentListItem {
                    switch (glyphItem.glyph) {
                    case SynthesizedGlyph::PickerUp:
                        return CSS::Content::Glyph { CSS::Keyword::PickerUp { } };
                    case SynthesizedGlyph::PickerDown:
                        return CSS::Content::Glyph { CSS::Keyword::PickerDown { } };
                    }
                    RELEASE_ASSERT_NOT_REACHED();
                }
            );
        });
    };

    auto computeAltContentList = [&] -> std::optional<CSS::Content::AltContentList> {
        if (!value.alt)
            return { };

        return CSS::Content::AltContentList::map(*value.alt, [&](const auto& item) -> CSS::Content::AltContentListItem {
            return WTF::switchOn(item,
                [&](const Content::Text& text) -> CSS::Content::AltContentListItem {
                    return CSS::Content::Text { toCSS(text.text, style) };
                },
                [&](const Content::Counter& counter) -> CSS::Content::AltContentListItem {
                    return counterToCSS<CSS::Content::AltContentListItem>(counter, style);
                }
            );
        });
    };

    return {
        .visible = computeVisibleContentList(),
        .alt = computeAltContentList(),
    };
}

auto ToStyle<CSS::Content::Data>::operator()(const CSS::Content::Data& value, const BuilderState& state) -> Content::Data
{
    auto computeVisibleContentList = [&] -> Content::VisibleContentList {
        return Content::VisibleContentList::map(value.visible, [&](const auto& item) -> Content::VisibleContentListItem {
            return WTF::switchOn(item,
                [&](const CSS::Content::Text& text) -> Content::VisibleContentListItem {
                    return Content::Text { toStyle(text.text, state) };
                },
                [&](const CSS::Content::Image& image) -> Content::VisibleContentListItem {
                    return Content::Image { toStyle(image.image, state) };
                },
                [&](const CSS::Content::CounterFunction& counterFunction) -> Content::VisibleContentListItem {
                    return counterToStyle(counterFunction, state);
                },
                [&](const CSS::Content::CountersFunction& countersFunction) -> Content::VisibleContentListItem {
                    return counterToStyle(countersFunction, state);
                },
                [&](const CSS::Content::Quote& quote) -> Content::VisibleContentListItem {
                    return WTF::switchOn(quote,
                        [](CSS::Keyword::OpenQuote) -> Content::Quote { return { QuoteType::OpenQuote }; },
                        [](CSS::Keyword::CloseQuote) -> Content::Quote { return { QuoteType::CloseQuote }; },
                        [](CSS::Keyword::NoOpenQuote) -> Content::Quote { return { QuoteType::NoOpenQuote }; },
                        [](CSS::Keyword::NoCloseQuote) -> Content::Quote { return { QuoteType::NoCloseQuote }; }
                    );
                },
                [&](const CSS::Content::Glyph& glyphItem) -> Content::VisibleContentListItem {
                    return WTF::switchOn(glyphItem,
                        [](CSS::Keyword::PickerUp) -> Content::Glyph { return { SynthesizedGlyph::PickerUp }; },
                        [](CSS::Keyword::PickerDown) -> Content::Glyph { return { SynthesizedGlyph::PickerDown }; }
                    );
                }
            );
        });
    };

    auto computeAltContentList = [&] -> std::optional<Content::AltContentList> {
        if (!value.alt)
            return { };

        return Content::AltContentList::map(*value.alt, [&](const auto& item) -> Content::AltContentListItem {
            return WTF::switchOn(item,
                [&](const CSS::Content::Text& text) -> Content::AltContentListItem {
                    return Content::Text { toStyle(text.text, state) };
                },
                [&](const CSS::Content::CounterFunction& counterFunction) -> Content::AltContentListItem {
                    return counterToStyle(counterFunction, state);
                },
                [&](const CSS::Content::CountersFunction& countersFunction) -> Content::AltContentListItem {
                    return counterToStyle(countersFunction, state);
                }
            );
        });
    };

    return {
        .visible = computeVisibleContentList(),
        .alt = computeAltContentList(),
    };
}

auto ToCSS<Content>::operator()(const Content& value, const Style::ComputedStyle& style) -> CSS::Content
{
    return WTF::switchOn(value, [&](const auto& alternative) -> CSS::Content { return toCSS(alternative, style); });
}

auto ToStyle<CSS::Content>::operator()(const CSS::Content& value, const BuilderState& state) -> Content
{
    return WTF::switchOn(value, [&](const auto& alternative) -> Content { return toStyle(alternative, state); });
}

auto CSSValueConversion<Content>::operator()(BuilderState& state, const CSSValue& value) -> Content
{
    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (keywordValue->valueID()) {
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        case CSSValueID::None:
            return CSS::Keyword::None { };
        default:
            break;
        }

        state.setCurrentPropertyInvalidAtComputedValueTime();
        return CSS::Keyword::Normal { };
    }

    RefPtr contentValue = requiredDowncast<CSSContentValue>(state, value);
    if (!contentValue)
        return CSS::Keyword::Normal { };

    return toStyle(contentValue->content(), state);
}

Ref<CSSValue> CSSValueCreation<Content>::operator()(CSSValuePool&, const Style::ComputedStyle& style, const Content& value)
{
    return CSSContentValue::create(toCSS(value, style));
}

} // namespace WebCore::Style
