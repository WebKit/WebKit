/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "SVGAnimatedProperty.h"

namespace WebCore {

template<typename ListType>
class SVGAnimatedPropertyList : public SVGAnimatedProperty<SVGAnimatedPropertyList<ListType>> {
    using Base = SVGAnimatedProperty<SVGAnimatedPropertyList<ListType>>;
public:
    template<typename... Arguments>
    static Ref<SVGAnimatedPropertyList> create(SVGElement* contextElement, Arguments&&... arguments)
    {
        return adoptRef(*new SVGAnimatedPropertyList(contextElement, std::forward<Arguments>(arguments)...));
    }

    ~SVGAnimatedPropertyList()
    {
        m_baseVal->detach();
        if (m_animVal)
            protect(m_animVal)->detach();
    }

    // Used by SVGElement::attributeChanged(). Parsing writes straight into m_baseVal without going
    // through commitPropertyChange(), so refresh an animVal the bindings already hold, the way
    // SVGAnimatedValueProperty::setBaseValInternal() does for single values.
    bool parseBaseVal(StringView value)
    {
        bool result = m_baseVal->parse(value);
        if (RefPtr animVal = m_animVal)
            *animVal = m_baseVal;
        return result;
    }

    // Used by the DOM.
    const Ref<ListType>& baseVal() const LIFETIME_BOUND { return m_baseVal; }

    // Used by the DOM.
    const ListType& animVal() const { return const_cast<SVGAnimatedPropertyList*>(this)->ensureAnimVal(); }

    // Called by SVGAnimatedPropertyAnimator to pass the animVal to the SVGAnimationFunction::progress.
    ListType& animVal() { return ensureAnimVal(); }

    // Used when committing a change from the SVGAnimatedProperty to the attribute.
    String baseValAsString() const override { return m_baseVal->valueAsString(); }

    // Used to apply the SVGAnimator change to the target element.
    String animValAsString() const override
    {
        ASSERT(this->isAnimating());
        return protect(m_animVal)->valueAsString();
    }

    // Managing the relationship with the owner.
    void setDirty() override { m_baseVal->setDirty(); }
    bool isDirty() const override { return m_baseVal->isDirty(); }
    std::optional<String> synchronize() override { return m_baseVal->synchronize(); }

    // Used by RenderSVGElements and DumpRenderTree.
    const ListType& currentValue() const LIFETIME_BOUND
    {
        ASSERT_IMPLIES(this->isAnimating(), m_animVal);
        return this->isAnimating() ? *m_animVal : m_baseVal.get();
    }

    // Controlling the animation.
    void startAnimation(SVGAttributeAnimator& animator) override
    {
        if (RefPtr animVal = m_animVal)
            *animVal = m_baseVal;
        else
            ensureAnimVal();
        Base::startAnimation(animator);
    }

    void stopAnimation(SVGAttributeAnimator& animator) override
    {
        Base::stopAnimation(animator);
        if (!this->isAnimating())
            detachAnimVal();
        else if (RefPtr animVal = m_animVal)
            *animVal = m_baseVal;
    }

    // Controlling the instance animation.
    void instanceStartAnimationImpl(SVGAttributeAnimator& animator, SVGAnimatedPropertyList& animated) override
    {
        if (!this->isAnimating()) {
            detachAnimVal();
            m_animVal = animated.animVal();
        }
        Base::startAnimation(animator);
    }

    void instanceStopAnimationImpl(SVGAttributeAnimator& animator) override
    {
        Base::stopAnimation(animator);
        if (!this->isAnimating())
            detachAnimVal();
    }

protected:
    template<typename... Arguments>
    SVGAnimatedPropertyList(SVGElement* contextElement, Arguments&&... arguments)
        : Base(contextElement)
        , m_baseVal(ListType::create(this, SVGPropertyAccess::ReadWrite, std::forward<Arguments>(arguments)...))
    {
    }

    ListType& ensureAnimVal() LIFETIME_BOUND
    {
        if (!m_animVal)
            m_animVal = ListType::create(m_baseVal, SVGPropertyAccess::ReadOnly);
        return *m_animVal;
    }

    void detachAnimVal()
    {
        // m_animVal may be retained by the bindings after we drop it. Detach it now so its
        // raw SVGProperty::m_owner back-pointer cannot dangle once |this| is destroyed.
        if (RefPtr animVal = std::exchange(m_animVal, nullptr))
            animVal->detach();
    }

    // Called when m_baseVal changes or an item in m_baseVal changes.
    void commitPropertyChange(SVGProperty* property) override
    {
        if (RefPtr animVal = m_animVal)
            *animVal = m_baseVal;
        Base::commitPropertyChange(property);
    }

    const Ref<ListType> m_baseVal;
    mutable RefPtr<ListType> m_animVal;
};

}
