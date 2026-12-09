/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/GCAllocation.h>
#include <WebCore/GCLink.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/GCWeak.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/Ref.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class EventTarget;
class GCTestEventTarget;
class Node;
class TreeScope;

class GCTestObject : public GCObjectAndCanMakeWeakPtr<GCTestObject> {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObject);
public:
    using GCRootType = GCTestObject;

    WEBCORE_TESTSUPPORT_EXPORT static GCTestObject& create(const String& name = { });
    WEBCORE_TESTSUPPORT_EXPORT virtual ~GCTestObject();

    const String& name() const { return m_name; }

    Node* node() const { return m_node.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setNode(Node*);
    Node* ownerNode() const { return m_node.get(); }

    WEBCORE_TESTSUPPORT_EXPORT EventTarget* eventTarget() const;
    WEBCORE_TESTSUPPORT_EXPORT void setEventTarget(EventTarget*);
    WEBCORE_TESTSUPPORT_EXPORT GCTestEventTarget* gcEventTarget() const;
    WEBCORE_TESTSUPPORT_EXPORT void setGcEventTarget(GCTestEventTarget*);
    WEBCORE_TESTSUPPORT_EXPORT Node* eventTargetNode() const;
    WEBCORE_TESTSUPPORT_EXPORT void setEventTargetNode(Node*);

    GCTestObject* strongTarget() const { return m_strongTarget.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setStrongTarget(GCTestObject*);

    GCTestObject* link() const { return m_link.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setLink(GCTestObject*);

    WEBCORE_TESTSUPPORT_EXPORT TreeScope* treeScope() const;
    WEBCORE_TESTSUPPORT_EXPORT void setTreeScope(TreeScope*);

    GCTestObject* weakTarget() const { return m_weakTarget.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setWeakTarget(GCTestObject*);

    unsigned childCount() const { return m_children.size(); }
    WEBCORE_TESTSUPPORT_EXPORT void appendChild(GCTestObject&);
    WEBCORE_TESTSUPPORT_EXPORT GCTestObject* childAt(unsigned) const;
    WEBCORE_TESTSUPPORT_EXPORT void clearChildren();
    WEBCORE_TESTSUPPORT_EXPORT void insertChild(unsigned index, GCTestObject&);
    WEBCORE_TESTSUPPORT_EXPORT void removeChildAt(unsigned index);
    WEBCORE_TESTSUPPORT_EXPORT void moveChild(unsigned oldIndex, unsigned newIndex);
    WEBCORE_TESTSUPPORT_EXPORT size_t childIndex(const GCTestObject&) const;

    template<typename Visitor> void visitGCMembers(Visitor&) const;

    WEBCORE_TESTSUPPORT_EXPORT static unsigned liveCount();
    WEBCORE_TESTSUPPORT_EXPORT static void setDestructorObserverForTesting(void (*)(GCTestObject&));

protected:
    explicit GCTestObject(const String& name);

private:
    String m_name;
    GCMember<Node> m_node;
    GCMember<EventTarget> m_eventTarget;
    GCMember<GCTestObject> m_strongTarget;
    GCMemberVector<GCTestObject> m_children;
    GCLink<GCTestObject> m_link;
    GCMember<TreeScope> m_treeScope;
    GCWeak<GCTestObject> m_weakTarget;
};

class GCTestWeakBase : public AbstractRefCountedAndCanMakeWeakPtr<GCTestWeakBase> {
public:
    void weakPtrFactoryDidCreateImpl() const { gcWeakPtrBaseDidCreateImpl(*this); }
protected:
    virtual ~GCTestWeakBase() = default;
};

class GCTestObjectWithListedWeakBase final : public GCTestObject, public GCTestWeakBase {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObjectWithListedWeakBase);
public:
    using GCWeakPtrBases = GCWeakPtrBaseList<GCTestWeakBase>;
    WEBCORE_TESTSUPPORT_EXPORT static GCTestObjectWithListedWeakBase& create();
    void ref() const final { }
    void deref() const final { }
private:
    GCTestObjectWithListedWeakBase();
};

class GCTestObjectWithUnlistedWeakBase final : public GCTestObject, public GCTestWeakBase {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObjectWithUnlistedWeakBase);
public:
    WEBCORE_TESTSUPPORT_EXPORT static GCTestObjectWithUnlistedWeakBase& create();
    void ref() const final { }
    void deref() const final { }
private:
    GCTestObjectWithUnlistedWeakBase();
};

class GCTestAlignedObject final : public GCTestObject {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestAlignedObject);
public:
    WEBCORE_TESTSUPPORT_EXPORT static GCTestAlignedObject& create();
    const void* alignedMember() const { return &m_aligned; }
private:
    GCTestAlignedObject();
    struct alignas(16) Aligned {
        uint64_t words[2] { 0, 0 };
    };
    Aligned m_aligned;
};

template<typename Visitor>
void GCTestObject::visitGCMembers(Visitor& visitor) const
{
    m_node.visit(visitor, *this);
    m_eventTarget.visit(visitor, *this);
    m_strongTarget.visit(visitor, *this);
    m_children.visit(visitor, *this);
    m_link.visit(visitor);
    m_treeScope.visit(visitor, *this);
}

} // namespace WebCore
