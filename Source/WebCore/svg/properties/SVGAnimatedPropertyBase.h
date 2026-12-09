/*
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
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

#include "SVGAttributeAnimator.h"
#include "SVGProperty.h"
#include "SVGPropertyOwner.h"
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class SVGElement;
class WeakPtrImplWithEventTargetData;

// Non-template base class for all SVGAnimated* types.
// Provides type-erased interface for operations that don't require concrete type information.
// For type-safe instance animation operations, see SVGAnimatedProperty<Derived> CRTP template.
class SVGAnimatedPropertyBase : public ThreadSafeRefCounted<SVGAnimatedPropertyBase>, public SVGPropertyOwner {
public:
    virtual ~SVGAnimatedPropertyBase() = default;

    // Manage the relationship with the owner.
    bool isAttached() const { return !!m_contextElement; }
    void detach()
    {
        Locker locker { svgPropertyOwnerLock() };
        m_contextElement = nullptr;
    }
    NODELETE SVGElement* contextElement() const;

    // GC threads: the context element, read under svgPropertyOwnerLock() (see SVGProperty.h). Does not ref anything.
    WEBCORE_EXPORT const SVGElement* contextElementConcurrently() const;

    virtual String baseValAsString() const { return emptyString(); }
    virtual String animValAsString() const { return emptyString(); }

    // Control the synchronization between the attribute and its reflection in baseVal.
    virtual bool isDirty() const { return false; }
    virtual void setDirty() { }
    virtual std::optional<String> synchronize() { return std::nullopt; }

    // Control the animation life cycle.
    bool isAnimating() const { return !m_animators.computeIsEmpty(); }
    virtual void startAnimation(SVGAttributeAnimator& animator) { m_animators.add(animator); }
    virtual void stopAnimation(SVGAttributeAnimator& animator) { m_animators.remove(animator); }

protected:
    explicit SVGAnimatedPropertyBase(SVGElement*);
    NODELETE SVGPropertyOwner* owner() const override;
    void commitPropertyChange(SVGProperty*) override;

    // Defined in the .cpp file because it calls into SVGElement, which this header only
    // forward-declares. Same for commitPropertyChange() above.
    void resetBaseValToInitialValue();

    WeakPtr<SVGElement, WeakPtrImplWithEventTargetData> m_contextElement;
    WeakHashSet<SVGAttributeAnimator> m_animators;
};

} // namespace WebCore
