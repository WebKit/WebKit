/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/AXObjectCache.h>
#include <WebCore/AXRemoteFrame.h>
#include <WebCore/AccessibilityObject.h>
#include <WebCore/ScrollView.h>

namespace WebCore {

class AXLocalFrame;
class AXRemoteFrame;
class AccessibilityScrollbar;
class Scrollbar;
class ScrollView;

class AccessibilityScrollView final : public AccessibilityObject {
public:
    static Ref<AccessibilityScrollView> create(AXID, ScrollView&, AXObjectCache&);
    AccessibilityRole determineAccessibilityRole() final;
    ScrollView* scrollView() const final { return currentScrollView(); }

    virtual ~AccessibilityScrollView();

    AccessibilityObject* webAreaObject() const final;
    void setNeedsToUpdateChildren() final { m_childrenDirty = true; }

    AXRemoteFrame* remoteFrame() const LIFETIME_BOUND { return m_remoteFrame.get(); }
    // Binds the remote frame child to the process now hosting the frame, after the frame moved to another process.
    void rebindRemoteFrame();

    RefPtr<StringImpl> ownerDebugDescription() const;
    RefPtr<StringImpl> extraDebugInfo() const final;

    AccessibilityObject* parentObject() const final;
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    AccessibilityObject* crossFrameParentObject() const final;
    AccessibilityObject* crossFrameChildObject() const final;

    // The AXLocalFrame that proxies this hosted (iframe) frame's content in the parent frame's
    // accessibility tree. Only non-null on a FrameHost scroll view (i.e. when !isRoot()).
    AXLocalFrame* localFrame() const LIFETIME_BOUND { return m_localFrame.get(); }

    // Returns the screen position and transform for this frame.
    // Reads from the AXObjectCache's cached value, populated asynchronously via IPC.
    // On first access when cache is empty, fires an async requestFrameScreenPosition.
    AXFrameGeometry frameGeometry() const;
    IntPoint frameScreenPosition() const final { return frameGeometry().screenPosition; }
    AffineTransform frameScreenTransform() const final { return frameGeometry().screenTransform; }
    NODELETE IntPoint frameViewOriginScrollPosition() const;

    bool isFrameGeometryInitialized() const final;

    void setInheritedFrameState(InheritedFrameState);
    const InheritedFrameState& inheritedFrameState() const LIFETIME_BOUND { return m_inheritedFrameState; }
    bool isARIAHidden() const final;
    void updateHostedFrameInheritedState();

    // Returns true if the iframe element (or ancestors) cause the content to be hidden.
    // We can't use isIgnored() because FrameHost scroll views are always ignored (see computeIsIgnored).
    bool isHostingFrameHidden() const { return isAXHidden(); }
    bool isHostingFrameInert() const;
    bool isHostingFrameRenderHidden() const;
    bool isIgnoredFromHostingFrame() const { return isHostingFrameHidden() || isHostingFrameInert() || isHostingFrameRenderHidden(); }
    // The accessible name of the iframe element, which names the hosted frame's web area.
    RefPtr<StringImpl> hostingFrameName() const;
#endif // ENABLE(ACCESSIBLITY_LOCAL_FRAME)

private:
    explicit AccessibilityScrollView(AXID, ScrollView&, AXObjectCache&);
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    InheritedFrameState hostingFrameInheritedState() const { return { isHostingFrameHidden(), isHostingFrameInert(), isHostingFrameRenderHidden(), hostingFrameName() }; }
#endif
    void detachRemoteParts(AccessibilityDetachmentType) final;

    ScrollView* currentScrollView() const;
    ScrollableArea* getScrollableAreaIfScrollable() const final { return currentScrollView(); }
    void scrollTo(const IntPoint&) const final;
    bool computeIsIgnored() const final;
    bool isAccessibilityScrollViewInstance() const final { return true; }
    bool isEnabled() const final { return true; }
    bool hasRemoteFrameChild() const final { return m_remoteFrame; }

    bool isRoot() const final;
    bool isAttachment() const final;
    PlatformWidget platformWidget() const final;
    Widget* widgetForAttachmentView() const final { return currentScrollView(); }

    AccessibilityObject* scrollBar(AccessibilityOrientation) final;
    void addChildren() final;
    void clearChildren() final;
    RefPtr<AXCoreObject> accessibilityHitTest(const IntPoint&) const final;
    void updateChildrenIfNecessary() final;
    void updateScrollbars();
    void setFocused(bool) final;
    bool canSetFocusAttribute() const final;
    bool isFocused() const final;
    void addLocalFrameChild();
#if PLATFORM(COCOA)
    void bindRemoteFrame(AXRemoteFrame&);
#endif
    void addRemoteFrameChild();
    const AccessibilityScrollView* frameRootScrollView() const;

    Document* document() const final;
    LocalFrameView* documentFrameView() const final;
    LayoutRect elementRect() const final;
    LayoutRect boundingBoxRect() const final { return elementRect(); }
    AccessibilityObject* horizontalScrollbar() const LIFETIME_BOUND { return m_horizontalScrollbar.get(); }
    AccessibilityObject* verticalScrollbar() const LIFETIME_BOUND { return m_verticalScrollbar.get(); }
    HTMLFrameOwnerElement* frameOwnerElement() const { return m_frameOwnerElement; }

    AccessibilityObject* firstChild() const final { return webAreaObject(); }
    RefPtr<AccessibilityScrollbar> addChildScrollbar(Scrollbar*);
    void removeChildScrollbar(AccessibilityObject*);

    bool m_childrenDirty;
    // Memoized result of isRoot(), which is invariant for this object's lifetime (see isRoot()).
    mutable std::optional<bool> m_isRoot;
    SingleThreadWeakPtr<ScrollView> m_scrollView;
    WeakPtr<HTMLFrameOwnerElement, WeakPtrImplWithEventTargetData> m_frameOwnerElement;
    RefPtr<AccessibilityObject> m_horizontalScrollbar;
    RefPtr<AccessibilityObject> m_verticalScrollbar;
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    const RefPtr<AXLocalFrame> m_localFrame;
    InheritedFrameState m_inheritedFrameState;
#endif
    RefPtr<AXRemoteFrame> m_remoteFrame;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::AccessibilityScrollView)
    static bool isType(const WebCore::AccessibilityObject& object) { return object.isAccessibilityScrollViewInstance(); }
    static bool isType(const WebCore::AXCoreObject& object)
    {
        auto* accessibilityObject = dynamicDowncast<WebCore::AccessibilityObject>(object);
        return accessibilityObject && accessibilityObject->isAccessibilityScrollViewInstance();
    }
SPECIALIZE_TYPE_TRAITS_END()
