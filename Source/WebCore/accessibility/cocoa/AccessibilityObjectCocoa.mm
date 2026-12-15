/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#import "config.h"
#import "AccessibilityObjectInlines.h"

#if PLATFORM(COCOA)

#import "AXObjectCacheInlines.h"
#import "ChromeClient.h"
#import "FontCascadeInlines.h"
#import "StyleBaselineShift.h"
#import "StyleComputedStyle.h"
#import "StyleComputedStyle+GettersInlines.h"
#import "StyleShadow.h"
#import "StyleSpeakAs.h"
#import "StyleTextShadow.h"
#import "StyleVerticalAlign.h"
#import "TextIterator.h"
#import <pal/cocoa/SPIConstants.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if PLATFORM(MAC)
#import "WebAccessibilityObjectWrapperMac.h"
#import <AppKit/NSAccessibilityConstants.h>
#else
#import "StyleSpeakAs.h"
#import "WAKResponder.h"
#import "WebAccessibilityObjectWrapperIOS.h"
#endif

namespace WebCore {

void AccessibilityObject::makeFirstResponderForPlatformWidget(ChromeClient& client, Widget& widget)
{
    client.makeFirstResponder((NSResponder *)protect(widget.platformWidget()).get());
}

Style::SpeakAs AccessibilityObject::speakAs() const
{
    if (auto* style = this->style())
        return style->speakAsOutOfLine();
    return CSS::Keyword::Normal { };
}

FloatPoint AccessibilityObject::screenRelativePosition() const
{
    auto rect = snappedIntRect(elementRect());
    // The Cocoa accessibility API wants the lower-left corner.
    return convertRectToPlatformSpace(FloatRect(FloatPoint(rect.x(), rect.maxY()), FloatSize()), AccessibilityConversionSpace::Screen).location();
}

AXTextMarkerRange AccessibilityObject::textMarkerRangeForNSRange(const NSRange& range) const
{
    if (range.location == NSNotFound)
        return { };

    if (!isTextControl())
        return { visiblePositionForIndex(range.location), visiblePositionForIndex(range.location + range.length) };

    if (range.location + range.length > text().length())
        return { };

    if (CheckedPtr cache = axObjectCache()) {
        auto start = cache->characterOffsetForIndex(range.location, this);
        auto end = cache->characterOffsetForIndex(range.location + range.length, this);
        return cache->rangeForUnorderedCharacterOffsets(start, end);
    }
    return { };
}

std::optional<NSRange> AccessibilityObject::visibleCharacterRange() const
{
    std::optional range = simpleRange();
    if (!range)
        return std::nullopt;

    auto contentRect = unobscuredContentRect();
    auto elementRect = snappedIntRect(this->elementRect());
    return makeNSRange(visibleCharacterRangeInternal(*range, contentRect, elementRect));
}

// NSAttributedString support.

static constexpr UniChar attachmentCharacterValue = 0xfffc;

static void addObjectWrapperToArray(const AccessibilityObject& object, NSMutableArray *array)
{
    RetainPtr wrapper = object.wrapper();
    if (!wrapper)
        return;

    // Don't add the same object twice.
    if ([array containsObject:wrapper])
        return;

#if PLATFORM(IOS_FAMILY)
    // Explicitly set that this is a new element, in case other logic tries to override.
    [wrapper setValue:@YES forKey:@"isAccessibilityElement"];
#endif

    [array addObject:wrapper];
}

void attributedStringSetNumber(NSMutableAttributedString *attrString, NSString *attribute, NSNumber *number, const NSRange& range)
{
    if (!attributedStringContainsRange(attrString, range))
        return;

    if (number)
        [attrString addAttribute:attribute value:number range:range];
}

static void attributedStringAppendWrapper(NSMutableAttributedString *attrString, WebAccessibilityObjectWrapper *wrapper)
{
    const auto attachmentCharacter = attachmentCharacterValue;
    [attrString appendAttributedString:adoptNS([[NSMutableAttributedString alloc] initWithString:[NSString stringWithCharacters:&attachmentCharacter length:1]
#if PLATFORM(MAC)
        attributes:@{ NSAccessibilityAttachmentTextAttribute : (__bridge id)adoptCF(NSAccessibilityCreateAXUIElementRef(wrapper)).get() }
#else
        attributes:@{ PAL::UIAccessibilityTokenAttachment : wrapper }
#endif
    ]).get()];
}

RetainPtr<NSArray> AccessibilityObject::contentForRange(const SimpleRange& range, SpellCheck spellCheck) const
{
    auto result = adoptNS([[NSMutableArray alloc] init]);

    // Iterate over the range to build the AX attributed strings.
    TextIterator it = textIteratorIgnoringFullSizeKana(range);
    for (; !it.atEnd(); it.advance()) {
        Ref node = it.range().start.container;

        // Non-zero length means textual node, zero length means replaced node (AKA "attachments" in AX).
        if (it.text().length()) {
            auto listMarkerText = listMarkerTextForNodeAndPosition(node.ptr(), makeContainerOffsetPosition(it.range().start));
            if (!listMarkerText.isEmpty()) {
                if (auto attrString = attributedStringCreate(node.get(), listMarkerText, it.range(), SpellCheck::No))
                    [result addObject:attrString.get()];
            }

            if (auto attrString = attributedStringCreate(node.get(), it.text(), it.range(), spellCheck))
                [result addObject:attrString.get()];
        } else {
            if (RefPtr replacedNode = it.node()) {
                CheckedPtr cache = axObjectCache();
                if (RefPtr object = cache ? cache->getOrCreate(*replacedNode) : nullptr)
                    addObjectWrapperToArray(*object, result.get());
            }
        }
    }

    return result;
}

RetainPtr<NSAttributedString> AccessibilityObject::attributedStringForTextMarkerRange(AXTextMarkerRange&& textMarkerRange, SpellCheck spellCheck) const
{
    auto range = textMarkerRange.simpleRange();
    return range ? attributedStringForRange(*range, spellCheck) : nil;
}

RetainPtr<NSAttributedString> AccessibilityObject::attributedStringForRange(const SimpleRange& range, SpellCheck spellCheck) const
{
    auto result = adoptNS([[NSMutableAttributedString alloc] init]);

    auto contents = contentForRange(range, spellCheck);
    for (id content in contents.get()) {
        if (RetainPtr wrapper = dynamic_objc_cast<WebAccessibilityObjectWrapper>(content)) {
            attributedStringAppendWrapper(result.get(), wrapper);
            continue;
        }

        if (RetainPtr attributedString = dynamic_objc_cast<NSAttributedString>(content))
            [result appendAttributedString:attributedString];
    }

    return result;
}

RetainPtr<CTFontRef> fontFrom(const Style::ComputedStyle& style)
{
    return style.primaryFont().ctFont();
}

Color textColorFrom(const Style::ComputedStyle& style)
{
    return style.visitedDependentColor();
}

Color backgroundColorFrom(const Style::ComputedStyle& style)
{
    return style.visitedDependentBackgroundColor();
}

RetainPtr<CTFontRef> AccessibilityObject::font() const
{
    const CheckedPtr style = this->style();
    return style ? fontFrom(*style) : nil;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
FontOrientation AccessibilityObject::fontOrientation() const
{
    if (CheckedPtr style = this->style())
        return style->fontAndGlyphOrientation().first;
    return FontOrientation::Horizontal;
}
#endif

Color AccessibilityObject::textColor() const
{
    const CheckedPtr style = this->style();
    return style ? textColorFrom(*style) : Color();
}

Color AccessibilityObject::backgroundColor() const
{
    const CheckedPtr style = this->style();
    return style ? backgroundColorFrom(*style) : Color();
}

bool AccessibilityObject::isSubscript() const
{
    const CheckedPtr style = this->style();
    RefPtr document = this->document();
    if (!style || !document)
        return false;
    // With 'vertical-align' as the CSS Inline 3 shorthand, sub comes from 'baseline-shift'.
    if (document->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]]
        return style->baselineShift().isSub();
    return WTF::holdsAlternative<CSS::Keyword::Sub>(Style::effectiveVerticalAlign(*style, document->settings().cssVerticalAlignShorthandEnabled()));
}

bool AccessibilityObject::isSuperscript() const
{
    const CheckedPtr style = this->style();
    RefPtr document = this->document();
    if (!style || !document)
        return false;
    // With 'vertical-align' as the CSS Inline 3 shorthand, super comes from 'baseline-shift'.
    if (document->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]]
        return style->baselineShift().isSuper();
    return WTF::holdsAlternative<CSS::Keyword::Super>(Style::effectiveVerticalAlign(*style, document->settings().cssVerticalAlignShorthandEnabled()));
}

bool AccessibilityObject::hasTextShadow() const
{
    const CheckedPtr style = this->style();
    return style && !style->textShadowOutOfLine().isNone();
}

LineDecorationStyle AccessibilityObject::lineDecorationStyle() const
{
    CheckedPtr renderer = this->renderer();
    return renderer ? LineDecorationStyle(*renderer) : LineDecorationStyle();
}

AttributedStringStyle AccessibilityObject::stylesForAttributedString() const
{
    const CheckedPtr style = this->style();
    if (!style)
        return { };

    // With 'vertical-align' as the CSS Inline 3 shorthand, sub and super come from 'baseline-shift'.
    bool subscript = false;
    bool superscript = false;
    if (RefPtr document = this->document()) {
        if (document->settings().cssVerticalAlignShorthandEnabled()) [[unlikely]] {
            subscript = style->baselineShift().isSub();
            superscript = style->baselineShift().isSuper();
        } else {
            auto alignment = Style::effectiveVerticalAlign(*style, document->settings().cssVerticalAlignShorthandEnabled());
            subscript = WTF::holdsAlternative<CSS::Keyword::Sub>(alignment);
            superscript = WTF::holdsAlternative<CSS::Keyword::Super>(alignment);
        }
    }

    return {
        fontFrom(*style),
        textColorFrom(*style),
        backgroundColorFrom(*style),
        subscript,
        superscript,
        !style->textShadowOutOfLine().isNone(),
        lineDecorationStyle()
    };
}

} // namespace WebCore

#endif // PLATFORM(COCOA)
