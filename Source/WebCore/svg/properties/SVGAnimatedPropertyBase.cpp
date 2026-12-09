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

#include "config.h"
#include "SVGAnimatedPropertyBase.h"

#include "SVGElement.h"
#include "SVGPropertyRegistry.h"

namespace WebCore {

SVGAnimatedPropertyBase::SVGAnimatedPropertyBase(SVGElement* contextElement)
    : m_contextElement(contextElement)
{
}

SVGElement* SVGAnimatedPropertyBase::contextElement() const
{
    return m_contextElement.get();
}

Lock& svgPropertyOwnerLock()
{
    static Lock lock;
    return lock;
}

const SVGElement* SVGAnimatedPropertyBase::contextElementConcurrently() const
{
    // The GC clears weak pointers to a dead element before it destroys the element.
    Locker locker { svgPropertyOwnerLock() };
    return m_contextElement.get();
}

const SVGElement* SVGProperty::contextElementConcurrently() const
{
    // Walks m_owner up to the element (a list, an SVGTransform, an SVGAnimatedPropertyBase or the element itself).
    // Each owner detaches its properties, under the lock, before it is freed.
    Locker locker { svgPropertyOwnerLock() };
    if (!m_owner)
        return nullptr;
    return m_owner->attributeContextElement();
}

SVGPropertyOwner* SVGAnimatedPropertyBase::owner() const
{
    return m_contextElement.get();
}

void SVGAnimatedPropertyBase::resetBaseValToInitialValue()
{
    if (!m_contextElement)
        return;
    auto* protectedContextElement = m_contextElement.get();
    protectedContextElement->propertyRegistry().resetAnimatedPropertyBaseVal(*protectedContextElement, *this);
}

void SVGAnimatedPropertyBase::commitPropertyChange(SVGProperty*)
{
    if (!m_contextElement)
        return;
    auto* protectedContextElement = m_contextElement.get();
    protectedContextElement->commitPropertyChange(*this);
}

}
