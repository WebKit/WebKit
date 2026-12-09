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
    return m_contextElement.unsafeGetForGCThread();
}

const SVGElement* SVGAnimatedPropertyBase::attributeContextElementConcurrently() const
{
    return m_contextElement.unsafeGetForGCThread();
}

SVGProperty::SVGProperty(SVGPropertyOwner* owner, SVGPropertyAccess access)
    : m_access(access)
{
    if (auto* element = owner ? owner->asSVGElement() : nullptr)
        m_ownerElement = element;
    else
        m_owner = owner;
}

SVGProperty::~SVGProperty() = default;

bool SVGProperty::isAttached() const
{
    return m_owner || m_ownerElement;
}

SVGPropertyOwner* SVGProperty::propertyOwner() const
{
    return m_owner ? m_owner : m_ownerElement.get();
}

void SVGProperty::setOwner(SVGPropertyOwner* owner)
{
    GCWeak<SVGElement, WeakPtrImplWithEventTargetData> newOwnerElement;
    SVGPropertyOwner* newOwner = nullptr;
    if (auto* element = owner ? owner->asSVGElement() : nullptr)
        newOwnerElement = element;
    else
        newOwner = owner;

    {
        Locker locker { svgPropertyOwnerLock() };
        m_owner = newOwner;
        std::swap(m_ownerElement, newOwnerElement);
    }
}

const SVGElement* SVGProperty::contextElement() const
{
    if (m_owner)
        return m_owner->attributeContextElement();
    return m_ownerElement.get();
}

const SVGElement* SVGProperty::contextElementConcurrentlyLocked() const
{
    if (m_owner)
        return m_owner->attributeContextElementConcurrently();
    return m_ownerElement.unsafeGetForGCThread();
}

const SVGElement* SVGProperty::contextElementConcurrently() const
{
    Locker locker { svgPropertyOwnerLock() };
    return contextElementConcurrentlyLocked();
}

void SVGProperty::commitChange()
{
    if (m_owner) {
        m_owner->commitPropertyChange(this);
        return;
    }
    if (auto* element = m_ownerElement.get())
        element->commitPropertyChange(this);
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
