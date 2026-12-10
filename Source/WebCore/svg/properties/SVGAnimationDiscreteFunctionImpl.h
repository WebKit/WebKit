/*
 * Copyright (C) 2019-2021 Apple Inc. All rights reserved.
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

#include "SVGAnimationDiscreteFunction.h"
#include "SVGPropertyTraits.h"

namespace WebCore {

class SVGAnimationBooleanFunction : public SVGAnimationDiscreteFunction<bool> {
public:
    using Base = SVGAnimationDiscreteFunction<bool>;
    using Base::Base;

    bool setFromAndToValues(SVGElement& targetElement, const String& from, const String& to) override
    {
        m_from = SVGPropertyTraits<bool>::fromString(targetElement, from);
        m_to = SVGPropertyTraits<bool>::fromString(targetElement, to);
        return true;
    }
};

template<typename EnumType>
class SVGAnimationEnumerationFunction : public SVGAnimationDiscreteFunction<EnumType> {
    using Base = SVGAnimationDiscreteFunction<EnumType>;
    using Base::m_from;
    using Base::m_to;
    using Base::m_animationMode;

public:
    using Base::Base;

    bool setFromAndToValues(SVGElement& targetElement, const String& from, const String& to) override
    {
        // An unrecognised keyword parses to the enumeration's unknown value (0). An
        // empty string is the valid placeholder a to-animation passes for "from"; any
        // other string that yields the unknown value is illegal, and per SMIL an
        // illegal value makes the animation have no effect.
        // https://www.w3.org/TR/smil-animation/#AnimFuncValues
        auto parse = [&](const String& string, EnumType& result) {
            result = SVGPropertyTraits<EnumType>::fromString(targetElement, string);
            return string.isEmpty() || result != EnumType { };
        };
        bool fromIsValid = parse(from, m_from);
        bool toIsValid = parse(to, m_to);
        return fromIsValid && toIsValid;
    }

    void animate(SVGElement& targetElement, float progress, unsigned repeatCount, EnumType& animated)
    {
        // A to-animation has no "from": its "from" is the underlying value, which the
        // animator passes in as the initial value of animated. So keep that value for
        // the first half and only jump to m_to past the midpoint. Parsing the empty
        // "from" string would otherwise give the unknown value (0). From-to and values
        // animations have a real m_from, so defer to the base behaviour.
        if (m_animationMode == AnimationMode::To) {
            if (progress > 0.5 || progress == 1)
                animated = m_to;
            return;
        }
        Base::animate(targetElement, progress, repeatCount, animated);
    }
};

class SVGAnimationOrientTypeFunction : public SVGAnimationDiscreteFunction<SVGMarkerOrientType> {
public:
    using Base = SVGAnimationDiscreteFunction<SVGMarkerOrientType>;
    using Base::Base;

    bool setFromAndToValues(SVGElement&, const String&, const String&) override
    {
        // Values will be set by SVGAnimatedAngleOrientAnimator.
        ASSERT_NOT_REACHED();
        return true;
    }

private:
    friend class SVGAnimatedAngleOrientAnimator;
};

class SVGAnimationPreserveAspectRatioFunction : public SVGAnimationDiscreteFunction<SVGPreserveAspectRatioValue> {
public:
    using Base = SVGAnimationDiscreteFunction<SVGPreserveAspectRatioValue>;
    using Base::Base;
    
    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        m_from = SVGPreserveAspectRatioValue(from);
        m_to = SVGPreserveAspectRatioValue(to);
        return true;
    }
};

class SVGAnimationStringFunction : public SVGAnimationDiscreteFunction<String> {
public:
    using Base = SVGAnimationDiscreteFunction<String>;
    using Base::Base;
    
    bool setFromAndToValues(SVGElement&, const String& from, const String& to) override
    {
        m_from = from;
        m_to = to;
        return true;
    }
};

} // namespace WebCore
