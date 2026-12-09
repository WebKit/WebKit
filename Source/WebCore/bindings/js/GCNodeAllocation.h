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

// Allocation macros for Node and its subclasses (phase3-spec §2.1). They replace the TZone macros in node
// classes (the X2 macro swap) and make the class GC-allocated (GCAllocation.h).

#include <WebCore/GCAllocation.h>

#define WEBCORE_MAKE_NODE_ALLOCATED(Class) WEBCORE_MAKE_GC_ALLOCATED(Class)
// s_gcTypeInfo is WEBCORE_EXPORT in every GC class, so the export macro is not needed.
#define WEBCORE_MAKE_NODE_ALLOCATED_EXPORT(Class, Export) WEBCORE_MAKE_GC_ALLOCATED(Class)
// Node only: it is the GC root of every node class.
#define WEBCORE_MAKE_NODE_ALLOCATED_ROOT(Class) \
    WEBCORE_MAKE_GC_ALLOCATED(Class) \
public: \
    using GCRootType = Class; \
private:
#define WEBCORE_MAKE_NODE_ALLOCATED_IMPL(Class) WEBCORE_MAKE_GC_ALLOCATED_IMPL(Class)
#define WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(Class, IDLClass) WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(Class, IDLClass)
#define WEBCORE_MAKE_NODE_ALLOCATED_ROOT_IMPL(Class) WEBCORE_MAKE_GC_ALLOCATED_IMPL(Class)

namespace JSC {
class AbstractSlotVisitor;
class SlotVisitor;
}

namespace WebCore {

class Node;

// Memory a node owns outside its cell (phase3-spec §14.1, item X5). Node bytes are heap bytes; what they
// own is reported as extra memory, in constants that need neither a virtual call nor a non-GC pointer.
// The mutator reports a rare data or unique ElementData allocation (Node::materializeRareData(),
// Element::createUniqueElementData()). Main thread.
WEBCORE_EXPORT void reportExtraMemoryAllocatedForNode(const Node&, size_t);
// The size reported for a node's rare data: sizeof(ElementRareData) or sizeof(NodeRareData).
WEBCORE_EXPORT size_t nodeRareDataExtraMemoryCost(bool isElement);
// Node::visitGCMembers() reports what its rare-data pointer says it owns:
//     if (hasRareData())
//         reportNodeRareDataVisited(visitor, isElementNode());
// GC thread: that reads only the pointer and the type flags. (ElementData is not reported here: telling a
// unique one from a shared one would follow a non-GC pointer that the mutator may be replacing.)
template<typename Visitor> void reportNodeRareDataVisited(Visitor& visitor, bool isElement)
{
    visitor.reportExtraMemoryVisited(nodeRareDataExtraMemoryCost(isElement));
}

// The document-detach collection trigger (§14.2): ContainerNode's removal of a subtree whose root was
// connected. More than this many removed nodes asks for a collection soon (GarbageCollectionController::
// garbageCollectSoon(), as WindowProxy destruction does), at most once per full collection.
inline constexpr unsigned removedConnectedNodeCountForCollection = 1000;
WEBCORE_EXPORT void collectGarbageSoonAfterRemovingConnectedNodes();
inline void didRemoveConnectedNodes(unsigned count)
{
    if (count > removedConnectedNodeCountForCollection) [[unlikely]]
        collectGarbageSoonAfterRemovingConnectedNodes();
}

} // namespace WebCore
