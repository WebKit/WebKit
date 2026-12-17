/*
 * Copyright (C) 2018-2024 Apple Inc. All rights reserved.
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

#include "QualifiedName.h"
#include "SVGAnimatedProperty.h"
#include "SVGAttributeAnimator.h"
#include <wtf/text/StringView.h>

namespace WebCore {

class SVGProperty;

template<typename OwnerType>
class SVGMemberAccessor {
    WTF_MAKE_TZONE_ALLOCATED_TEMPLATE(SVGMemberAccessor);
public:
    virtual ~SVGMemberAccessor() = default;

    virtual void detach(const OwnerType&) const { }
    virtual bool isAnimatedProperty() const { return false; }
    virtual bool isAnimatedLength() const { return false; }

    // Asserts rather than doing nothing: a silent no-op here is indistinguishable from the bug
    // that resetting exists to fix.
    virtual void resetBaseVal(const OwnerType&) const { ASSERT_NOT_REACHED(); }

    // True when the base value is one that the attribute refuses in markup, e.g. a negative width.
    virtual bool isBaseValOutOfRange(const OwnerType&) const { return false; }

    virtual bool isAttributeValueValid(OwnerType&, StringView) const { return true; }

    virtual bool matches(const OwnerType&, const SVGProperty&) const { return false; }
    virtual bool matches(const OwnerType&, const SVGAnimatedPropertyBase&) const { return false; }
    virtual void setDirty(const OwnerType&, SVGAnimatedPropertyBase& animatedProperty) const { animatedProperty.setDirty(); }
    virtual std::optional<String> synchronize(const OwnerType&) const { return std::nullopt; }

    virtual RefPtr<SVGAttributeAnimator> createAnimator(OwnerType&, const QualifiedName&, AnimationMode, CalcMode, bool, bool) const { return nullptr; }
    virtual void appendAnimatedInstance(OwnerType&, SVGAttributeAnimator&) const { }

protected:
    SVGMemberAccessor() = default;
};

WTF_MAKE_TZONE_ALLOCATED_TEMPLATE_IMPL(template<typename OwnerType>, SVGMemberAccessor<OwnerType>);

} // namespace WebCore
