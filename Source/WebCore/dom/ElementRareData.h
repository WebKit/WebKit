/*
 * Copyright (C) 2008, 2009, 2010, 2014, 2016 Apple Inc. All rights reserved.
 * Copyright (C) 2008 David Smith <catfish.man@gmail.com>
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
 *
 */

#pragma once

#include "AffineTransform.h"
#include "Attr.h"
#include "CSSCalcRandomCachingKeyMap.h"
#include "CSSStyleDeclaration.h"
#include "CustomElementDefaultARIA.h"
#include "CustomElementReactionQueue.h"
#include "CustomStateSet.h"
#include "DOMTokenList.h"
#include "DatasetDOMStringMap.h"
#include "Element.h"
#include "ElementAnimationRareData.h"
#include "ElementInternals.h"
#include "EventTarget.h"
#include "FormAssociatedCustomElement.h"
#include "IntersectionObserver.h"
#include "KeyframeEffectStack.h"
#include "LargestContentfulPaintData.h"
#include "NamedNodeMap.h"
#include "NodeRareData.h"
#include "PopoverData.h"
#include "PseudoElement.h"
#include "PseudoElementIdentifier.h"
#include "RenderElement.h"
#include "ResizeObserver.h"
#include "SpaceSplitString.h"
#include "StylePropertyMap.h"
#include "StylePropertyMapReadOnly.h"
#include "TransformationMatrix.h"
#include "VisibilityAdjustment.h"
#include "JSValueInWrappedObject.h"
#include <wtf/HashMap.h>
#include <wtf/Markable.h>

#if ENABLE(SPATIAL_PORTAL)
#include "SpatialPortalController.h"
#endif

namespace WebCore {

class ElementRareData : public NodeRareData {
public:
    explicit ElementRareData();
    ~ElementRareData();

    // `owner` is the element this rare data belongs to (the GCOwner of its GCMembers, phase3-spec §11).
    void setBeforePseudoElement(const Element& owner, RefPtr<PseudoElement>&&);
    void setAfterPseudoElement(const Element& owner, RefPtr<PseudoElement>&&);

    PseudoElement* beforePseudoElement() const { return m_beforePseudoElement.get(); }
    PseudoElement* afterPseudoElement() const { return m_afterPseudoElement.get(); }

    void resetComputedStyle();

    int unusualTabIndex() const;
    void setUnusualTabIndex(int);

    unsigned childIndex() const { return m_childIndex; }
    void setChildIndex(unsigned index) { m_childIndex = index; }
    static constexpr ptrdiff_t childIndexMemoryOffset() { return OBJECT_OFFSETOF(ElementRareData, m_childIndex); }

    CustomElementReactionQueue* customElementReactionQueue() LIFETIME_BOUND { return m_customElementReactionQueue.get(); }
    void initializeCustomElementReactionQueue(std::unique_ptr<CustomElementReactionQueue>&& queue) { lazyInitialize(m_customElementReactionQueue, WTF::move(queue)); }

    CustomElementDefaultARIA* customElementDefaultARIA() LIFETIME_BOUND { return m_customElementDefaultARIA.get(); }
    void initializeCustomElementDefaultARIA(std::unique_ptr<CustomElementDefaultARIA>&& defaultARIA) { lazyInitialize(m_customElementDefaultARIA, WTF::move(defaultARIA)); }

    FormAssociatedCustomElement* formAssociatedCustomElement() LIFETIME_BOUND { return m_formAssociatedCustomElement.get(); }
    void initializeFormAssociatedCustomElement(const std::unique_ptr<FormAssociatedCustomElement>&& element) { lazyInitialize(m_formAssociatedCustomElement, std::move(element)); }

    NamedNodeMap* attributeMap() const LIFETIME_BOUND { return m_attributeMap.get(); }

    // The element's Attr nodes (Element::hasSyntheticAttrChildNodes()), traced by the element (plan §3.7).
    GCMemberVector<Attr>& attrNodeList() LIFETIME_BOUND { return m_attrNodeList; }
    const GCMemberVector<Attr>& attrNodeList() const LIFETIME_BOUND { return m_attrNodeList; }

    // GC thread, from Element::visitGCMembers (phase3-spec §11). `owner` is the element.
    template<typename Visitor> void visitGCMembers(Visitor& visitor, const Element& owner) const
    {
        m_beforePseudoElement.visit(visitor, owner);
        m_afterPseudoElement.visit(visitor, owner);
        m_attrNodeList.visit(visitor, owner);
        m_classList.visit(visitor, owner);
        m_partList.visit(visitor, owner);
        m_inlineStyleCSSOMWrapper.visit(visitor, owner);
        m_attributeMap.visit(visitor, owner);
        m_dataset.visit(visitor, owner);
        m_elementInternals.visit(visitor, owner);
        // The element traces its animations (ElementAnimationRareData). The map and the collections are
        // mutated under the same lock.
        Locker locker { nodeGCOwner(owner).lock() };
        for (auto& animationRareData : m_animationRareData.values())
            animationRareData->visitAnimationsInGCThread(visitor);
    }

    // [CachedAttribute=OutOfCell] attributeStyleMap: the slot the wrapper had (phase3-spec §3.5).
    JSValueInWrappedObject& cachedAttributeStyleMap() LIFETIME_BOUND { return m_cachedAttributeStyleMap; }
    const JSValueInWrappedObject& cachedAttributeStyleMap() const LIFETIME_BOUND { return m_cachedAttributeStyleMap; }
    void setAttributeMap(const Element& owner, Ref<NamedNodeMap>&& attributeMap) { ASSERT(!m_attributeMap); m_attributeMap.set(owner, WTF::move(attributeMap)); }

    String userInfo() const { return m_userInfo; }
    void setUserInfo(String&& userInfo) { m_userInfo = WTF::move(userInfo); }

    Style::ComputedStyle* computedStyle() const LIFETIME_BOUND { return m_computedStyle.get(); }
    void setComputedStyle(std::unique_ptr<Style::ComputedStyle>&& computedStyle) { m_computedStyle = WTF::move(computedStyle); }

    Style::ComputedStyle* displayContentsOrNoneStyle() const LIFETIME_BOUND { return m_displayContentsOrNoneStyle.get(); }
    void setDisplayContentsOrNoneStyle(std::unique_ptr<Style::ComputedStyle> style) { m_displayContentsOrNoneStyle = WTF::move(style); }

    const AtomString& effectiveLang() const LIFETIME_BOUND { return m_effectiveLang; }
    void setEffectiveLang(const AtomString& lang) { m_effectiveLang = lang; }

    DOMTokenList* classList() const LIFETIME_BOUND { return m_classList.get(); }

    // element.style (StyledElement::cssomStyle()): an InlineCSSStyleProperties, which the element traces.
    CSSStyleDeclaration* inlineStyleCSSOMWrapper() const LIFETIME_BOUND { return m_inlineStyleCSSOMWrapper.get(); }
    void setInlineStyleCSSOMWrapper(const Element& owner, CSSStyleDeclaration& wrapper) { m_inlineStyleCSSOMWrapper.set(owner, wrapper); }
    void setClassList(const Element& owner, Ref<DOMTokenList>&& classList) { ASSERT(!m_classList); m_classList.set(owner, WTF::move(classList)); }

    DatasetDOMStringMap* dataset() const LIFETIME_BOUND { return m_dataset.get(); }
    void setDataset(const Element& owner, Ref<DatasetDOMStringMap>&& dataset) { ASSERT(!m_dataset); m_dataset.set(owner, WTF::move(dataset)); }

    // HTMLElement::attachInternals(): the spec's "attached internals". Only traced: it keeps the internals (and
    // their expandos) alive while the element lives.
    ElementInternals* elementInternals() const LIFETIME_BOUND { return m_elementInternals.get(); }
    void setElementInternals(const Element& owner, Ref<ElementInternals>&& internals) { ASSERT(!m_elementInternals); m_elementInternals.set(owner, WTF::move(internals)); }

    ScrollPosition savedLayerScrollPosition() const { return m_savedLayerScrollPosition; }
    void setSavedLayerScrollPosition(ScrollPosition position) { m_savedLayerScrollPosition = position; }

    bool hasAnimationRareData() const { return !m_animationRareData.isEmpty(); }
    ElementAnimationRareData* animationRareData(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    ElementAnimationRareData& ensureAnimationRareData(const Element& owner, const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;

    AtomString viewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>&) const;
    void setViewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>&, const AtomString&);

    DOMTokenList* partList() const LIFETIME_BOUND { return m_partList.get(); }
    void setPartList(const Element& owner, Ref<DOMTokenList>&& partList) { ASSERT(!m_partList); m_partList.set(owner, WTF::move(partList)); }

    const SpaceSplitString& partNames() const LIFETIME_BOUND { return m_partNames; }
    void setPartNames(SpaceSplitString&& partNames) { m_partNames = WTF::move(partNames); }

    IntersectionObserverData* intersectionObserverData() const LIFETIME_BOUND { return m_intersectionObserverData.get(); }
    void initializeIntersectionObserverData(std::unique_ptr<IntersectionObserverData>&& data) { lazyInitialize(m_intersectionObserverData, WTF::move(data)); }

    ResizeObserverData* resizeObserverData() const LIFETIME_BOUND { return m_resizeObserverData.get(); }
    void initializeResizeObserverData(std::unique_ptr<ResizeObserverData>&& data) { lazyInitialize(m_resizeObserverData, WTF::move(data)); }

    ElementLargestContentfulPaintData* largestContentfulPaintData() const LIFETIME_BOUND { return m_largestContentfulPaintData.get(); }
    void initializeLargestContentfulPaintData(std::unique_ptr<ElementLargestContentfulPaintData>&& data) { lazyInitialize(m_largestContentfulPaintData, WTF::move(data)); }

    std::optional<LayoutUnit> lastRememberedLogicalWidth() const { return m_lastRememberedLogicalWidth; }
    std::optional<LayoutUnit> lastRememberedLogicalHeight() const { return m_lastRememberedLogicalHeight; }
    void setLastRememberedLogicalWidth(LayoutUnit width) { m_lastRememberedLogicalWidth = width; }
    void setLastRememberedLogicalHeight(LayoutUnit height) { m_lastRememberedLogicalHeight = height; }
    void clearLastRememberedLogicalWidth() { m_lastRememberedLogicalWidth.reset(); }
    void clearLastRememberedLogicalHeight() { m_lastRememberedLogicalHeight.reset(); }

    std::optional<TransformationMatrix> canvasTransform() const { return m_canvasTransform; }
    void setCanvasTransform(const std::optional<TransformationMatrix>& canvasTransform) { m_canvasTransform = canvasTransform; }

    const AtomString& nonce() const LIFETIME_BOUND { return m_nonce; }
    void setNonce(const AtomString& value) { m_nonce = value; }

    StylePropertyMap* attributeStyleMap() LIFETIME_BOUND { return m_attributeStyleMap.get(); }
    void initializeAttributeStyleMap(Ref<StylePropertyMap>&& map) { lazyInitialize(m_attributeStyleMap, WTF::move(map)); }

    StylePropertyMapReadOnly* computedStyleMap() LIFETIME_BOUND { return m_computedStyleMap.get(); }
    void initializeComputedStyleMap(Ref<StylePropertyMapReadOnly>&& map) { lazyInitialize(m_computedStyleMap, WTF::move(map)); }

    ExplicitlySetAttrElementsMap& explicitlySetAttrElementsMap() LIFETIME_BOUND { return m_explicitlySetAttrElementsMap; }

    PopoverData* popoverData() const LIFETIME_BOUND { return m_popoverData.get(); }
    void setPopoverData(std::unique_ptr<PopoverData>&& popoverData) { m_popoverData = WTF::move(popoverData); }

    Element* invokedPopover() const { return m_invokedPopover.get(); }
    void setInvokedPopover(RefPtr<Element>&& element) { m_invokedPopover = WTF::move(element); }

    const std::optional<OptionSet<ContentRelevancy>>& contentRelevancy() const LIFETIME_BOUND { return m_contentRelevancy; }
    void setContentRelevancy(OptionSet<ContentRelevancy>& contentRelevancy) { m_contentRelevancy = contentRelevancy; }

    CustomStateSet* customStateSet() LIFETIME_BOUND { return m_customStateSet.get(); }
    void initializeCustomStateSet(Ref<CustomStateSet>&& customStateSet) { lazyInitialize(m_customStateSet, WTF::move(customStateSet)); }

    // The attributes StyledElement can update the presentational hint style for without collecting every attribute.
    Vector<QualifiedName>& dirtyPresentationalHintAttributes() LIFETIME_BOUND { return m_dirtyPresentationalHintAttributes; }

    OptionSet<VisibilityAdjustment> visibilityAdjustment() const { return m_visibilityAdjustment; }
    void setVisibilityAdjustment(OptionSet<VisibilityAdjustment> adjustment) { m_visibilityAdjustment = adjustment; }

#if ENABLE(SPATIAL_PORTAL)
    SpatialPortalController* spatialPortalController() const LIFETIME_BOUND { return m_spatialPortalController.get(); }
    void setSpatialPortalController(std::unique_ptr<SpatialPortalController>&& controller) { m_spatialPortalController = WTF::move(controller); }
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    bool isVolumetricSceneEstablished() const { return m_isVolumetricSceneEstablished; }
    void setVolumetricSceneEstablished(bool established) { m_isVolumetricSceneEstablished = established; }
#endif

    Ref<CSSCalc::RandomCachingKeyMap> ensureRandomCachingKeyMap(const std::optional<Style::PseudoElementIdentifier>&);
    bool hasRandomCachingKeyMap() const;

#if DUMP_NODE_STATISTICS
    OptionSet<UseType> useTypes() const
    {
        auto result = NodeRareData::useTypes();
        if (m_unusualTabIndex)
            result.add(UseType::TabIndex);
        if (!m_savedLayerScrollPosition.isZero())
            result.add(UseType::ScrollingPosition);
        if (m_computedStyle)
            result.add(UseType::ComputedStyle);
        if (m_displayContentsOrNoneStyle)
            result.add(UseType::DisplayContentsOrNoneStyle);
        if (!m_effectiveLang.isEmpty())
            result.add(UseType::EffectiveLang);
        if (m_dataset)
            result.add(UseType::Dataset);
        if (m_classList)
            result.add(UseType::ClassList);
        if (m_customElementReactionQueue)
            result.add(UseType::CustomElementReactionQueue);
        if (m_customElementDefaultARIA)
            result.add(UseType::CustomElementDefaultARIA);
        if (m_formAssociatedCustomElement)
            result.add(UseType::FormAssociatedCustomElement);
        if (m_attributeMap)
            result.add(UseType::AttributeMap);
        if (m_intersectionObserverData)
            result.add(UseType::InteractionObserver);
        if (m_resizeObserverData || m_lastRememberedLogicalWidth || m_lastRememberedLogicalHeight)
            result.add(UseType::ResizeObserver);
        if (!m_animationRareData.isEmpty())
            result.add(UseType::Animations);
        if (m_beforePseudoElement || m_afterPseudoElement)
            result.add(UseType::PseudoElements);
        if (m_attributeStyleMap)
            result.add(UseType::AttributeStyleMap);
        if (m_computedStyleMap)
            result.add(UseType::ComputedStyleMap);
        if (m_partList)
            result.add(UseType::PartList);
        if (!m_partNames.isEmpty())
            result.add(UseType::PartNames);
        if (!m_nonce.isEmpty())
            result.add(UseType::Nonce);
        if (!m_explicitlySetAttrElementsMap.isEmpty())
            result.add(UseType::ExplicitlySetAttrElementsMap);
        if (m_popoverData)
            result.add(UseType::Popover);
        if (m_childIndex)
            result.add(UseType::ChildIndex);
        if (m_customStateSet)
            result.add(UseType::CustomStateSet);
        if (!m_userInfo.isEmpty())
            result.add(UseType::UserInfo);
        if (m_invokedPopover)
            result.add(UseType::InvokedPopover);
        if (!m_dirtyPresentationalHintAttributes.isEmpty())
            result.add(UseType::DirtyPresentationalHintAttributes);
        if (m_canvasTransform)
            result.add(UseType::CanvasTransform);
        return result;
    }
#endif

private:
    unsigned short m_childIndex { 0 }; // Keep on top for better bit packing with NodeRareData.
    int m_unusualTabIndex { 0 }; // Keep on top for better bit packing with NodeRareData.

    std::optional<OptionSet<ContentRelevancy>> m_contentRelevancy;
    OptionSet<VisibilityAdjustment> m_visibilityAdjustment; // Keep next to m_contentRelevancy for better bit packing.
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    bool m_isVolumetricSceneEstablished { false };
#endif
    ScrollPosition m_savedLayerScrollPosition;

    String m_userInfo;

    std::unique_ptr<Style::ComputedStyle> m_computedStyle;
    std::unique_ptr<Style::ComputedStyle> m_displayContentsOrNoneStyle;

    AtomString m_effectiveLang;
    GCMember<DatasetDOMStringMap> m_dataset; // Traced (visitGCMembers).
    GCMember<DOMTokenList> m_classList; // Traced (visitGCMembers).
    const std::unique_ptr<CustomElementReactionQueue> m_customElementReactionQueue;
    const std::unique_ptr<CustomElementDefaultARIA> m_customElementDefaultARIA;
    const std::unique_ptr<FormAssociatedCustomElement> m_formAssociatedCustomElement;
    GCMember<NamedNodeMap> m_attributeMap; // Traced (visitGCMembers).
    GCMember<ElementInternals> m_elementInternals; // Traced (visitGCMembers).

    const std::unique_ptr<IntersectionObserverData> m_intersectionObserverData;
    const std::unique_ptr<ResizeObserverData> m_resizeObserverData;
    const std::unique_ptr<ElementLargestContentfulPaintData> m_largestContentfulPaintData;

    Markable<LayoutUnit> m_lastRememberedLogicalWidth;
    Markable<LayoutUnit> m_lastRememberedLogicalHeight;

    HashMap<std::optional<Style::PseudoElementIdentifier>, std::unique_ptr<ElementAnimationRareData>> m_animationRareData;

    HashMap<std::optional<Style::PseudoElementIdentifier>, AtomString> m_viewTransitionCapturedName;

    // Pseudo-elements are not tree children; this is their only edge.
    GCMember<PseudoElement> m_beforePseudoElement;
    GCMember<PseudoElement> m_afterPseudoElement;

    GCMemberVector<Attr> m_attrNodeList;

    JSValueInWrappedObject m_cachedAttributeStyleMap;

    const RefPtr<StylePropertyMap> m_attributeStyleMap;
    const RefPtr<StylePropertyMapReadOnly> m_computedStyleMap;

    GCMember<DOMTokenList> m_partList; // Traced (visitGCMembers).
    GCMember<CSSStyleDeclaration> m_inlineStyleCSSOMWrapper; // Traced (visitGCMembers).
    SpaceSplitString m_partNames;

    AtomString m_nonce;

    Vector<QualifiedName> m_dirtyPresentationalHintAttributes;

    ExplicitlySetAttrElementsMap m_explicitlySetAttrElementsMap;

    std::unique_ptr<PopoverData> m_popoverData;

    WeakPtr<Element, WeakPtrImplWithEventTargetData> m_invokedPopover;

    const RefPtr<CustomStateSet> m_customStateSet;

#if ENABLE(SPATIAL_PORTAL)
    std::unique_ptr<SpatialPortalController> m_spatialPortalController;
#endif

    HashMap<std::optional<Style::PseudoElementIdentifier>, Ref<CSSCalc::RandomCachingKeyMap>> m_randomCachingKeyMaps;

    Markable<TransformationMatrix> m_canvasTransform; // Keep last: it is 16-byte aligned, so placing it earlier would add padding.
};

inline ElementRareData::ElementRareData()
    : NodeRareData(Type::Element)
{
}

inline ElementRareData::~ElementRareData()
{
}

inline void ElementRareData::setBeforePseudoElement(const Element& owner, RefPtr<PseudoElement>&& pseudoElement)
{
    ASSERT(!m_beforePseudoElement || !pseudoElement);
    m_beforePseudoElement.set(owner, WTF::move(pseudoElement));
}

inline void ElementRareData::setAfterPseudoElement(const Element& owner, RefPtr<PseudoElement>&& pseudoElement)
{
    ASSERT(!m_afterPseudoElement || !pseudoElement);
    m_afterPseudoElement.set(owner, WTF::move(pseudoElement));
}

inline void ElementRareData::resetComputedStyle()
{
    m_computedStyle = nullptr;
}

inline int ElementRareData::unusualTabIndex() const
{
    ASSERT(m_unusualTabIndex); // setUnusualTabIndex must have been called before this.
    return m_unusualTabIndex;
}

inline void ElementRareData::setUnusualTabIndex(int tabIndex)
{
    ASSERT(tabIndex && tabIndex != -1); // Common values of 0 and -1 are stored as TabIndexState in Node.
    m_unusualTabIndex = tabIndex;
}

inline ElementAnimationRareData* ElementRareData::animationRareData(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    return m_animationRareData.get(pseudoElementIdentifier);
}

inline ElementAnimationRareData& ElementRareData::ensureAnimationRareData(const Element& owner, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    if (auto* animationRareData = this->animationRareData(pseudoElementIdentifier))
        return *animationRareData;

    auto animationRareData = makeUnique<ElementAnimationRareData>(owner);
    // The GC thread visits the map (visitGCMembers). The new entry holds no animation yet, so no barrier.
    Locker locker { nodeGCOwner(owner).lock() };
    auto result = m_animationRareData.add(pseudoElementIdentifier, WTF::move(animationRareData));
    ASSERT(result.isNewEntry);
    return *result.iterator->value.get();
}

inline AtomString ElementRareData::viewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    return m_viewTransitionCapturedName.get(pseudoElementIdentifier);
}

inline void ElementRareData::setViewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, const AtomString& captureName)
{
    m_viewTransitionCapturedName.set(pseudoElementIdentifier, captureName);
}

inline Ref<CSSCalc::RandomCachingKeyMap> ElementRareData::ensureRandomCachingKeyMap(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return m_randomCachingKeyMaps.ensure(pseudoElementIdentifier, [] {
        return CSSCalc::RandomCachingKeyMap::create();
    }).iterator->value;
}

inline bool ElementRareData::hasRandomCachingKeyMap() const
{
    return !m_randomCachingKeyMaps.isEmpty();
}

inline ElementRareData* Element::elementRareData() const
{
    ASSERT_WITH_SECURITY_IMPLICATION(hasRareData());
    return downcast<ElementRareData>(rareData());
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ElementRareData)
    static bool isType(const WebCore::NodeRareData& rareData) { return rareData.isElementRareData(); }
SPECIALIZE_TYPE_TRAITS_END()
