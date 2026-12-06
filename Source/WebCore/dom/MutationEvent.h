/*
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2001 Tobias Anton (anton@stud.fbi.fh-darmstadt.de)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2003, 2004, 2005, 2006, 2008 Apple Inc. All rights reserved.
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
#include <WebCore/Node.h>

namespace WebCore {

class MutationEvent final : public Event {
    WTF_MAKE_TZONE_ALLOCATED(MutationEvent);
public:
    enum {
        MODIFICATION = 1,
        ADDITION = 2,
        REMOVAL = 3
    };

    static Ref<MutationEvent> create(AtomStringImpl* type, CanBubble canBubble, Node* relatedNode = nullptr, StringImpl* prevValue = nullptr, StringImpl* newValue = nullptr)
    {
        return adoptRef(*new MutationEvent(type, canBubble, IsCancelable::No, relatedNode, prevValue, newValue));
    }

    static Ref<MutationEvent> createForBindings()
    {
        return adoptRef(*new MutationEvent);
    }

    WEBCORE_EXPORT void initMutationEvent(AtomStringImpl* type, bool canBubble, bool cancelable, Node* relatedNode, StringImpl* prevValue, StringImpl* newValue, StringImpl* attrName, unsigned short attrChange);

    Node* relatedNode() const LIFETIME_BOUND { return m_relatedNode.get(); }
    RefPtr<StringImpl> prevValue() const { return m_prevValue; }
    RefPtr<StringImpl> newValue() const { return m_newValue; }
    RefPtr<StringImpl> attrName() const { return m_attrName; }
    unsigned short attrChange() const { return m_attrChange; }

private:
    MutationEvent();
    MutationEvent(AtomStringImpl* type, CanBubble, IsCancelable, Node* relatedNode, StringImpl* prevValue, StringImpl* newValue);

    RefPtr<Node> m_relatedNode;
    RefPtr<StringImpl> m_prevValue;
    RefPtr<StringImpl> m_newValue;
    RefPtr<StringImpl> m_attrName;
    unsigned short m_attrChange { 0 };
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENT(MutationEvent)
