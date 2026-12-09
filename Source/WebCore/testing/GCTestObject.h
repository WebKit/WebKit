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
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/Ref.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class EventTarget;
class GCTestEventTarget;
class Node;
class TreeScope;

// Test-only GC root type (GC DOM Phase 1, item B8). Exercises every GCMember kind, a WeakPtr
// to a GC object and conditional reachability (GenerateIsReachable=ImplOwnerNodeRoot).
class GCTestObject : public GCObjectAndCanMakeWeakPtr<GCTestObject> {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObject);
public:
    using GCRootType = GCTestObject;

    WEBCORE_TESTSUPPORT_EXPORT static Ref<GCTestObject> create(const String& name = { });
    // Virtual so that GCTestObject is the primary base of its polymorphic subclasses: the GC root must
    // be at offset 0 of every GC class (cell + 16).
    WEBCORE_TESTSUPPORT_EXPORT virtual ~GCTestObject();

    const String& name() const { return m_name; }

    // GCMember<Node>: GC kind.
    Node* node() const { return m_node.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setNode(RefPtr<Node>&&);
    Node* ownerNode() const { return m_node.get(); } // GenerateIsReachable=ImplOwnerNodeRoot

    // GCMember<EventTarget>: Dynamic kind. The two attributes are views of the same member.
    WEBCORE_TESTSUPPORT_EXPORT EventTarget* eventTarget() const;
    WEBCORE_TESTSUPPORT_EXPORT void setEventTarget(EventTarget*);
    WEBCORE_TESTSUPPORT_EXPORT GCTestEventTarget* gcEventTarget() const; // null unless the target is GC-allocated
    WEBCORE_TESTSUPPORT_EXPORT void setGcEventTarget(RefPtr<GCTestEventTarget>&&);
    WEBCORE_TESTSUPPORT_EXPORT Node* eventTargetNode() const; // null unless the target is a node
    WEBCORE_TESTSUPPORT_EXPORT void setEventTargetNode(RefPtr<Node>&&);

    // GCMember<GCTestObject>: GC kind.
    GCTestObject* strongTarget() const { return m_strongTarget.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setStrongTarget(RefPtr<GCTestObject>&&);

    // GCLink<GCTestObject>: a traced raw link, the GC-mode representation of NodeLink (phase3-spec §2.2).
    GCTestObject* link() const { return m_link.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setLink(GCTestObject*);

    // GCMember<TreeScope>: GC kind (traces the root node's cell).
    WEBCORE_TESTSUPPORT_EXPORT TreeScope* treeScope() const;
    WEBCORE_TESTSUPPORT_EXPORT void setTreeScope(TreeScope*);

    // WeakPtr<GCTestObject>: cleared at GC end when the target dies (weak list).
    GCTestObject* weakTarget() const { return m_weakTarget.get(); }
    WEBCORE_TESTSUPPORT_EXPORT void setWeakTarget(RefPtr<GCTestObject>&&);

    // GCMemberVector<GCTestObject>: GC kind.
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
    // Called (if set) from the destructor, at sweep.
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
    WeakPtr<GCTestObject> m_weakTarget;
};

// A WeakPtr base other than the GC root's (phase3-spec §2.4), like FormListedElement or
// ContextDestructionObserver in node classes. Its WTF hook calls the GCWeakPtrBases verifier.
class GCTestWeakBase : public AbstractRefCountedAndCanMakeWeakPtr<GCTestWeakBase> {
public:
    void weakPtrFactoryDidCreateImpl() const { gcWeakPtrBaseDidCreateImpl(*this); }
protected:
    virtual ~GCTestWeakBase() = default;
};

// Lists GCTestWeakBase in GCWeakPtrBases: both factories are cleared when the object dies.
class GCTestObjectWithListedWeakBase final : public GCTestObject, public GCTestWeakBase {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObjectWithListedWeakBase);
public:
    using GCWeakPtrBases = GCWeakPtrBaseList<GCTestWeakBase>;
    WEBCORE_TESTSUPPORT_EXPORT static Ref<GCTestObjectWithListedWeakBase> create();
    void ref() const final { GCObject::ref(); }
    void deref() const final { GCObject::deref(); }
private:
    GCTestObjectWithListedWeakBase();
};

// Forgets to list GCTestWeakBase: with the verifier on, creating a WeakPtr to that base crashes.
class GCTestObjectWithUnlistedWeakBase final : public GCTestObject, public GCTestWeakBase {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestObjectWithUnlistedWeakBase);
public:
    WEBCORE_TESTSUPPORT_EXPORT static Ref<GCTestObjectWithUnlistedWeakBase> create();
    void ref() const final { GCObject::ref(); }
    void deref() const final { GCObject::deref(); }
private:
    GCTestObjectWithUnlistedWeakBase();
};

// A 16-aligned GC class (phase3-spec §3.2): its subspace has no lower-tier precise cells.
class GCTestAlignedObject final : public GCTestObject {
    WEBCORE_MAKE_GC_ALLOCATED(GCTestAlignedObject);
public:
    WEBCORE_TESTSUPPORT_EXPORT static Ref<GCTestAlignedObject> create();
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
