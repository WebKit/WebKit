/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "NodeList.h"

#include "JSDOMGCWrapper.h"
#include "JSNode.h"
#include <JavaScriptCore/JSCInlines.h>

namespace WebCore {
using namespace JSC;

NodeList::NodeList()
{
    didConstructGCRoot(this);
    // gcCell() and wrapped() are constant offsets, and JSC finds the EmbedderArrayLike at cell + 16.
    ASSERT(std::bit_cast<uintptr_t>(this) == std::bit_cast<uintptr_t>(gcCell(*this)) + JSDOMGCWrapper<NodeList>::inlineObjectOffset);
    ASSERT(std::bit_cast<uintptr_t>(static_cast<EmbedderArrayLike*>(this)) == std::bit_cast<uintptr_t>(this));
}

NodeList::~NodeList() = default;

void NodeList::reportExtraMemoryAllocated(size_t cost) const
{
    if (!cost)
        return;
    auto* cell = gcCell(*this);
    cell->vm().heap.reportExtraMemoryAllocated(cell, cost);
}

int64_t NodeList::fastIndexOf(JSGlobalObject* globalObject, JSValue searchElement, uint64_t startIndex, uint64_t length)
{
    auto& vm = getVM(globalObject);
    SUPPRESS_UNCOUNTED_LOCAL auto* unwrappedSearchElement = JSNode::toWrapped(vm, searchElement);
    if (!unwrappedSearchElement)
        return -1;
    unsigned collectionLength = this->length();
    unsigned end = length < collectionLength ? length : collectionLength;
    unsigned start = startIndex < end ? startIndex : end;
    for (unsigned i = start; i < end; ++i) {
        if (item(i) == unwrappedSearchElement)
            return i;
    }
    return -1;
}

} // namespace WebCore
