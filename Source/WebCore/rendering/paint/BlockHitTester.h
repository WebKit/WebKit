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

#include "DisplayIteratorBox.h"
#include "HitTestLocation.h"
#include "LayoutPoint.h"
#include "RenderObjectEnums.h"
#include <wtf/CheckedRef.h>
#include <wtf/Vector.h>

namespace WebCore {

class HitTestRequest;
class HitTestResult;
class RenderBlock;
class RenderBox;

namespace Paint {

// The static functions hit test one block. hitTest() walks the block's subtree in reverse paint order with
// BlockPaintOrderIterator when the subtree can be iterated, using a BlockHitTester instance for the walk.
class BlockHitTester {
public:
    static bool hitTestAtOrigin(const DisplayIterator::BlockBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction);
    static bool hitTest(const RenderBlock&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction);

    // Hit tests the block's scrollbars and scroll corner.
    static bool isPointInOverflowControl(const RenderBlock&, HitTestResult&, const LayoutPoint& locationInContainer, const LayoutPoint& origin);

private:
    BlockHitTester(const DisplayIterator::BlockBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction);

    bool hitTestSubtree();

    static bool hitTestBlockOrSubtree(const DisplayIterator::BlockBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& origin, HitTestAction);

    static bool hitTestBlock(const DisplayIterator::BlockBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& origin, HitTestAction);
    static bool hitTestChildren(const DisplayIterator::BlockBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& adjustedLocation, HitTestAction);
    static bool hitTestContents(const RenderBlock&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& scrolledOffset, HitTestAction);
    static bool hitTestInlineChildren(const RenderBlock&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& scrolledOffset, HitTestAction);

    enum class HitTestBlockType : bool { Block, StackingContainer };
    static bool hitTestChild(const RenderBlock&, const DisplayIterator::UnfragmentedBox& child, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& origin, HitTestAction, HitTestBlockType);
    static bool hitTestFloat(const RenderBlock&, const DisplayIterator::UnfragmentedBox& floatBox, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& origin);
    static bool hitTestExcludedChildrenInBorder(const RenderBlock&, const HitTestRequest&, HitTestResult&, const HitTestLocation&, const LayoutPoint& adjustedLocation, HitTestAction);

    struct Parent {
        HitTestAction action;
        bool shouldHitTestContent;
        // False when the location is outside the block's clip, so nothing inside it can be hit.
        bool checkChildren;
    };

    bool hitTestLegendAfterItems(const DisplayIterator::BlockBox&, HitTestAction, const LayoutPoint& adjustedLocation);
    bool hitTestOutsideListMarker(const RenderBlock&, HitTestAction, const LayoutPoint& adjustedLocation);

    // A stacking container being hit tested, one walk per action.
    struct StackingContainer {
        size_t depth;
        uint8_t actionIndex { 0 };
    };

    void pushParent(Parent&& parent) { m_parentStack.append(WTF::move(parent)); }
    void popParent() { m_parentStack.removeLast(); }
    const Parent& parent() const LIFETIME_BOUND { return m_parentStack.last(); }

    const DisplayIterator::BlockBox m_box;
    const CheckedRef<const RenderBlock> m_block;
    const HitTestRequest& m_request;
    HitTestResult& m_result;
    const HitTestLocation& m_location;
    const LayoutPoint m_origin;
    const HitTestAction m_action;
    Vector<Parent, 16> m_parentStack;
    Vector<StackingContainer, 4> m_stackingContainerStack;
};

} // namespace Paint
} // namespace WebCore
