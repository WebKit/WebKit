/*
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2001 Tobias Anton (anton@stud.fbi.fh-darmstadt.de)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2003-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2017 Google Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/Event.h>
#include <WebCore/EventTimingInteractionID.h>
#include <WebCore/UIEventInit.h>
#include <WebCore/WindowProxy.h>

namespace WebCore {

// FIXME: Remove this when no one is depending on it anymore.
typedef WindowProxy AbstractView;

class UIEvent : public Event {
    WEBCORE_MAKE_GC_ALLOCATED(UIEvent);
public:
    static Ref<UIEvent> create(const AtomString& type, CanBubble canBubble, IsCancelable isCancelable, IsComposed isComposed, RefPtr<WindowProxy>&& view, int detail)
    {
        return adoptRef(*new UIEvent(EventInterfaceType::UIEvent, type, canBubble, isCancelable, isComposed, WTF::move(view), detail));
    }
    static Ref<UIEvent> createForBindings()
    {
        return adoptRef(*new UIEvent(EventInterfaceType::UIEvent));
    }
    static Ref<UIEvent> create(const AtomString& type, const UIEventInit& initializer, IsTrusted isTrusted = IsTrusted::No)
    {
        return adoptRef(*new UIEvent(EventInterfaceType::UIEvent, type, initializer, isTrusted));
    }
    virtual ~UIEvent();

    WEBCORE_EXPORT void initUIEvent(const AtomString& type, bool canBubble, bool cancelable, RefPtr<WindowProxy>&&, int detail);

    WindowProxy* view() const LIFETIME_BOUND { return m_view.get(); }

    template<typename Visitor> void visitGCMembers(Visitor&) const;
    int detail() const { return m_detail; }
    EventTimingInteractionID interactionID() const { return m_interactionID; }
    void setInteractionID(EventTimingInteractionID interactionID) { m_interactionID = interactionID; }

    virtual int layerX();
    virtual int layerY();

    virtual double screenX() const;
    virtual double screenY() const;
    virtual double pageX() const;
    virtual double pageY() const;
    virtual double clientX() const;
    virtual double clientY() const;

    virtual unsigned which() const;

protected:
    UIEvent(enum EventInterfaceType);

    UIEvent(enum EventInterfaceType, const AtomString& type, CanBubble, IsCancelable, IsComposed, RefPtr<WindowProxy>&&, int detail);
    UIEvent(enum EventInterfaceType, const AtomString& type, CanBubble, IsCancelable, IsComposed, MonotonicTime timestamp, RefPtr<WindowProxy>&&, int detail, IsTrusted = IsTrusted::Yes);
    UIEvent(enum EventInterfaceType, const AtomString&, const UIEventInit&, IsTrusted = IsTrusted::No);

private:
    bool isUIEvent() const final { return true; }

    // GCMember for the deferred deref at sweep (spec §3.9); not traced (spec §7 P12).
    GCMember<WindowProxy> m_view;
    int m_detail;
    EventTimingInteractionID m_interactionID;
};

template<typename Visitor>
void UIEvent::visitGCMembers(Visitor& visitor) const
{
    Event::visitGCMembers(visitor);
    m_view.visit(visitor, *this);
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENT_POLYMORPHIC(UIEvent)
