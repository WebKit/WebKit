/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010, 2012 Google Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include <WebCore/BoxExtents.h>
#include <WebCore/Color.h>
#include <WebCore/HitTestRequest.h>
#include <WebCore/LayoutElementBox.h>
#include <WebCore/RenderObject.h>
#include <WebCore/RenderPtr.h>
#include <WebCore/StyleComputedStyle.h>
#include <WebCore/StyleDifference.h>
#include <WebCore/VisibleInViewportState.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompactRefPtrTuple.h>
#include <wtf/EnumSet.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Packed.h>

namespace WebCore {

class BlendingKeyframes;
class CachedImage;
class ContainerNode;
class GraphicsLayerAnimation;
class ImageAnimationTimeline;
class ReferencedSVGResources;
class RenderBlock;
class RenderTreeBuilder;
class SVGElement;
class UsedStyle;
struct ImageOrientation;

struct MarginRect {
    LayoutRect marginRect;
    LayoutRect anchorRect;
};

namespace Style {
class ComputedStyle;
class Image;
struct Content;
}

// Values of form controls that the theme draws on a renderer without its own renderer class.
struct RenderElementFormControlValues {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(RenderElementFormControlValues);

    struct Switch {
        bool isVisuallyOn { false };
        bool isHeld { false };
        float visuallyOnProgress { 1 };
        float heldProgress { 1 };

        bool operator==(const Switch&) const = default;
    };
    struct ColorWell {
        Color color;

        bool operator==(const ColorWell&) const = default;
    };
    Variant<Switch, ColorWell> values;
};

class RenderElement : public RenderObject, private Layout::ElementBox {
    WTF_MAKE_TZONE_ALLOCATED(RenderElement);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderElement);
public:
    virtual ~RenderElement();

    // RenderObject functions that the layout box base also has.
    using RenderObject::firstLineUsedStyle;
    using RenderObject::isAnonymous;
    using RenderObject::isDescendantOf;
    using RenderObject::isFloatingOrOutOfFlowPositioned;
    using RenderObject::isImage;
    using RenderObject::isInFlow;
    using RenderObject::isInFlowPositioned;
    using RenderObject::isInlineBox;
    using RenderObject::isOutOfFlowPositioned;
    using RenderObject::isPositioned;
    using RenderObject::isRelativelyPositioned;
    using RenderObject::nextInFlowSibling;
    using RenderObject::nextSibling;
    using RenderObject::parent;
    using RenderObject::previousInFlowSibling;
    using RenderObject::previousSibling;
    using RenderObject::usedStyle;

    // CheckedPtr to the renderer uses the RenderObject counter, CheckedPtr to the layout box the box counter. Deletion checks both.
    using RenderObject::checkedPtrCount;
    using RenderObject::decrementCheckedPtrCount;
    using RenderObject::incrementCheckedPtrCount;
    ALWAYS_INLINE uint32_t checkedPtrCountWithoutThreadCheck() const { return RenderObject::checkedPtrCountWithoutThreadCheck() + Layout::ElementBox::checkedPtrCountWithoutThreadCheck(); }
    void setDidBeginCheckedPtrDeletion()
    {
        RenderObject::setDidBeginCheckedPtrDeletion();
        Layout::ElementBox::setDidBeginCheckedPtrDeletion();
    }

    enum class ConstructBlockLevelRendererFor {
        Inline              = 1 << 0,
        ListItem            = 1 << 1,
        TableOrTablePart    = 1 << 2,
        DeprecatedFlexBox   = 1 << 3
    };
    static RenderPtr<RenderElement> createFor(Element&, UniqueRef<Style::ComputedStyle>&&, OptionSet<ConstructBlockLevelRendererFor> = { });

    RenderObject::StyleImageClient& styleImageClient() const;
    RenderObject::StyleImageClient* existingStyleImageClient() const { return m_styleImageClientAndControlStates.pointer(); }

    // The tag of the element that generated the renderer. ElementName::Unknown for anonymous renderers.
    ElementName elementName() const { return static_cast<ElementName>(m_elementName); }

    bool hasInitializedStyle() const { return m_hasInitializedStyle; }

    const Style::ComputedStyle& style() const LIFETIME_BOUND { return Layout::ElementBox::style(); }
    const Style::ComputedStyle* parentStyle() const LIFETIME_BOUND { return !RenderObject::m_parent ? nullptr : &RenderObject::m_parent->style(); }
    NODELETE const Style::ComputedStyle& firstLineStyle() const LIFETIME_BOUND;

    // FIXME: Style shouldn't be mutated.
    Style::ComputedStyle& mutableStyle() LIFETIME_BOUND { return Layout::ElementBox::mutableStyle(); }

    void initializeStyle();
    // Undoes StyleChangeInvalidation::updateViewRegistrations() right before the renderer is destroyed, see RenderObject::destroy().
    void clearViewRegistrations();

    // Calling with minimalStyleDifference > Style::DifferenceResult::Equal indicates that
    // out-of-band state (e.g. animations) requires that style change processing
    // continue even if the style isn't different from the current style.
    // Returns the previous style.
    UniqueRef<Style::ComputedStyle> setStyle(UniqueRef<Style::ComputedStyle>&&, Style::DifferenceResult minimalStyleDifference = Style::DifferenceResult::Equal);

    // Resolves and caches the style for a lazily-resolved pseudo-element.
    CheckedPtr<const Style::ComputedStyle> lazyPseudoElementStyle(const Style::PseudoElementIdentifier&, const Style::ComputedStyle* parentStyle = nullptr) const;
    std::unique_ptr<Style::ComputedStyle> resolvePseudoElementStyle(const Style::PseudoElementRequest&, const Style::ComputedStyle* parentStyle = nullptr, const Style::ComputedStyle* ownStyle = nullptr) const;

    // This is null for anonymous renderers.
    inline Element* element() const; // Defined in RenderElementInlines.h
    inline Element* nonPseudoElement() const; // Defined in RenderElementInlines.h
    inline Element* generatingElement() const; // Defined in RenderElementInlines.h

    RenderObject* firstChild() const { return m_firstChild.get(); }
    RenderObject* lastChild() const { return m_lastChild.get(); }
    RenderObject* firstInFlowChild() const;
    RenderObject* lastInFlowChild() const;

    // The layout box is part of the renderer.
    ALWAYS_INLINE Layout::ElementBox& layoutBox() LIFETIME_BOUND { return *this; }
    ALWAYS_INLINE const Layout::ElementBox& layoutBox() const LIFETIME_BOUND { return *this; }
    // Every ElementBox except the initial containing block is the base of a RenderElement.
    ALWAYS_INLINE static RenderElement& fromLayoutBox(Layout::ElementBox& box) { SUPPRESS_MEMORY_UNSAFE_CAST return static_cast<RenderElement&>(box); }
    ALWAYS_INLINE static const RenderElement& fromLayoutBox(const Layout::ElementBox& box) { SUPPRESS_MEMORY_UNSAFE_CAST return static_cast<const RenderElement&>(box); }

    // Note that even if these 2 "canContain" functions return true for a particular renderer, it does not necessarily mean the renderer is the containing block (see containingBlockForAbsolute(Fixed)Position).
    inline bool canContainFixedPositionObjects(const Style::ComputedStyle* styleToUse = nullptr) const; // Defined in RenderElementStyleInlines.h.
    inline bool canContainAbsolutelyPositionedObjects(const Style::ComputedStyle* styleToUse = nullptr) const; // Defined in RenderElementStyleInlines.h.
    bool canEstablishContainingBlockWithTransform() const;
    RenderBlock* nearestNonAnonymousContainingBlockIncludingSelf() const;

    // True if this box keeps column-span:all descendants from becoming spanners.
    bool preventsDescendantColumnSpanners(const Style::ComputedStyle&) const;
    // True if a style change toggles whether this box (inside a multi-column flow) traps column-span:all
    // descendants, requiring spanner placeholders in the subtree to be rebuilt. See isValidColumnSpanner().
    bool multiColumnSpannerReevaluationNeededForStyleChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle) const;
    inline bool shouldApplyLayoutContainment() const; // Defined in RenderElementStyleInlines.h
    inline bool shouldApplySizeContainment() const; // Defined in RenderElementStyleInlines.h
    inline bool shouldApplyInlineSizeContainment() const; // Defined in RenderElementStyleInlines.h.
    inline bool shouldApplySizeOrInlineSizeContainment() const; // Defined in RenderElementStyleInlines.h
    inline bool shouldApplyStyleContainment() const; // Defined in RenderElementStyleInlines.h.
    inline bool shouldApplyPaintContainment() const; // Defined in RenderElementStyleInlines.h.
    inline bool shouldApplyAnyContainment() const; // Defined in RenderElementStyleInlines.h.

    bool hasEligibleContainmentForSizeQuery() const;

    CheckedPtr<const Style::ComputedStyle> selectionPseudoStyle() const;

    // Obtains the selection colors that should be used when painting a selection.
    Color selectionBackgroundColor() const;
    Color selectionForegroundColor() const;
    Color selectionEmphasisMarkColor() const;

    CheckedPtr<const Style::ComputedStyle> spellingErrorPseudoStyle() const;
    CheckedPtr<const Style::ComputedStyle> grammarErrorPseudoStyle() const;
    CheckedPtr<const Style::ComputedStyle> targetTextPseudoStyle() const;

    virtual bool isChildAllowed(const RenderObject&, const Style::ComputedStyle&) const { return true; }
    void didAttachChild(RenderObject& child, RenderObject* beforeChild);

    // The following functions are used when the render tree hierarchy changes to make sure layers get
    // properly added and removed. Since containership can be implemented by any subclass, and since a hierarchy
    // can contain a mixture of boxes and other object types, these functions need to be in the base class.
    NODELETE RenderLayer* layerParent() const;
    RenderLayer* layerNextSibling(RenderLayer& parentLayer) const;
    void removeLayers();
    void moveLayers(RenderLayer& newParent);

    // Conservative hint used to skip layer-less subtrees in findNextLayer.
    // True means "this or some descendant may have a RenderLayer". May be a false
    // positive (never cleared once set); never a false negative — set on every
    // createLayer and on every attach of a subtree that already has the bit.
    bool mayHaveLayerInSubtree() const { return m_mayHaveLayerInSubtree; }
    NODELETE void setMayHaveLayerInSubtreeIncludingAncestors();

    // Never cleared, so it may be a false positive - just like the mayHaveLayerInSubtree() logic.
    bool mayHaveNonScalingStrokeInSubtree() const { return m_mayHaveNonScalingStrokeInSubtree; }
    NODELETE void setMayHaveNonScalingStrokeInSubtreeIncludingAncestors();

    void setChildNeedsLayout(MarkingBehavior = MarkingBehavior::ContainingBlockChain);
    void setOutOfFlowChildNeedsStaticPositionLayout();
    NODELETE void clearChildNeedsLayout();
    void setNeedsOutOfFlowMovementLayout(const Style::ComputedStyle* oldStyle);
    void setNeedsLayoutForStyleDifference(Style::Difference, const Style::ComputedStyle* oldStyle);
    void setNeedsLayoutForOverflowChange();
    void setContainingBlockNeedsLayoutForOverflowChange();


    // Recursive function that computes the size and position of this object and all its descendants.
    virtual void layout();

    /* This function performs a layout only if one is needed. */
    void layoutIfNeeded();

    // Repaint only if our old bounds and new bounds are different. The caller may pass in newBounds and newOutlineBox if they are known.
    bool repaintAfterLayoutIfNeeded(SingleThreadWeakPtr<const RenderLayerModelObject>&& repaintContainer, RequiresFullRepaint, const RepaintRects& oldRects, const RepaintRects& newRects);

    void updateReferencedSVGResources();
    void repaintClientsOfEnclosingSVGResourceContainer();
    void repaintOldAndNewPositionsForSVGRenderer() const;

    bool borderImageIsLoadedAndCanBeRendered() const;
    bool isVisibleIgnoringGeometry() const;
    bool mayCauseRepaintInsideViewport(const IntRect* visibleRect = nullptr) const;
    bool isVisibleInDocumentRect(const IntRect& documentRect) const;
    virtual bool isInsideEntirelyHiddenLayer() const;

    // Returns true if this renderer requires a new stacking context.
    static bool createsGroupForStyle(const Style::ComputedStyle&); // Defined in RenderElementStyleInlines.h.
    static bool createsGroupForStyleExcludingClipPathAndMask(const Style::ComputedStyle&); // Defined in RenderElementStyleInlines.h.
    inline bool createsGroup() const; // Defined in RenderElementStyleInlines.h.

    inline bool isTransparent() const; // FIXME: This function is incorrectly named. It's isNotOpaque, sometimes called hasOpacity, not isEntirelyTransparent. Defined in RenderElementStyleInlines.h.
    inline float opacity() const; // Defined in RenderElementStyleInlines.h.

    inline bool visibleToHitTesting(const std::optional<HitTestRequest>& = std::nullopt) const; // Defined in RenderElementStyleInlines.h.

    inline bool hasBackground() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasMask() const; // Defined in RenderElementStyleInlines.h.
    inline bool maskHasNoClipLayer() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasClip() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasClipOrNonVisibleOverflow() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasClipPath() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasHiddenBackface() const; // Defined in RenderElementStyleInlines.h.
    NODELETE bool hasViewTransitionName() const;
    NODELETE bool isViewTransitionRoot() const;
    NODELETE bool requiresRenderingConsolidationForViewTransition() const;
    bool hasOutlineAnnotation() const;
    inline bool hasOutline() const; // Defined in RenderElementStyleInlines.h.
    void updateOutlineAutoAncestor(bool hasOutlineAuto);
    void issueRepaintForOutlineAuto(float outlineSize);
    NODELETE bool hasSelfPaintingLayer() const;

    NODELETE bool checkForRepaintDuringLayout() const;

    // absoluteAnchorRect() is conceptually similar to absoluteBoundingBoxRect(), but is intended for scrolling to an
    // anchor. For inline renderers, this gets the logical top left of the first leaf child and the logical bottom
    // right of the last leaf child, converts them to absolute coordinates, and makes a box out of them.
    LayoutRect absoluteAnchorRect(bool* insideFixed = nullptr) const;

    // absoluteAnchorRectWithScrollMargin() is similar to absoluteAnchorRect, but it also takes into account any
    // CSS scroll-margin that is set in the style of this RenderElement.
    MarginRect absoluteAnchorRectWithScrollMargin(bool* insideFixed = nullptr) const;

    inline bool hasFilter() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasBackdropFilter() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasBlendMode() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasShapeOutside() const; // Defined in RenderElementStyleInlines.h.

    IntBoxExtent computeFilterOutsets() const;

#if HAVE(CORE_MATERIAL)
    inline bool hasAppleVisualEffect() const; // Defined in RenderElementStyleInlines.h.
    inline bool hasAppleVisualEffectRequiringBackdropFilter() const; // Defined in RenderElementStyleInlines.h.
#endif

    void registerForVisibleInViewportCallback();
    void unregisterForVisibleInViewportCallback();

    VisibleInViewportState visibleInViewportState() const { return static_cast<VisibleInViewportState>(m_visibleInViewportState); }
    void setVisibleInViewportState(VisibleInViewportState);
    virtual void visibleInViewportStateChanged();

    bool didContributeToVisuallyNonEmptyPixelCount() const { return m_didContributeToVisuallyNonEmptyPixelCount; }
    void setDidContributeToVisuallyNonEmptyPixelCount() { m_didContributeToVisuallyNonEmptyPixelCount = true; }

    bool scrollAnchoringSuppressionStyleChanged() const { return m_scrollAnchoringSuppressionStyleChanged; }
    void setScrollAnchoringSuppressionStyleChanged(bool b) { m_scrollAnchoringSuppressionStyleChanged = b; }

    // An invisible box of a line-clamp container (css-overflow-4). Its used visibility is hidden.
    bool isForceHiddenByLineClamp() const { return lineClampState() == LineClampState::ForceHidden; }
    void setIsForceHiddenByLineClamp(bool isHidden) { setLineClampState(isHidden ? LineClampState::ForceHidden : LineClampState::None); }
    // A float of a line-clamp container (css-overflow-4), clipped to the container's block-end content edge.
    bool isClippedByLineClamp() const { return lineClampState() == LineClampState::Clipped; }
    void setIsClippedByLineClamp(bool isClipped) { setLineClampState(isClipped ? LineClampState::Clipped : LineClampState::None); }

    bool allowsAnimation() const final;
    Ref<ImageAnimationTimeline> imageAnimationTimeline() const;
    bool repaintForPausedImageAnimationsIfNeeded(const IntRect& visibleRect);
    bool hasPausedImageAnimations() const { return m_hasPausedImageAnimations; }
    void setHasPausedImageAnimations(bool b) { m_hasPausedImageAnimations = b; }

    virtual void forEachStyleImage(NOESCAPE const ScopedLambda<void(Style::Image&)>&);

    void didStartShowingImage(const Style::Image&);

    bool hasCounterNodeMap() const { return m_hasCounterNodeMap; }
    void setHasCounterNodeMap(bool f) { m_hasCounterNodeMap = f; }

    void adjustFontSizesOnBlocks(float size, float visibleWidth);
    WEBCORE_EXPORT void resetTextAutosizing();

    NODELETE WEBCORE_EXPORT ImageOrientation imageOrientation() const;

    virtual std::optional<FloatSize> usedImageSize() const { return std::nullopt; }
    inline std::optional<FloatSize> usedZoomedImageSize() const; // Defined in RenderElementInlines.h

    void removeFromRenderFragmentedFlow();
    virtual void resetEnclosingFragmentedFlowAndChildInfoIncludingDescendants(RenderFragmentedFlow*);

    bool isFirstLetter() const { return m_isFirstLetter; }
    void setIsFirstLetter() { m_isFirstLetter = true; }

    // Element state that the theme draws form controls with.
    enum class ControlState : uint8_t {
        Hovered,
        Pressed,
        Focused,
        Enabled,
        ReadOnly,
        Checked,
        Indeterminate,
        Presenting,
        ListButton,
        ListButtonPressed,
        SpinUp,
        Autofilled,
        HighestEnumValue = Autofilled
    };
    EnumSet<ControlState> controlStates() const { return EnumSet<ControlState>::fromRaw(m_styleImageClientAndControlStates.type()); }
    const RenderElementFormControlValues::Switch* switchValues() const;
    const RenderElementFormControlValues::ColorWell* colorWellValues() const;

    // The control setters return whether the change needs a repaint.
    bool setControlStates(EnumSet<ControlState>);
    bool setSwitchValues(const RenderElementFormControlValues::Switch&);
    bool setColorWellValues(const RenderElementFormControlValues::ColorWell&);

    RenderObject* attachRendererInternal(RenderPtr<RenderObject> child, RenderObject* beforeChild);
    RenderPtr<RenderObject> detachRendererInternal(RenderObject&);

    virtual bool startAnimation(double /* timeOffset */, const GraphicsLayerAnimation&, const BlendingKeyframes&, const IntOutsets& /* filterAnimationOutsets */) { return false; }
    virtual void animationPaused(double /* timeOffset */, const BlendingKeyframes&) { }
    virtual void animationFinished(const BlendingKeyframes&) { }
    virtual void transformRelatedPropertyDidChange() { }

    // https://www.w3.org/TR/css-transforms-1/#transform-box
    inline FloatRect transformReferenceBoxRect(const Style::ComputedStyle&) const; // Defined in RenderElementStyleInlines.h.
    inline FloatRect transformReferenceBoxRect() const; // Defined in RenderElementStyleInlines.h.

    // https://www.w3.org/TR/css-transforms-1/#reference-box
    virtual FloatRect referenceBoxRect(CSSBoxType) const;

    std::unique_ptr<Style::ComputedStyle> animatedStyle();

    SingleThreadWeakPtr<RenderBox> pseudoElementRenderer(PseudoElementType) const;
    void setPseudoElementRenderer(PseudoElementType, RenderBox&);

    ReferencedSVGResources& ensureReferencedSVGResources();
    NODELETE ReferencedSVGResources* referencedSVGResources() const;

    NODELETE Overflow effectiveOverflowX() const;
    NODELETE Overflow effectiveOverflowY() const;
    inline Overflow effectiveOverflowInlineDirection() const;
    inline Overflow effectiveOverflowBlockDirection() const;
    virtual bool overflowChangesMayAffectLayout() const { return false; }

    bool isWritingModeRoot() const { return !parent() || parent()->style().writingMode().computedWritingMode() != style().writingMode().computedWritingMode(); }

    bool isDeprecatedFlexItem() const { return !isInline() && !isFloatingOrOutOfFlowPositioned() && parent() && parent()->isRenderDeprecatedFlexibleBox(); }
    bool isFlexItemIncludingDeprecated() const { return !isInline() && !isFloatingOrOutOfFlowPositioned() && parent() && parent()->isFlexibleBoxIncludingDeprecated(); }

    void establishesTopLayerWillChange();
    void establishesTopLayerDidChange();

    static void markRendererDirtyAfterTopLayerChange(RenderElement* renderer, RenderBoxModelObject* containingBlockBeforeStyleResolution);

    void clearNeedsLayoutForSkippedContent();

    void setRenderBoxHasShapeOutsideInfo(bool b) { m_renderBoxHasShapeOutsideInfo = b; }
    void setHasCachedSVGResource(bool b) { m_hasCachedSVGResource = b; }
    bool renderBoxHasShapeOutsideInfo() const { return m_renderBoxHasShapeOutsideInfo; }
    bool hasCachedSVGResource() const { return m_hasCachedSVGResource; }

    // Dedup flag for LocalFrameViewLayoutContext::m_pendingSVGTransformAttributeUpdates.
    bool isInPendingSVGTransformAttributeUpdates() const { return m_isInPendingSVGTransformAttributeUpdates; }
    void setIsInPendingSVGTransformAttributeUpdates(bool b) { m_isInPendingSVGTransformAttributeUpdates = b; }

    NODELETE bool isAnonymousBlock() const;
    inline bool shouldSkipForPercentageResolution() const;
    inline bool isBlockBox() const;
    inline bool isBlockLevelBox() const;
    inline bool isBlockContainer() const;

    CheckedPtr<RenderBoxModelObject> offsetParent() const;
    // Pushes state onto RenderGeometryMap about how to map coordinates from this renderer to its container, or ancestorToStopAt (whichever is encountered first).
    // Returns the renderer which was mapped to (container or ancestorToStopAt).
    virtual CheckedPtr<const RenderElement> pushMappingToContainer(const RenderLayerModelObject* ancestorToStopAt, RenderGeometryMap&) const;

    inline bool isFixedPositioned() const;
    inline bool isAbsolutelyPositioned() const;

    inline bool isViewTransitionContainer() const;
    inline bool isViewTransitionPseudo() const;

    inline bool hasPotentiallyScrollableOverflow() const;

    NODELETE inline bool isBeforeContent() const;
    NODELETE inline bool isAfterContent() const;
    NODELETE inline bool isBeforeOrAfterContent() const;
    NODELETE static bool isBeforeContent(const RenderElement*);
    NODELETE static bool isAfterContent(const RenderElement*);
    NODELETE static bool isBeforeOrAfterContent(const RenderElement*);

    WritingMode writingMode() const { return style().writingMode(); }

    bool addReferencedSVGResourceIfNeeded(SVGElement&, const AtomString&);

    void scheduleRenderingUpdateForImage(const Style::Image&) override final;

protected:
    RenderElement(Type, Element&, UniqueRef<Style::ComputedStyle>&&, OptionSet<TypeFlag>, TypeSpecificFlags);
    RenderElement(Type, Document&, UniqueRef<Style::ComputedStyle>&&, OptionSet<TypeFlag>, TypeSpecificFlags);

    NODELETE bool layerCreationAllowedForSubtree() const;

    bool repaintBeforeStyleChange(Style::Difference, const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);

    virtual void updateFromStyle() { }

    void dirtyEnclosingLayerSVGChildrenIfNeeded();

    void insertedIntoTree() override;
    void willBeRemovedFromTree() override;
    void willBeDestroyed() override;
    void imageFinishedLoading(const Style::Image&) override;

    void initializeLoadedImage(Style::Image*);
    void setLoadedImage(RefPtr<Style::Image>&, RefPtr<Style::Image>&&);
    void loadedImageWillBeDestroyed(Style::Image*);
    void resetLoadedImageAnimation(Style::Image*);

    void pushOntoGeometryMap(RenderGeometryMap&, const RenderLayerModelObject* repaintContainer, RenderElement* container, bool containerSkipped) const;

    void setRenderBlockHasMarginBeforeQuirk(bool b) { m_renderBlockHasMarginBeforeQuirk = b; }
    void setRenderBlockHasMarginAfterQuirk(bool b) { m_renderBlockHasMarginAfterQuirk = b; }
    void setRenderBlockShouldForceRelayoutChildren(bool b) { m_renderBlockShouldForceRelayoutChildren = b; }
    void setRenderBlockHasRareData(bool b) { m_renderBlockHasRareData = b; }
    bool renderBlockHasMarginBeforeQuirk() const { return m_renderBlockHasMarginBeforeQuirk; }
    bool renderBlockHasMarginAfterQuirk() const { return m_renderBlockHasMarginAfterQuirk; }
    bool renderBlockShouldForceRelayoutChildren() const { return m_renderBlockShouldForceRelayoutChildren; }
    bool renderBlockHasRareData() const { return m_renderBlockHasRareData; }

    void setRenderBlockFlowLineLayoutPath(unsigned u) { m_renderBlockFlowLineLayoutPath = u; }
    unsigned renderBlockFlowLineLayoutPath() const { return m_renderBlockFlowLineLayoutPath; }

    void removeFromRenderFragmentedFlowIncludingDescendants(bool shouldUpdateState);
    void adjustFragmentedFlowStateOnContainingBlockChangeIfNeeded(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);

    bool isVisibleInViewport() const;

    bool shouldApplyLayoutOrPaintContainment(bool) const;

private:
    RenderElement(Type, ContainerNode&, ElementName, UniqueRef<Style::ComputedStyle>&&, OptionSet<TypeFlag>, TypeSpecificFlags);
    void node() const = delete;
    void nonPseudoNode() const = delete;
    void isRenderText() const = delete;
    void isRenderElement() const = delete;

    RenderObject* firstChildSlow() const final { return firstChild(); }
    RenderObject* lastChildSlow() const final { return lastChild(); }

    enum class LineClampState : uint8_t { None, ForceHidden, Clipped };
    LineClampState lineClampState() const { return static_cast<LineClampState>(m_lineClampState); }
    void setLineClampState(LineClampState state) { m_lineClampState = static_cast<unsigned>(state); }

    inline bool mayContainOutOfFlowPositionedObjects(const Style::ComputedStyle* styleToUse = nullptr) const; // Defined in RenderElementStyleInlines.h.

    NODELETE RenderElement* rendererForPseudoStyleAcrossShadowBoundary() const;

    bool shouldRepaintForStyleDifference(Style::Difference) const;

    Style::Difference adjustStyleDifference(Style::Difference) const;

    void imageFrameAvailable(const Style::Image&) override final;
    void imageContentChanged(const Style::Image&) override final;
    void imageAnimationPaused(const Style::Image&) override final;
    bool isShowingImageVisibly() const override final { return isVisibleInViewport(); }
    bool isShowingImageVisiblyInDocument(const Document&) const override final;

    bool getLeadingCorner(FloatPoint& output, bool& insideFixed) const;
    bool getTrailingCorner(FloatPoint& output, bool& insideFixed) const;
    FloatRect strokeBoundingBoxInLocalCoordinates() const;

    void clearSubtreeLayoutRootIfNeeded() const;
    
    void clearReferencedSVGResources();

    CheckedPtr<const Style::ComputedStyle> textSegmentPseudoStyle(PseudoElementType) const;

    template<typename> Color selectionColor() const;

    SingleThreadPackedWeakPtr<RenderObject> m_firstChild;
    SingleThreadPackedWeakPtr<RenderObject> m_lastChild;

    unsigned m_hasInitializedStyle : 1 { false };
    unsigned m_hasPausedImageAnimations : 1 { false };
    unsigned m_hasCounterNodeMap : 1 { false };
    unsigned m_isFirstLetter : 1 { false };
    unsigned m_renderBlockHasMarginBeforeQuirk : 1 { false };
    unsigned m_renderBlockHasMarginAfterQuirk : 1 { false };
    unsigned m_renderBlockShouldForceRelayoutChildren : 1 { false };
    unsigned m_renderBlockHasRareData : 1 { false };
    unsigned m_renderBoxHasShapeOutsideInfo : 1 { false };
    unsigned m_hasCachedSVGResource : 1 { false };
    unsigned m_renderBlockFlowLineLayoutPath : 1 { 0 }; // RenderBlockFlow::UndeterminedPath
    unsigned m_mayHaveLayerInSubtree : 1 { false };
    unsigned m_isRegisteredForVisibleInViewportCallback : 1 { false };
    unsigned m_visibleInViewportState : 2 { static_cast<unsigned>(VisibleInViewportState::Unknown) };
    unsigned m_didContributeToVisuallyNonEmptyPixelCount : 1 { false };
    unsigned m_scrollAnchoringSuppressionStyleChanged : 1 { false };
    unsigned m_isInPendingSVGTransformAttributeUpdates : 1 { false };
    unsigned m_mayHaveNonScalingStrokeInSubtree : 1 { false };
    unsigned m_lineClampState : 2 { static_cast<unsigned>(LineClampState::None) };
    PREFERRED_TYPE(ElementName) unsigned m_elementName : 10 { 0 };

    mutable CompactRefPtrTuple<RenderObject::StyleImageClient, uint16_t> m_styleImageClientAndControlStates;
};

NODELETE WEBCORE_EXPORT float opacity(const RenderElement&);

inline void RenderElement::setChildNeedsLayout(MarkingBehavior markParents)
{
    ASSERT(!isSetNeedsLayoutForbidden());
    if (normalChildNeedsLayout())
        return;
    setNormalChildNeedsLayoutBit(true);
    if (markParents == MarkingBehavior::ContainingBlockChain)
        scheduleLayout(markContainingBlocksForLayout());
}

inline bool RenderElement::canEstablishContainingBlockWithTransform() const
{
    return isRenderBlock() || (isTablePart() && !isRenderTableCol());
}

inline RenderObject* RenderElement::firstInFlowChild() const
{
    if (auto* firstChild = this->firstChild()) {
        if (firstChild->isInFlow())
            return firstChild;
        return firstChild->nextInFlowSibling();
    }
    return nullptr;
}

inline RenderObject* RenderElement::lastInFlowChild() const
{
    if (auto* lastChild = this->lastChild()) {
        if (lastChild->isInFlow())
            return lastChild;
        return lastChild->previousInFlowSibling();
    }
    return nullptr;
}

inline RenderElement* RenderObject::parent() const
{
    return m_parent.get();
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderElement, isRenderElement())

namespace WebCore::Layout {

inline bool isExcludedFromLayoutBoxNavigation(const RenderObject& renderer)
{
    return renderer.isOutsideListMarker();
}

inline RenderElement* ElementBox::rendererForIntegration() const
{
    if (isInitialContainingBlock()) [[unlikely]]
        return nullptr;
    return &RenderElement::fromLayoutBox(const_cast<ElementBox&>(*this));
}

inline const ElementBox& Box::parent() const
{
    SUPPRESS_UNCHECKED_LOCAL auto* parent = RenderObject::fromLayoutBox(*this).parent();
    if (!parent) [[unlikely]]
        return parentForRendererWithoutParent();
    return parent->layoutBox();
}

inline const Box* ElementBox::firstChild() const
{
    if (isInitialContainingBlock()) [[unlikely]]
        return &initialContainingBlockChild();
    for (SUPPRESS_UNCHECKED_LOCAL auto* child = RenderElement::fromLayoutBox(*this).firstChild(); child; child = child->nextSibling()) {
        if (!isExcludedFromLayoutBoxNavigation(*child)) [[likely]]
            return &child->layoutBox();
    }
    return nullptr;
}

inline const Box* ElementBox::lastChild() const
{
    if (isInitialContainingBlock()) [[unlikely]]
        return &initialContainingBlockChild();
    for (SUPPRESS_UNCHECKED_LOCAL auto* child = RenderElement::fromLayoutBox(*this).lastChild(); child; child = child->previousSibling()) {
        if (!isExcludedFromLayoutBoxNavigation(*child)) [[likely]]
            return &child->layoutBox();
    }
    return nullptr;
}

} // namespace WebCore::Layout

// For RenderObject::layoutBox() and fromLayoutBox(), which need both RenderElement and RenderText.
#include <WebCore/RenderText.h>
