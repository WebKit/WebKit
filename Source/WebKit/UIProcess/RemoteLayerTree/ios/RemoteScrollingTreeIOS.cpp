/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "RemoteScrollingTreeIOS.h"

#if PLATFORM(IOS_FAMILY) && ENABLE(UI_SIDE_COMPOSITING)

#include "RemoteScrollingCoordinatorProxy.h"
#include "ScrollingTreeFrameScrollingNodeRemoteIOS.h"
#include "ScrollingTreeOverflowScrollingNodeIOS.h"
#include "ScrollingTreePluginScrollingNodeIOS.h"
#include <WebCore/ScrollingTreeFixedNodeCocoa.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteScrollingTreeIOS);

using namespace WebCore;

Ref<RemoteScrollingTree> RemoteScrollingTree::create(RemoteScrollingCoordinatorProxy& scrollingCoordinator)
{
    return adoptRef(*new RemoteScrollingTreeIOS(scrollingCoordinator));
}

RemoteScrollingTreeIOS::RemoteScrollingTreeIOS(RemoteScrollingCoordinatorProxy& scrollingCoordinatorProxy)
    : RemoteScrollingTree(scrollingCoordinatorProxy)
{
}

RemoteScrollingTreeIOS::~RemoteScrollingTreeIOS() = default;

void RemoteScrollingTreeIOS::scrollingTreeNodeDidScroll(ScrollingTreeScrollingNode& node, ScrollingLayerPositionAction scrollingLayerPositionAction)
{
    RELEASE_ASSERT(isMainRunLoop());

#if ENABLE(THREADED_ANIMATIONS)
    updateProgressBasedTimelinesForNode(node);
    if (RefPtr scrollingCoordinatorProxy = m_scrollingCoordinatorProxy)
        scrollingCoordinatorProxy->progressBasedTimelinesWereUpdatedForNode(node);
#endif

    // Scroll updates for the main frame on iOS are sent via WebPageProxy::updateVisibleContentRects()
    if (node.isRootNode()) {
        ScrollingTree::scrollingTreeNodeDidScroll(node, scrollingLayerPositionAction);
        return;
    }

    RemoteScrollingTree::scrollingTreeNodeDidScroll(node, scrollingLayerPositionAction);

    if (RefPtr scrollingCoordinatorProxy = m_scrollingCoordinatorProxy)
        scrollingCoordinatorProxy->scrollingTreeNodeDidScroll(node.scrollingNodeID());
}

void RemoteScrollingTreeIOS::scrollingTreeNodeWillStartPanGesture(ScrollingNodeID nodeID)
{
    if (m_scrollingCoordinatorProxy)
        protect(m_scrollingCoordinatorProxy)->scrollingTreeNodeWillStartPanGesture(nodeID);
}

Ref<ScrollingTreeNode> RemoteScrollingTreeIOS::createScrollingTreeNode(ScrollingNodeType nodeType, ScrollingNodeID nodeID)
{
    switch (nodeType) {
    case ScrollingNodeType::MainFrame:
    case ScrollingNodeType::Subframe:
        return ScrollingTreeFrameScrollingNodeRemoteIOS::create(*this, nodeType, nodeID);

    case ScrollingNodeType::Overflow:
        return ScrollingTreeOverflowScrollingNodeIOS::create(*this, nodeID);

    case ScrollingNodeType::PluginScrolling:
        return ScrollingTreePluginScrollingNodeIOS::create(*this, nodeID);

    case ScrollingNodeType::FrameHosting:
    case ScrollingNodeType::PluginHosting:
    case ScrollingNodeType::OverflowProxy:
    case ScrollingNodeType::Fixed:
    case ScrollingNodeType::Sticky:
    case ScrollingNodeType::Positioned:
        return RemoteScrollingTree::createScrollingTreeNode(nodeType, nodeID);
    }
    ASSERT_NOT_REACHED();
    return ScrollingTreeFixedNodeCocoa::create(*this, nodeID);
}

} // namespace WebKit

#endif // #if PLATFORM(IOS_FAMILY) && ENABLE(UI_SIDE_COMPOSITING)
