/*
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2018-2019 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include <WebCore/GCWeak.h>
#include <WebCore/SVGPropertyOwner.h>
#include <wtf/Lock.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class WeakPtrImplWithEventTargetData;

enum class SVGPropertyAccess : uint8_t { ReadWrite, ReadOnly };
enum class SVGPropertyState : uint8_t { Clean, Dirty };

WEBCORE_EXPORT Lock& svgPropertyOwnerLock();

class SVGProperty : public ThreadSafeRefCounted<SVGProperty> {
public:
    WEBCORE_EXPORT virtual ~SVGProperty();

    // Managing the relationship with the owner.
    WEBCORE_EXPORT bool isAttached() const;
    virtual void attach(SVGPropertyOwner* owner, SVGPropertyAccess access)
    {
        ASSERT(!isAttached());
        ASSERT(m_state == SVGPropertyState::Clean);
        setOwner(owner);
        m_access = access;
    }

    virtual void detach()
    {
        setOwner(nullptr);
        m_access = SVGPropertyAccess::ReadWrite;
        m_state = SVGPropertyState::Clean;
    }

    void reattach(SVGPropertyOwner* owner, SVGPropertyAccess access)
    {
        ASSERT_UNUSED(owner, owner == propertyOwner());
        m_access = access;
        m_state = SVGPropertyState::Clean;
    }

    WEBCORE_EXPORT const SVGElement* contextElement() const;

    WEBCORE_EXPORT const SVGElement* contextElementConcurrently() const;

    WEBCORE_EXPORT void commitChange();

    // DOM access.
    SVGPropertyAccess access() const { return m_access; }
    bool isReadOnly() const { return m_access == SVGPropertyAccess::ReadOnly; }

    // Synchronizing the SVG attribute and its reflection here.
    bool isDirty() const { return m_state == SVGPropertyState::Dirty; }
    void setDirty() { m_state = SVGPropertyState::Dirty; }
    std::optional<String> synchronize()
    {
        if (m_state == SVGPropertyState::Clean)
            return std::nullopt;
        m_state = SVGPropertyState::Clean;
        return valueAsString();
    }

    // This is used when calling setAttribute().
    virtual String valueAsString() const { return emptyString(); }

private:
    WEBCORE_EXPORT void setOwner(SVGPropertyOwner*);

protected:
    WEBCORE_EXPORT explicit SVGProperty(SVGPropertyOwner* = nullptr, SVGPropertyAccess = SVGPropertyAccess::ReadWrite);

    WEBCORE_EXPORT SVGPropertyOwner* propertyOwner() const;
    WEBCORE_EXPORT const SVGElement* contextElementConcurrentlyLocked() const;

    SVGPropertyOwner* m_owner { nullptr };
    GCWeak<SVGElement, WeakPtrImplWithEventTargetData> m_ownerElement;
    SVGPropertyAccess m_access { SVGPropertyAccess::ReadWrite };
    SVGPropertyState m_state { SVGPropertyState::Clean };
};

} // namespace WebCore
