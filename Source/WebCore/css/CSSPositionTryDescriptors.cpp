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
 * PROFITS;OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CSSPositionTryDescriptors.h"

#include "CSSPositionTryRule.h"
#include "CSSStyleSheet.h"
#include "ExceptionOr.h"
#include "JSCSSPositionTryDescriptors.h"
#include "StyleDocumentScope.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(CSSPositionTryDescriptors);

CSSPositionTryDescriptors::CSSPositionTryDescriptors(MutableStyleProperties& propertySet, CSSPositionTryRule& parentRule)
    : PropertySetCSSDescriptors(propertySet, parentRule)
{
}

CSSPositionTryDescriptors::~CSSPositionTryDescriptors() = default;

StyleRuleType CSSPositionTryDescriptors::ruleType() const
{
    return StyleRuleType::PositionTry;
}

// MARK: - Descriptors

// @position-try 'margin'
String CSSPositionTryDescriptors::margin() const
{
    return getPropertyValueInternal(CSSPropertyID::Margin);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMargin(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Margin, value, IsImportant::No);
}

// @position-try 'margin-top'
String CSSPositionTryDescriptors::marginTop() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginTop);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginTop(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginTop, value, IsImportant::No);
}

// @position-try 'margin-right'
String CSSPositionTryDescriptors::marginRight() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginRight);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginRight(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginRight, value, IsImportant::No);
}

// @position-try 'margin-bottom'
String CSSPositionTryDescriptors::marginBottom() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginBottom);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginBottom(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginBottom, value, IsImportant::No);
}

// @position-try 'margin-left'
String CSSPositionTryDescriptors::marginLeft() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginLeft);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginLeft(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginLeft, value, IsImportant::No);
}

// @position-try 'margin-block'
String CSSPositionTryDescriptors::marginBlock() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginBlock);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginBlock(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginBlock, value, IsImportant::No);
}

// @position-try 'margin-block-start'
String CSSPositionTryDescriptors::marginBlockStart() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginBlockStart);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginBlockStart(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginBlockStart, value, IsImportant::No);
}

// @position-try 'margin-block-end'
String CSSPositionTryDescriptors::marginBlockEnd() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginBlockEnd);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginBlockEnd(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginBlockEnd, value, IsImportant::No);
}

// @position-try 'marginp-inline'
String CSSPositionTryDescriptors::marginInline() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginInline);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginInline(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginInline, value, IsImportant::No);
}

// @position-try 'margin-inline-start'
String CSSPositionTryDescriptors::marginInlineStart() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginInlineStart);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginInlineStart(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginInlineStart, value, IsImportant::No);
}

// @position-try 'margin-inline-end'
String CSSPositionTryDescriptors::marginInlineEnd() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginInlineEnd);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMarginInlineEnd(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MarginInlineEnd, value, IsImportant::No);
}

// @position-try 'inset'
String CSSPositionTryDescriptors::inset() const
{
    return getPropertyValueInternal(CSSPropertyID::Inset);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInset(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Inset, value, IsImportant::No);
}

// @position-try 'inset-block'
String CSSPositionTryDescriptors::insetBlock() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetBlock);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetBlock(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetBlock, value, IsImportant::No);
}

// @position-try 'inset-block-start'
String CSSPositionTryDescriptors::insetBlockStart() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetBlockStart);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetBlockStart(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetBlockStart, value, IsImportant::No);
}

// @position-try 'inset-block-end'
String CSSPositionTryDescriptors::insetBlockEnd() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetBlockEnd);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetBlockEnd(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetBlockEnd, value, IsImportant::No);
}

// @position-try 'inset-inline'
String CSSPositionTryDescriptors::insetInline() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetInline);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetInline(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetInline, value, IsImportant::No);
}

// @position-try 'inset-inline-start'
String CSSPositionTryDescriptors::insetInlineStart() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetInlineStart);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetInlineStart(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetInlineStart, value, IsImportant::No);
}

// @position-try 'inset-inline-end'
String CSSPositionTryDescriptors::insetInlineEnd() const
{
    return getPropertyValueInternal(CSSPropertyID::InsetInlineEnd);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInsetInlineEnd(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InsetInlineEnd, value, IsImportant::No);
}

// @position-try 'top'
String CSSPositionTryDescriptors::top() const
{
    return getPropertyValueInternal(CSSPropertyID::Top);
}

ExceptionOr<void> CSSPositionTryDescriptors::setTop(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Top, value, IsImportant::No);
}

// @position-try 'left'
String CSSPositionTryDescriptors::left() const
{
    return getPropertyValueInternal(CSSPropertyID::Left);
}

ExceptionOr<void> CSSPositionTryDescriptors::setLeft(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Left, value, IsImportant::No);
}

// @position-try 'right'
String CSSPositionTryDescriptors::right() const
{
    return getPropertyValueInternal(CSSPropertyID::Right);
}

ExceptionOr<void> CSSPositionTryDescriptors::setRight(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Right, value, IsImportant::No);
}

// @position-try 'bottom'
String CSSPositionTryDescriptors::bottom() const
{
    return getPropertyValueInternal(CSSPropertyID::Bottom);
}

ExceptionOr<void> CSSPositionTryDescriptors::setBottom(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Bottom, value, IsImportant::No);
}

// @position-try 'width'
String CSSPositionTryDescriptors::width() const
{
    return getPropertyValueInternal(CSSPropertyID::Width);
}

ExceptionOr<void> CSSPositionTryDescriptors::setWidth(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Width, value, IsImportant::No);
}

// @position-try 'min-width'
String CSSPositionTryDescriptors::minWidth() const
{
    return getPropertyValueInternal(CSSPropertyID::MinWidth);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMinWidth(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MinWidth, value, IsImportant::No);
}

// @position-try 'max-width'
String CSSPositionTryDescriptors::maxWidth() const
{
    return getPropertyValueInternal(CSSPropertyID::MaxWidth);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMaxWidth(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MaxWidth, value, IsImportant::No);
}

// @position-try 'height'
String CSSPositionTryDescriptors::height() const
{
    return getPropertyValueInternal(CSSPropertyID::Height);
}

ExceptionOr<void> CSSPositionTryDescriptors::setHeight(const String& value)
{
    return setPropertyInternal(CSSPropertyID::Height, value, IsImportant::No);
}

// @position-try 'min-height'
String CSSPositionTryDescriptors::minHeight() const
{
    return getPropertyValueInternal(CSSPropertyID::MinHeight);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMinHeight(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MinHeight, value, IsImportant::No);
}

// @position-try 'max-height'
String CSSPositionTryDescriptors::maxHeight() const
{
    return getPropertyValueInternal(CSSPropertyID::MaxHeight);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMaxHeight(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MaxHeight, value, IsImportant::No);
}

// @position-try 'block-size'
String CSSPositionTryDescriptors::blockSize() const
{
    return getPropertyValueInternal(CSSPropertyID::BlockSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setBlockSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::BlockSize, value, IsImportant::No);
}

// @position-try 'min-block-size'
String CSSPositionTryDescriptors::minBlockSize() const
{
    return getPropertyValueInternal(CSSPropertyID::MinBlockSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMinBlockSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MinBlockSize, value, IsImportant::No);
}

// @position-try 'max-block-size'
String CSSPositionTryDescriptors::maxBlockSize() const
{
    return getPropertyValueInternal(CSSPropertyID::MaxBlockSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMaxBlockSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MaxBlockSize, value, IsImportant::No);
}

// @position-try 'inline-size'
String CSSPositionTryDescriptors::inlineSize() const
{
    return getPropertyValueInternal(CSSPropertyID::InlineSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setInlineSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::InlineSize, value, IsImportant::No);
}

// @position-try 'min-inline-size'
String CSSPositionTryDescriptors::minInlineSize() const
{
    return getPropertyValueInternal(CSSPropertyID::MinInlineSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMinInlineSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MinInlineSize, value, IsImportant::No);
}

// @position-try 'max-inline-size'
String CSSPositionTryDescriptors::maxInlineSize() const
{
    return getPropertyValueInternal(CSSPropertyID::MaxInlineSize);
}

ExceptionOr<void> CSSPositionTryDescriptors::setMaxInlineSize(const String& value)
{
    return setPropertyInternal(CSSPropertyID::MaxInlineSize, value, IsImportant::No);
}

// @position-try 'place-self'
String CSSPositionTryDescriptors::placeSelf() const
{
    return getPropertyValueInternal(CSSPropertyID::PlaceSelf);
}

ExceptionOr<void> CSSPositionTryDescriptors::setPlaceSelf(const String& value)
{
    return setPropertyInternal(CSSPropertyID::PlaceSelf, value, IsImportant::No);
}

// @position-try 'align-self'
String CSSPositionTryDescriptors::alignSelf() const
{
    return getPropertyValueInternal(CSSPropertyID::AlignSelf);
}

ExceptionOr<void> CSSPositionTryDescriptors::setAlignSelf(const String& value)
{
    return setPropertyInternal(CSSPropertyID::AlignSelf, value, IsImportant::No);
}

// @position-try 'justify-self'
String CSSPositionTryDescriptors::justifySelf() const
{
    return getPropertyValueInternal(CSSPropertyID::JustifySelf);
}

ExceptionOr<void> CSSPositionTryDescriptors::setJustifySelf(const String& value)
{
    return setPropertyInternal(CSSPropertyID::JustifySelf, value, IsImportant::No);
}

// @position-try 'position-anchor'
String CSSPositionTryDescriptors::positionAnchor() const
{
    return getPropertyValueInternal(CSSPropertyID::PositionAnchor);
}

ExceptionOr<void> CSSPositionTryDescriptors::setPositionAnchor(const String& value)
{
    return setPropertyInternal(CSSPropertyID::PositionAnchor, value, IsImportant::No);
}

// @position-try 'position-area'
String CSSPositionTryDescriptors::positionArea() const
{
    return getPropertyValueInternal(CSSPropertyID::PositionArea);
}

ExceptionOr<void> CSSPositionTryDescriptors::setPositionArea(const String& value)
{
    return setPropertyInternal(CSSPropertyID::PositionArea, value, IsImportant::No);
}

ExceptionOr<void> CSSPositionTryDescriptors::setPropertyInternal(CSSPropertyID propertyID, const String& value, IsImportant isImportant)
{
    auto result = PropertySetCSSDescriptors::setPropertyInternal(propertyID, value, isImportant);

    auto invalidateAllRememberedLastSuccessfulPositionOptions = [&] () {
        RefPtr strongParentRule = m_parentRule.get();
        ASSERT(strongParentRule);
        if (!strongParentRule)
            return;

        RefPtr parentStyleSheet = strongParentRule->parentStyleSheet();
        ASSERT(parentStyleSheet);
        if (!parentStyleSheet)
            return;

        if (CheckedPtr parentStyleSheetScope = parentStyleSheet->styleScope()) {
            // FIXME: only invalidate elements that use this position-try rule in position-try-fallbacks
            protect(parentStyleSheetScope->documentScope())->setLastSuccessfulPositionOptionIndexMap({ });
        }
    };

    invalidateAllRememberedLastSuccessfulPositionOptions();

    return result;
}

} // namespace WebCore
