/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "MutationRecord.h"

#include "CharacterData.h"
#include "GCMember.h"
#include "JSMutationRecord.h"
#include "StaticNodeList.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/StdLibExtras.h>

namespace WebCore {

// The concrete records. They are not in an anonymous namespace because each one has an exported
// s_gcTypeInfo (WEBCORE_MAKE_GC_ALLOCATED). Their destructors run at sweep; the GCMembers'
// releases of refcounted nodes are deferred until after the sweep.

class ChildListRecord final : public MutationRecord {
    WEBCORE_MAKE_GC_ALLOCATED(ChildListRecord);
public:
    // The siblings are taken by value: the caller (ChildListMutationAccumulator) moves its members in
    // and expects them to be null afterwards, and the GCMembers below only read the pointers.
    ChildListRecord(ContainerNode& target, Ref<NodeList>&& added, Ref<NodeList>&& removed, RefPtr<Node> previousSibling, RefPtr<Node> nextSibling)
        : m_target(*this, &target)
        , m_addedNodes(*this, added.ptr())
        , m_removedNodes(*this, removed.ptr())
        , m_previousSibling(*this, previousSibling.get())
        , m_nextSibling(*this, nextSibling.get())
    {
    }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        MutationRecord::visitGCMembers(visitor);
        // The nodes add their opaque roots (refcounted until the Node flip). The node lists are
        // StaticNodeLists, traced: they add the opaque roots of the nodes they hold.
        m_target.visit(visitor, *this);
        m_previousSibling.visit(visitor, *this);
        m_nextSibling.visit(visitor, *this);
        m_addedNodes.visit(visitor, *this);
        m_removedNodes.visit(visitor, *this);
    }

private:
    const AtomString& type() override;
    Node& target() override { return *m_target; }
    NodeList& addedNodes() override { return *m_addedNodes; }
    NodeList& removedNodes() override { return *m_removedNodes; }
    Node* previousSibling() override { return m_previousSibling.get(); }
    Node* nextSibling() override { return m_nextSibling.get(); }

    GCMember<ContainerNode> m_target;
    GCMember<NodeList> m_addedNodes;
    GCMember<NodeList> m_removedNodes;
    GCMember<Node> m_previousSibling;
    GCMember<Node> m_nextSibling;
};

class RecordWithEmptyNodeLists : public MutationRecord {
public:
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        MutationRecord::visitGCMembers(visitor);
        m_target.visit(visitor, *this);
        // Empty lists, created on first access; traced so that they keep their JS identity.
        m_addedNodes.visit(visitor, *this);
        m_removedNodes.visit(visitor, *this);
    }

protected:
    RecordWithEmptyNodeLists(Node& target, const String& oldValue)
        : m_target(*this, &target)
        , m_oldValue(oldValue)
    {
    }

private:
    Node& target() override { return *m_target; }
    String oldValue() override { return m_oldValue; }
    NodeList& addedNodes() override { return lazilyInitializeEmptyNodeList(m_addedNodes); }
    NodeList& removedNodes() override { return lazilyInitializeEmptyNodeList(m_removedNodes); }

    NodeList& lazilyInitializeEmptyNodeList(GCMember<NodeList>& nodeList)
    {
        if (!nodeList) {
            // The allocation can run a GC: this record is alive because its wrapper is in use.
            Ref list = StaticNodeList::create();
            nodeList.set(*this, list.ptr());
        }
        return *nodeList;
    }

    GCMember<Node> m_target;
    String m_oldValue;
    GCMember<NodeList> m_addedNodes;
    GCMember<NodeList> m_removedNodes;
};

class AttributesRecord final : public RecordWithEmptyNodeLists {
    WEBCORE_MAKE_GC_ALLOCATED(AttributesRecord);
public:
    AttributesRecord(Element& target, const QualifiedName& name, const AtomString& oldValue)
        : RecordWithEmptyNodeLists(target, oldValue)
        , m_attributeName(name.localName())
        , m_attributeNamespace(name.namespaceURI())
    {
    }

private:
    const AtomString& type() override;
    const AtomString& attributeName() override { return m_attributeName; }
    const AtomString& attributeNamespace() override { return m_attributeNamespace; }

    AtomString m_attributeName;
    AtomString m_attributeNamespace;
};

class CharacterDataRecord final : public RecordWithEmptyNodeLists {
    WEBCORE_MAKE_GC_ALLOCATED(CharacterDataRecord);
public:
    CharacterDataRecord(CharacterData& target, const String& oldValue)
        : RecordWithEmptyNodeLists(target, oldValue)
    {
    }

private:
    const AtomString& type() override;
};

class MutationRecordWithNullOldValue final : public MutationRecord {
    WEBCORE_MAKE_GC_ALLOCATED(MutationRecordWithNullOldValue);
public:
    MutationRecordWithNullOldValue(MutationRecord& record)
        : m_record(*this, &record)
    {
    }

    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        MutationRecord::visitGCMembers(visitor);
        // A traced edge: the wrapped record is a GC object, which traces its own nodes.
        m_record.visit(visitor, *this);
    }

private:
    const AtomString& type() override { return m_record->type(); }
    Node& target() override { return m_record->target(); }
    NodeList& addedNodes() override { return m_record->addedNodes(); }
    NodeList& removedNodes() override { return m_record->removedNodes(); }
    Node* previousSibling() override { return m_record->previousSibling(); }
    Node* nextSibling() override { return m_record->nextSibling(); }
    const AtomString& attributeName() override { return m_record->attributeName(); }
    const AtomString& attributeNamespace() override { return m_record->attributeNamespace(); }

    String oldValue() override { return String(); }

    GCMember<MutationRecord> m_record;
};

WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(ChildListRecord, MutationRecord);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(AttributesRecord, MutationRecord);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(CharacterDataRecord, MutationRecord);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(MutationRecordWithNullOldValue, MutationRecord);

const AtomString& ChildListRecord::type()
{
    static MainThreadNeverDestroyed<const AtomString> childList("childList"_s);
    return childList;
}

const AtomString& AttributesRecord::type()
{
    static MainThreadNeverDestroyed<const AtomString> attributes("attributes"_s);
    return attributes;
}

const AtomString& CharacterDataRecord::type()
{
    static MainThreadNeverDestroyed<const AtomString> characterData("characterData"_s);
    return characterData;
}

Ref<MutationRecord> MutationRecord::createChildList(ContainerNode& target, Ref<NodeList>&& added, Ref<NodeList>&& removed, RefPtr<Node>&& previousSibling, RefPtr<Node>&& nextSibling)
{
    // The arguments' references (pins on the lists) keep everything alive across the allocation.
    return adoptRef(static_cast<MutationRecord&>(*new ChildListRecord(target, WTF::move(added), WTF::move(removed), WTF::move(previousSibling), WTF::move(nextSibling))));
}

Ref<MutationRecord> MutationRecord::createAttributes(Element& target, const QualifiedName& name, const AtomString& oldValue)
{
    return adoptRef(static_cast<MutationRecord&>(*new AttributesRecord(target, name, oldValue)));
}

Ref<MutationRecord> MutationRecord::createCharacterData(CharacterData& target, const String& oldValue)
{
    return adoptRef(static_cast<MutationRecord&>(*new CharacterDataRecord(target, oldValue)));
}

Ref<MutationRecord> MutationRecord::createWithNullOldValue(MutationRecord& record)
{
    return adoptRef(static_cast<MutationRecord&>(*new MutationRecordWithNullOldValue(record)));
}

MutationRecord::~MutationRecord() = default;

} // namespace WebCore
