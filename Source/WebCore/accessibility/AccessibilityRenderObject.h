/*
 * Copyright (C) 2008 Apple Inc. All rights reserved.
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
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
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

#include "AccessibilityNodeObject.h"
#include "CharacterRange.h"
#include "LayoutRect.h"
#include "PluginViewBase.h"
#include "RenderObject.h"
#include <wtf/Forward.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AccessibilitySVGObject;
class AccessibilityTextSegment;
class AXObjectCache;
class Element;
class HTMLAreaElement;
class HTMLElement;
class HTMLLabelElement;
class HTMLMapElement;
class HTMLMediaElement;
class IntPoint;
class IntSize;
class LocalFrameView;
class Node;
class RenderTextControl;
class RenderView;
class VisibleSelection;

class AccessibilityRenderObject : public AccessibilityNodeObject {
public:
    NODELETE static Ref<AccessibilityRenderObject> create(AXID, RenderObject&, AXObjectCache&);
    NODELETE static Ref<AccessibilityRenderObject> create(AXID, Node&, AXObjectCache&);
    virtual ~AccessibilityRenderObject();

    // Returns true if the renderer changed.
    bool setRendererIfNeeded(RenderObject* renderer)
    {
        if (m_renderer == renderer)
            return false;
        m_renderer = renderer;
        return true;
    }

    FloatRect localRect() const final;
    FloatRect initialRelativeFrame() const final;
    bool isNonLayerSVGObject() const final;

    bool isAttachment() const final;
#if ENABLE(ATTACHMENT_ELEMENT)
    bool isAttachmentElement() const final;
#endif
    bool isDetached() const final { return !m_renderer && AccessibilityNodeObject::isDetached(); }
    bool isOffScreen() const final;
    bool hasBoldFont() const final;
    bool hasItalicFont() const final;
    bool hasPlainText() const final;
    bool hasSameFont(AXCoreObject&) final;
    bool hasSameFontColor(AXCoreObject&) final;
    bool hasSameStyle(AXCoreObject&) final;
    bool hasUnderline() const final;

    void setAccessibleName(const AtomString&) final;

    int layoutCount() const final;

    AccessibilityObject* firstChild() const final;
    AccessibilityObject* previousSibling() const final;
    AccessibilityObject* nextSibling() const final;
    AccessibilityObject* parentObject() const override;
    RefPtr<AccessibilityObject> observableObject() const override;
    RefPtr<AXCoreObject> titleUIElement() const final;

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    AccessibilityObject* crossFrameParentObject() const final;
    AccessibilityObject* crossFrameChildObject() const final;
#endif

    // Should be called on the root accessibility object to kick off a hit test.
    RefPtr<AXCoreObject> accessibilityHitTest(const IntPoint&) const final;

    RefPtr<Element> anchorElement() const final;

    LayoutRect boundingBoxRect() const final;

    RenderObject* renderer() const final { return m_renderer.get(); }
    Document* document() const final;

    URL url() const override;
    CharacterRange selectedTextRange() const final;
    int insertionPointLineNumber() const final;
    String stringValue() const override;
    String textUnderElement(TextUnderElementMode = TextUnderElementMode()) const override;
    String selectedText() const final;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    AXTextRuns textRuns() final;
    String listMarkerText() const final;
#endif

    bool isWidget() const final;
    Widget* widget() const final;
    Widget* widgetForAttachmentView() const final;
    AccessibilityChildrenVector documentLinks() final;
    LocalFrameView* documentFrameView() const final;
    bool isPlugin() const final { return is<PluginViewBase>(widget()); }

#if PLATFORM(IOS_FAMILY)
    void enterFullscreen() const;
    void toggleMute();

    String interactiveVideoDuration() const;
    bool isPlaying() const;
    bool isAutoplayEnabled() const;
    bool isMuted() const;
    bool isMediaObject() const override;
#endif

    void setSelectedTextRange(CharacterRange&&) final;
    bool setValue(const String&) override;
    bool press() override;

    void addChildren() override;
    bool canHaveChildren() const override;

    // A preformatted text object with two or more paragraphs is ignored and exposed through one
    // AccessibilityTextSegment child per paragraph.
    bool hasTextSegments() const { return !textSegmentRanges().isEmpty(); }
    AccessibilityTextSegment* textSegmentForDOMOffset(unsigned) const;
    AXCoreObject* textSegmentContainingOffset(unsigned) const final;
    // Recomputes the paragraphs after the text changed, keeping the existing segments where possible.
    void updateTextSegments();
    // Rebuilds the segments after a change that can alter whether the text is split at all (e.g. its style).
    void invalidateTextSegments();
    // Removes the segments, e.g. when the text loses its renderer.
    void removeTextSegments();
    // Whether the text is hidden (e.g. aria-hidden, inert or visibility: hidden), so its segments are too.
    bool textSegmentsAreHidden() const { return defaultObjectInclusion() == AccessibilityObjectInclusion::IgnoreObject; }

    IntRect boundsForVisiblePositionRange(const VisiblePositionRange&) const final;
    void setSelectedVisiblePositionRange(const VisiblePositionRange&) const final;
    bool isVisiblePositionRangeInDifferentDocument(const VisiblePositionRange&) const;

    VisiblePosition visiblePositionForIndex(unsigned indexValue, bool lastIndexOK) const final;
    int index(const VisiblePosition&) const final;

    VisiblePosition visiblePositionForIndex(int) const final;
    int indexForVisiblePosition(const VisiblePosition&) const final;

    CharacterRange doAXRangeForLine(unsigned) const final;
    CharacterRange doAXRangeForIndex(unsigned) const final;

    String doAXStringForRange(const CharacterRange&) const final;
    IntRect doAXBoundsForRange(const CharacterRange&) const final;
    IntRect doAXBoundsForRangeUsingCharacterOffset(const CharacterRange&) const final;

    String secureFieldValue() const final;
    void labelText(Vector<AccessibilityText>&) const override;
protected:
    explicit AccessibilityRenderObject(AXID, RenderObject&, AXObjectCache&);
    explicit AccessibilityRenderObject(AXID, Node&, AXObjectCache&);
    void detachRemoteParts(AccessibilityDetachmentType) final;
    ScrollableArea* getScrollableAreaIfScrollable() const final;
    void scrollTo(const IntPoint&) const final;

    bool shouldIgnoreAttributeRole() const final;
    AccessibilityRole determineAccessibilityRole() override;
    bool computeIsIgnored() const override;
    std::optional<AccessibilityChildrenVector> imageOverlayElements() final;

#if ENABLE(MATHML)
    virtual bool isIgnoredElementWithinMathTree() const;
#endif

    SingleThreadWeakPtr<RenderObject> m_renderer;

private:
    bool isAccessibilityRenderObject() const final { return true; }
    bool isAllowedChildOfTree() const;
    bool isInsideIgnoredImageOverlay() const;
    AccessibilityObject* containingTree() const;
    CharacterRange documentBasedSelectedTextRange() const;
    RefPtr<Element> rootEditableElementForPosition(const Position&) const;
    bool elementIsTextControl(const Element&) const;
    Path elementPath() const final;
    bool supportsPath() const final;

    RefPtr<AccessibilityObject> accessibilityImageMapHitTest(HTMLAreaElement&, const IntPoint&) const;
    AccessibilityObject* associatedImageObject(HTMLMapElement&) const;
    RefPtr<AccessibilityObject> elementAccessibilityHitTest(const IntPoint&) const override;

    bool renderObjectIsObservable(RenderObject&) const;

    bool computeIsIgnoredIgnoringTextSegments() const;
    const Vector<CharacterRange>& textSegmentRanges() const;
    void addTextSegmentChildren();
    NODELETE RenderObject* renderParentObject() const;
    RenderObject* markerRenderer() const;

    bool isSVGImage() const;
    void detachRemoteSVGRoot();
    enum class CreateIfNecessary : bool { No, Yes };
    RefPtr<AccessibilitySVGObject> remoteSVGRootElement(CreateIfNecessary) const;
    RefPtr<AccessibilityObject> remoteSVGElementHitTest(const IntPoint&) const;
    void offsetBoundingBoxForRemoteSVGElement(LayoutRect&) const;

#if USE(ATSPI)
    void addNodeOnlyChildren();
    void addCanvasChildren();
#endif // USE(ATSPI)
    void addTextFieldChildren();
    void addImageMapChildren();
    void addAttachmentChildren();
    void addRemoteSVGChildren();
#if PLATFORM(MAC)
    void updateAttachmentViewParents();
#endif
    virtual void updateRoleAfterChildrenCreation();

    bool inheritsPresentationalRole() const override;

    NODELETE bool shouldGetTextFromNode(const TextUnderElementMode&) const;

#if ENABLE(APPLE_PAY)
    NODELETE bool isApplePayButton() const;
    ApplePayButtonType applePayButtonType() const;
    String applePayButtonDescription() const;
#endif

    bool canHavePlainText() const;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_ACCESSIBILITY(AccessibilityRenderObject, isAccessibilityRenderObject())
