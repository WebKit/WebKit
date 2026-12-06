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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CSSPageDescriptors.h"

#include "CSSPageRule.h"
#include "ExceptionOr.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CSSPageDescriptors);

CSSPageDescriptors::CSSPageDescriptors(MutableStyleProperties& propertySet, CSSPageRule& parentRule)
    : PropertySetCSSDescriptors(propertySet, parentRule)
{
}

CSSPageDescriptors::~CSSPageDescriptors() = default;

StyleRuleType CSSPageDescriptors::ruleType() const
{
    return StyleRuleType::Page;
}

// MARK: - Descriptors

// 'margin'
RefPtr<StringImpl> CSSPageDescriptors::margin() const
{
    return getPropertyValueInternal(CSSPropertyID::Margin);
}

ExceptionOr<void> CSSPageDescriptors::setMargin(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::Margin, value, IsImportant::No);
}

// 'margin-top'
RefPtr<StringImpl> CSSPageDescriptors::marginTop() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginTop);
}

ExceptionOr<void> CSSPageDescriptors::setMarginTop(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::MarginTop, value, IsImportant::No);
}

// 'margin-right'
RefPtr<StringImpl> CSSPageDescriptors::marginRight() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginRight);
}

ExceptionOr<void> CSSPageDescriptors::setMarginRight(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::MarginRight, value, IsImportant::No);
}

// 'margin-bottom'
RefPtr<StringImpl> CSSPageDescriptors::marginBottom() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginBottom);
}

ExceptionOr<void> CSSPageDescriptors::setMarginBottom(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::MarginBottom, value, IsImportant::No);
}

// 'margin-left'
RefPtr<StringImpl> CSSPageDescriptors::marginLeft() const
{
    return getPropertyValueInternal(CSSPropertyID::MarginLeft);
}

ExceptionOr<void> CSSPageDescriptors::setMarginLeft(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::MarginLeft, value, IsImportant::No);
}

// @page 'size'
RefPtr<StringImpl> CSSPageDescriptors::size() const
{
    return getPropertyValueInternal(CSSPropertyID::PageSize);
}

ExceptionOr<void> CSSPageDescriptors::setSize(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::PageSize, value, IsImportant::No);
}

RefPtr<StringImpl> CSSPageDescriptors::pageOrientation() const
{
    return getPropertyValueInternal(CSSPropertyID::PageOrientation);
}

ExceptionOr<void> CSSPageDescriptors::setPageOrientation(StringImpl* value)
{
    return setPropertyInternal(CSSPropertyID::PageOrientation, value, IsImportant::No);
}

} // namespace WebCore
