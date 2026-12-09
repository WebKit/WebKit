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

#include "config.h"
#include "GCTestObject.h"

#include "EventTargetInlines.h"
#include "GCTestEventTarget.h"
#include "JSGCTestObject.h"
#include "Node.h"
#include "TreeScope.h"

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(GCTestObject);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(GCTestObjectWithListedWeakBase, GCTestObject);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(GCTestObjectWithUnlistedWeakBase, GCTestObject);
WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(GCTestAlignedObject, GCTestObject);

static unsigned s_liveCount;
static void (*s_destructorObserver)(GCTestObject&);

Ref<GCTestObject> GCTestObject::create(const String& name)
{
    return adoptRef(*new GCTestObject(name));
}

GCTestObject::GCTestObject(const String& name)
    : m_name(name)
{
    didConstructGCRoot(this);
    ++s_liveCount;
}

GCTestObject::~GCTestObject()
{
    // Runs at sweep. Must not deref a GC referent of a GCMember (D11); the members' own
    // destructors defer refcounted derefs.
    ASSERT(s_liveCount);
    --s_liveCount;
    if (s_destructorObserver)
        s_destructorObserver(*this);
}

Ref<GCTestObjectWithListedWeakBase> GCTestObjectWithListedWeakBase::create()
{
    return adoptRef(*new GCTestObjectWithListedWeakBase);
}

GCTestObjectWithListedWeakBase::GCTestObjectWithListedWeakBase()
    : GCTestObject("listed"_s)
{
    RELEASE_ASSERT(static_cast<void*>(static_cast<GCTestObject*>(this)) == static_cast<void*>(this));
}

Ref<GCTestObjectWithUnlistedWeakBase> GCTestObjectWithUnlistedWeakBase::create()
{
    return adoptRef(*new GCTestObjectWithUnlistedWeakBase);
}

GCTestObjectWithUnlistedWeakBase::GCTestObjectWithUnlistedWeakBase()
    : GCTestObject("unlisted"_s)
{
}

Ref<GCTestAlignedObject> GCTestAlignedObject::create()
{
    return adoptRef(*new GCTestAlignedObject);
}

GCTestAlignedObject::GCTestAlignedObject()
    : GCTestObject("aligned"_s)
{
    static_assert(alignof(GCTestAlignedObject) == 16);
}

unsigned GCTestObject::liveCount()
{
    return s_liveCount;
}

void GCTestObject::setDestructorObserverForTesting(void (*observer)(GCTestObject&))
{
    s_destructorObserver = observer;
}

void GCTestObject::setNode(RefPtr<Node>&& node)
{
    m_node.set(*this, WTF::move(node));
}

EventTarget* GCTestObject::eventTarget() const
{
    return m_eventTarget.get();
}

void GCTestObject::setEventTarget(EventTarget* target)
{
    m_eventTarget.set(*this, target);
}

GCTestEventTarget* GCTestObject::gcEventTarget() const
{
    SUPPRESS_UNCOUNTED_LOCAL auto* target = m_eventTarget.get();
    // Nodes are GC-allocated EventTargets too.
    if (!target || target->isNode() || !target->isGCAllocatedEventTarget())
        return nullptr;
    // GCTestEventTarget is the only non-node GC-allocated EventTarget the tests store here.
    return static_cast<GCTestEventTarget*>(target);
}

void GCTestObject::setGcEventTarget(RefPtr<GCTestEventTarget>&& target)
{
    m_eventTarget.set(*this, target.get());
}

Node* GCTestObject::eventTargetNode() const
{
    return dynamicDowncast<Node>(m_eventTarget.get());
}

void GCTestObject::setEventTargetNode(RefPtr<Node>&& node)
{
    m_eventTarget.set(*this, node.get());
}

void GCTestObject::setStrongTarget(RefPtr<GCTestObject>&& target)
{
    m_strongTarget.set(*this, WTF::move(target));
}

void GCTestObject::setLink(GCTestObject* target)
{
    m_link.set(*this, target);
}

TreeScope* GCTestObject::treeScope() const
{
    return m_treeScope.get();
}

void GCTestObject::setTreeScope(TreeScope* treeScope)
{
    m_treeScope.set(*this, treeScope);
}

void GCTestObject::setWeakTarget(RefPtr<GCTestObject>&& target)
{
    m_weakTarget = target.get();
}

void GCTestObject::appendChild(GCTestObject& child)
{
    m_children.append(*this, child);
}

GCTestObject* GCTestObject::childAt(unsigned index) const
{
    if (index >= m_children.size())
        return nullptr;
    return m_children.at(index);
}

void GCTestObject::clearChildren()
{
    m_children.clear(*this);
}

void GCTestObject::insertChild(unsigned index, GCTestObject& child)
{
    m_children.insert(*this, index, child);
}

void GCTestObject::removeChildAt(unsigned index)
{
    m_children.removeAt(*this, index);
}

void GCTestObject::moveChild(unsigned oldIndex, unsigned newIndex)
{
    m_children.moveTo(*this, oldIndex, newIndex);
}

size_t GCTestObject::childIndex(const GCTestObject& child) const
{
    return m_children.find(child);
}

} // namespace WebCore
