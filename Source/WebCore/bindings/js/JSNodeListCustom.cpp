/*
 * Copyright (C) 2007-2021 Apple Inc. All rights reserved.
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
#include "JSNodeList.h"

#include "ChildNodeList.h"
#include "LiveNodeList.h"
#include "NodeList.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/HeapCellInlines.h>
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <JavaScriptCore/StructureInlines.h>
#include <wtf/text/AtomString.h>


namespace WebCore {
using namespace JSC;

// GC DOM: the same predicate as the JSNodeListOwner of non-GC wrappers. A list with custom
// properties stays alive (keeping its JS identity) while its owner node's tree is alive, i.e. while
// the owner node's cell is marked (INTERFACE-CHANGES P5-L2).
// The main-world wrapper is the list's own cell (registered as a conditional root on exposure);
// an isolated-world wrapper is checked through its out-of-line owner.
bool JSNodeList::isWrapperReachableFromOpaqueRoots(JSObject& wrapper, NodeList& nodeList, AbstractSlotVisitor& visitor, ASCIILiteral* reason)
{
    if (!wrapper.hasCustomProperties())
        return false;

    // Cannot ref the node list as this gets called from a GC thread. The type checks are virtual
    // calls, which is safe: only exposed cells and live out-of-line wrappers get here, and both
    // wrap a fully constructed list.
    SUPPRESS_UNCOUNTED_LOCAL if (auto* liveNodeList = dynamicDowncast<LiveNodeList>(nodeList)) {
        if (reason) [[unlikely]]
            *reason = "LiveNodeList owner is marked"_s;

        return isGCNodeMarked(visitor, liveNodeList->ownerNode());
    }

    // Cannot ref the node list as this gets called from a GC thread.
    SUPPRESS_UNCOUNTED_LOCAL if (auto* childNodeList = dynamicDowncast<ChildNodeList>(nodeList)) {
        if (reason) [[unlikely]]
            *reason = "ChildNodeList owner is marked"_s;

        return isGCNodeMarked(visitor, childNodeList->ownerNode());
    }

    // Cannot ref the node list as this gets called from a GC thread.
    SUPPRESS_UNCOUNTED_LOCAL if (auto* emptyNodeList = dynamicDowncast<EmptyNodeList>(nodeList)) {
        if (reason) [[unlikely]]
            *reason = "EmptyNodeList owner is marked"_s;

        return isGCNodeMarked(visitor, emptyNodeList->ownerNode());
    }
    return false;
}

} // namespace WebCore
