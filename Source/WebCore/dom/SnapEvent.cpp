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
#include "SnapEvent.h"

#include "Document.h"
#include "Node.h"
#include "TreeScope.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SnapEvent);

SnapEvent::SnapEvent(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
    : Event(EventInterfaceType::SnapEvent, type, initializer, isTrusted)
    , m_snapTargetBlock(WTF::move(initializer.snapTargetBlock))
    , m_snapTargetInline(WTF::move(initializer.snapTargetInline))
{
}

SnapEvent::~SnapEvent() = default;

Ref<SnapEvent> SnapEvent::create(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
{
    return adoptRef(*new SnapEvent(type, WTF::move(initializer), isTrusted));
}

RefPtr<Node> SnapEvent::retargetedSnapTarget(const RefPtr<Node>& snapTarget) const
{
    if (!snapTarget)
        return nullptr;

    // Don't expose snap targets in shadow trees, like ToggleEvent.source.
    if (RefPtr target = dynamicDowncast<Node>(currentTarget()))
        return target->treeScope().retargetToScope(*snapTarget);

    return snapTarget->treeScope().documentScope().retargetToScope(*snapTarget);
}

RefPtr<Node> SnapEvent::snapTargetBlock() const
{
    return retargetedSnapTarget(m_snapTargetBlock);
}

RefPtr<Node> SnapEvent::snapTargetInline() const
{
    return retargetedSnapTarget(m_snapTargetInline);
}

} // namespace WebCore
