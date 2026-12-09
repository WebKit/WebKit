/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include "GCPersistent.h"
#include <wtf/Ref.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AccessibilityObject;
class AccessibilityNodeObject;
class ContainerNode;
class RenderObject;

struct StitchingContext {
    explicit StitchingContext(const AccessibilityNodeObject&);

    GCPersistent<ContainerNode> lastStitchBreakingAncestor { nullptr };
    SingleThreadWeakPtr<RenderObject> lastRenderer { nullptr };
    RefPtr<const AccessibilityNodeObject> containingBlockFlowObject { nullptr };
};

enum class StitchAction : uint8_t {
    Continue, // Add this text to the current group.
    BreakAndSkip, // Finalize the current group; skip this text (link entry, re-ownership, generated content).
    BreakAndAdd, // Finalize the current group; this text starts a new group (boundary crossing).
};

StitchAction stitchActionFor(const RenderObject&, const AccessibilityObject&, StitchingContext&);

} // namespace WebCore
