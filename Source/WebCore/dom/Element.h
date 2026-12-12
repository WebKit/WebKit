/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/Forward.h>
#include <WebCore/AXTextStateChangeIntent.h>
#include <WebCore/ContainerNode.h>
#include <WebCore/EventOptions.h>
#include <WebCore/FocusOptions.h>
#include <WebCore/HitTestRequest.h>
#include <WebCore/QualifiedName.h>
#include <WebCore/RenderPtr.h>
#include <WebCore/ScrollTypes.h>
#include <WebCore/SimulatedClickOptions.h>

#define DUMP_NODE_STATISTICS 0

namespace JSC {
class JSGlobalObject;
class JSValue;
}

namespace WebCore {

class Attr;
class Attribute;
class AttributeIteratorAccessor;
class CSSAnimation;
class CSSTransition;
class CustomElementDefaultARIA;
class CustomElementReactionQueue;
class CustomStateSet;
class DatasetDOMStringMap;
class DOMRect;
class DOMRectList;
class DOMTokenList;
class DeferredPromise;
class Document;
class ElementAnimationRareData;
class ElementData;
class ElementRareData;
class FormAssociatedCustomElement;
class FormListedElement;
class HTMLButtonElement;
class HTMLCanvasElement;
class HTMLDocument;
class HTMLElement;
class IntSize;
class JSCustomElementInterface;
class KeyframeEffectStack;
class KeyboardEvent;
class LayoutUnit;
class LocalFrame;
class Locale;
class PlatformKeyboardEvent;
class PlatformMouseEvent;
class PlatformWheelEvent;
class PopoverData;
class PseudoElement;
class RenderTreePosition;
class Settings;
class ShadowRoot;
class SpaceSplitString;
class StylePropertyMap;
class StylePropertyMapReadOnly;
class Text;
class TrustedHTML;
class TrustedScript;
class TrustedScriptURL;
class UniqueElementData;
class ValidatedFormListedElement;
class ViewTransition;
class JSViewTransitionUpdateCallback;
class WebAnimation;

#if ENABLE(ATTACHMENT_ELEMENT)
class AttachmentAssociatedElement;
#endif

#if ENABLE(SPATIAL_PORTAL)
class SpatialPortalController;
#endif

enum class CSSPropertyID : uint16_t;

enum class AnimationImpact : uint8_t;
enum class EventHandling : uint8_t;
enum class EventProcessing : uint8_t;
enum class FullscreenNavigationUI : uint8_t;
enum class FullscreenKeyboardLock : uint8_t;
enum class IsSyntheticClick : bool { No, Yes };
enum class ParserContentPolicy : uint8_t;
enum class PopoverState : uint8_t { None, Auto, Manual, Hint };
enum class ResolveURLs : uint8_t { No, NoExcludingURLsForPrivacy, Yes, YesExcludingURLsForPrivacy };
enum class SelectionRestorationMode : uint8_t;
enum class ShadowRootDelegatesFocus : bool { No, Yes };
enum class ShadowRootMode : uint8_t;
enum class ShadowRootClonable : bool { No, Yes };
enum class ShadowRootSerializable : bool { No, Yes };
enum class SlotAssignmentMode : bool;
enum class AllowScrollingOverflowHidden : bool { No, Yes };
enum class StyleAppearance : uint8_t;
enum class VisibilityAdjustment : uint8_t;

// https://github.com/whatwg/html/pull/9841
enum class CommandType: uint8_t {
    Invalid,

    Custom,

    TogglePopover,
    HidePopover,
    ShowPopover,

    ShowModal,
    Close,
    RequestClose,
};

struct AriaNotifyOptions;
struct CheckVisibilityOptions;
struct FocusEventData;
struct FullscreenOptions;
struct GetAnimationsOptions;
struct GetHTMLOptions;
struct IntersectionObserverData;
struct KeyframeAnimationOptions;
struct ElementLargestContentfulPaintData;
struct PointerLockOptions;
struct ResizeObserverData;
struct ScrollIntoViewOptions;
struct ScrollToOptions;
struct SecurityPolicyViolationEventInit;
struct ShadowRootInit;
struct StartViewTransitionOptions;

using AnimatableCSSProperty = Variant<CSSPropertyID, AtomString>;
using AnimatableCSSPropertyToTransitionMap = HashMap<AnimatableCSSProperty, Ref<CSSTransition>>;
using AnimationCollection = OrderedHashSet<Ref<WebAnimation>>;
using CSSAnimationCollection = OrderedHashSet<Ref<CSSAnimation>>;
using ElementName = NodeName;
using ExplicitlySetAttrElementsMap = HashMap<QualifiedName, Vector<WeakPtr<Element, WeakPtrImplWithEventTargetData>>>;
using TrustedTypeOrString = Variant<Ref<TrustedHTML>, Ref<TrustedScript>, Ref<TrustedScriptURL>, AtomString>;

// https://drafts.csswg.org/css-contain/#relevant-to-the-user
enum class ContentRelevancy : uint8_t {
    OnScreen = 1 << 0,
    Focused = 1 << 1,
    IsInTopLayer = 1 << 2,
    Selected = 1 << 3,
};

namespace CSSCalc {
struct RandomCachingKey;
}

namespace CSS {
struct SerializationContext;
}

namespace Style {
class ComputedStyle;
class Resolver;
enum class Change : uint8_t;
struct PseudoElementIdentifier;
struct ResolutionContext;
struct ResolvedStyle;
struct UnadjustedStyle;
}

class Element : public ContainerNode {
    WTF_MAKE_TZONE_ALLOCATED(Element);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(Element);
public:
    NODELETE static Ref<Element> create(const QualifiedName&, Document&);
    WEBCORE_EXPORT virtual ~Element();

    WEBCORE_EXPORT bool hasAttribute(const QualifiedName&) const;
    WEBCORE_EXPORT const AtomString& getAttribute(const QualifiedName&) const;
    AtomString getAttributeForBindings(const QualifiedName&, ResolveURLs = ResolveURLs::NoExcludingURLsForPrivacy) const;
    template<typename... QualifiedNames>
    inline const AtomString& getAttribute(const QualifiedName&, const QualifiedNames&...) const;
    WEBCORE_EXPORT void setAttribute(const QualifiedName&, const AtomString& value);
    void setAttributeWithoutOverwriting(const QualifiedName&, const AtomString& value);
    WEBCORE_EXPORT void setAttributeWithoutSynchronization(const QualifiedName&, const AtomString& value);
    void setSynchronizedLazyAttribute(const QualifiedName&, const AtomString& value);
    bool removeAttribute(const QualifiedName&);
    Vector<String> getAttributeNames() const;

    // Typed getters and setters for language bindings.
    NODELETE WEBCORE_EXPORT int integralAttribute(const QualifiedName& attributeName) const;
    WEBCORE_EXPORT unsigned unsignedIntegralAttribute(const QualifiedName& attributeName) const;
    WEBCORE_EXPORT void setBooleanAttribute(const QualifiedName& attributeName, bool);
    WEBCORE_EXPORT void setIntegralAttribute(const QualifiedName& attributeName, int value);
    WEBCORE_EXPORT void setNumericAttribute(const QualifiedName& attributeName, double value);
    WEBCORE_EXPORT void setUnsignedIntegralAttribute(const QualifiedName& attributeName, unsigned value);
    WEBCORE_EXPORT RefPtr<Element> getElementAttributeForBindings(const QualifiedName& attributeName) const;
    WEBCORE_EXPORT void setElementAttribute(const QualifiedName& attributeName, Element* value);
    WEBCORE_EXPORT std::optional<Vector<Ref<Element>>> getElementsArrayAttributeForBindings(const QualifiedName& attributeName) const;
    WEBCORE_EXPORT void setElementsArrayAttribute(const QualifiedName& attributeName, std::optional<Vector<Ref<Element>>>&& value);
    NODELETE static bool isElementReflectionAttribute(const Settings&, const QualifiedName&);
    NODELETE static bool isElementsArrayReflectionAttribute(const QualifiedName&);

    WEBCORE_EXPORT void setUserInfo(JSC::JSGlobalObject&, JSC::JSValue);
    NODELETE WEBCORE_EXPORT String userInfo() const;

    // Call this to get the value of an attribute that is known not to be the style
    // attribute or one of the SVG animatable attributes.
    NODELETE inline bool hasAttributeWithoutSynchronization(const QualifiedName&) const;
    inline const AtomString& attributeWithoutSynchronization(const QualifiedName&) const;
    inline const AtomString& attributeWithDefaultARIA(const QualifiedName&) const;
    inline String attributeTrimmedWithDefaultARIA(const QualifiedName&) const;

    inline bool isDrawable() const;
    bool isInsideDrawableCanvas() const;
    bool isCanvasDrawable() const;
    bool isCanvasDrawableIntoCanvas(const HTMLCanvasElement&) const;

    enum class TopLayerElementType : bool { Other, Popover };
    RefPtr<HTMLElement> topmostPopoverAncestor(TopLayerElementType topLayerType);

    // https://github.com/w3c/aria/pull/2484
    // These ARIA attributes will become enumerated. Currently, they use [ReflectSetter] with custom getters
    // rather than [Reflect, Enumerated] to facilitate testing behind the EnumeratedARIAAttributeReflectionEnabled flag.
    const AtomString& ariaAtomic() const;
    const AtomString& ariaAutoComplete() const;
    const AtomString& ariaBusy() const;
    const AtomString& ariaChecked() const;
    const AtomString& ariaCurrent() const;
    const AtomString& ariaDisabled() const;
    const AtomString& ariaExpanded() const;
    const AtomString& ariaHasPopup() const;
    const AtomString& ariaHidden() const;
    const AtomString& ariaInvalid() const;
    const AtomString& ariaLive() const;
    const AtomString& ariaModal() const;
    const AtomString& ariaMultiLine() const;
    const AtomString& ariaMultiSelectable() const;
    const AtomString& ariaOrientation() const;
    const AtomString& ariaPressed() const;
    const AtomString& ariaReadOnly() const;
    const AtomString& ariaRequired() const;
    const AtomString& ariaSelected() const;
    const AtomString& ariaSort() const;

    WEBCORE_EXPORT void ariaNotify(const String&);
    WEBCORE_EXPORT void ariaNotify(const String&, const AriaNotifyOptions&);

#if DUMP_NODE_STATISTICS
    bool hasNamedNodeMap() const;
#endif

    WEBCORE_EXPORT bool hasAttributes() const;

    // This variant will not update the potentially invalid attributes. To be used when not interested
    // in style attribute or one of the SVG animation attributes.
    bool hasAttributesWithoutUpdate() const;

    WEBCORE_EXPORT bool hasAttribute(const AtomString& qualifiedName) const;
    WEBCORE_EXPORT bool hasAttributeNS(const AtomString& namespaceURI, const AtomString& localName) const;

    WEBCORE_EXPORT const AtomString& getAttribute(const AtomString& qualifiedName) const;
    WEBCORE_EXPORT const AtomString& getAttributeNS(const AtomString& namespaceURI, const AtomString& localName) const;
    AtomString getAttributeForBindings(const AtomString& qualifiedName, ResolveURLs = ResolveURLs::NoExcludingURLsForPrivacy) const;
    inline AtomString getAttributeNSForBindings(const AtomString& namespaceURI, const AtomString& localName, ResolveURLs = ResolveURLs::NoExcludingURLsForPrivacy) const;
    RefPtr<Element> elementForAttributeInternal(const QualifiedName& attributeName) const;
    std::optional<Vector<Ref<Element>>> elementsArrayForAttributeInternal(const QualifiedName& attributeName) const;

    WEBCORE_EXPORT ExceptionOr<void> setAttribute(const AtomString& qualifiedName, const AtomString& value);
    ExceptionOr<void> setAttribute(const AtomString& qualifiedName, const TrustedTypeOrString& value);
    unsigned validateAttributeIndex(unsigned index, const QualifiedName& qname) const;
    WEBCORE_EXPORT ExceptionOr<void> setAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, const AtomString& value);
    ExceptionOr<void> setAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, const TrustedTypeOrString& value);

    ExceptionOr<bool> toggleAttribute(const AtomString& qualifiedName, std::optional<bool> force);

    inline const AtomString& getIdAttribute() const;
    inline void setIdAttribute(const AtomString&);

    inline const AtomString& getNameAttribute() const;

    // Call this to get the value of the id attribute for style resolution purposes.
    // The value will already be lowercased if the document is in compatibility mode,
    // so this function is not suitable for non-style uses.
    inline const AtomString& idForStyleResolution() const;

    // Internal methods that assume the existence of attribute storage, one should use hasAttributes()
    // before calling them.
    NODELETE inline std::span<const Attribute> attributes() const;
    NODELETE inline unsigned attributeCount() const;
    NODELETE inline const Attribute& attributeAt(unsigned index) const;
    NODELETE inline const Attribute* findAttributeByName(const QualifiedName&) const;
    NODELETE inline unsigned findAttributeIndexByName(const QualifiedName&) const;
    NODELETE inline unsigned findAttributeIndexByName(const AtomString&, bool shouldIgnoreAttributeCase) const;

    bool checkVisibility(const CheckVisibilityOptions&);

    WEBCORE_EXPORT void scrollIntoView(Variant<bool, ScrollIntoViewOptions>&&);
    WEBCORE_EXPORT void scrollIntoView(bool alignToTop = true);
    WEBCORE_EXPORT void scrollIntoViewIfNeeded(bool centerIfNeeded = true);
    WEBCORE_EXPORT void scrollIntoViewIfNotVisible(bool centerIfNotVisible = true, AllowScrollingOverflowHidden = AllowScrollingOverflowHidden::Yes);

    void scrollBy(const ScrollToOptions&);
    void scrollBy(double x, double y);
    virtual void scrollTo(const ScrollToOptions&, ScrollClamping = ScrollClamping::Clamped, ScrollSnapPointSelectionMethod = ScrollSnapPointSelectionMethod::Closest, std::optional<FloatSize> originalScrollDelta = std::nullopt);
    void scrollTo(double x, double y);

    WEBCORE_EXPORT int offsetLeftForBindings();
    WEBCORE_EXPORT int offsetLeft();
    WEBCORE_EXPORT int offsetTopForBindings();
    WEBCORE_EXPORT int offsetTop();
    WEBCORE_EXPORT int offsetWidth();
    WEBCORE_EXPORT int offsetHeight();

    bool mayCauseRepaintInsideViewport(const IntRect* visibleRect = nullptr) const;

    // FIXME: Replace uses of offsetParent in the platform with calls
    // to the render layer and merge bindingsOffsetParent and offsetParent.
    WEBCORE_EXPORT RefPtr<Element> offsetParentForBindings();

    inline const Element* rootElement() const;

    Element* offsetParent();
    WEBCORE_EXPORT int clientLeft();
    WEBCORE_EXPORT int clientTop();
    WEBCORE_EXPORT int clientWidth();
    WEBCORE_EXPORT int clientHeight();
    double currentCSSZoom();

    virtual int scrollLeft();
    virtual int scrollTop();
    virtual void setScrollLeft(int);
    virtual void setScrollTop(int);
    virtual int scrollWidth();
    virtual int scrollHeight();

    // This updates layout, and has custom handling for SVG.
    WEBCORE_EXPORT IntRect boundsInRootViewSpace();
    IntRect boundsInMainFrameViewSpace();
    // This does not update layout, and uses absoluteBoundingBoxRect().
    WEBCORE_EXPORT IntRect boundingBoxInRootViewCoordinates() const;
    WEBCORE_EXPORT IntRect boundingBoxInMainFrameViewCoordinates() const;

    WEBCORE_EXPORT std::optional<std::pair<CheckedPtr<RenderElement>, FloatRect>> boundingAbsoluteRectWithoutLayout() const;

    WEBCORE_EXPORT FloatRect boundingClientRect();

    WEBCORE_EXPORT Ref<DOMRectList> getClientRects();
    Ref<DOMRect> getBoundingClientRect();

    // Returns the absolute bounding box translated into screen coordinates.
    WEBCORE_EXPORT IntRect screenRect() const;

    WEBCORE_EXPORT bool removeAttribute(const AtomString& qualifiedName);
    WEBCORE_EXPORT bool removeAttributeNS(const AtomString& namespaceURI, const AtomString& localName);
    void removeAttributeForBindings(const AtomString& qualifiedName) { removeAttribute(qualifiedName); }
    void removeAttributeNSForBindings(const AtomString& namespaceURI, const AtomString& localName) { removeAttributeNS(namespaceURI, localName); }

    Ref<Attr> detachAttribute(unsigned index);

    WEBCORE_EXPORT RefPtr<Attr> getAttributeNode(const AtomString& qualifiedName);
    WEBCORE_EXPORT RefPtr<Attr> getAttributeNodeNS(const AtomString& namespaceURI, const AtomString& localName);
    WEBCORE_EXPORT ExceptionOr<RefPtr<Attr>> setAttributeNode(Attr&);
    WEBCORE_EXPORT ExceptionOr<RefPtr<Attr>> setAttributeNodeNS(Attr&);
    WEBCORE_EXPORT ExceptionOr<Ref<Attr>> removeAttributeNode(Attr&);

    NODELETE RefPtr<Attr> attrIfExists(const QualifiedName&);
    Ref<Attr> ensureAttr(const QualifiedName&);

    NODELETE const Vector<Ref<Attr>>& attrNodeList();

    const QualifiedName& tagQName() const LIFETIME_BOUND { return m_tagName; }
#if ENABLE(JIT)
    static constexpr ptrdiff_t tagQNameMemoryOffset() { return OBJECT_OFFSETOF(Element, m_tagName); }
#endif
    String tagName() const { return nodeName(); }
    bool hasTagName(const QualifiedName& tagName) const { return m_tagName.matches(tagName); }
    bool hasTagName(const HTMLQualifiedName& tagName) const { return ContainerNode::hasTagName(tagName); }
    inline bool hasTagName(const MathMLQualifiedName& tagName) const;
    inline bool hasTagName(const SVGQualifiedName& tagName) const;

    bool hasLocalName(const AtomString& other) const { return m_tagName.localName() == other; }

    NODELETE const AtomString& localName() const LIFETIME_BOUND final { return m_tagName.localName(); }
    NODELETE const AtomString& prefix() const LIFETIME_BOUND final { return m_tagName.prefix(); }
    NODELETE const AtomString& namespaceURI() const LIFETIME_BOUND final { return m_tagName.namespaceURI(); }

    const AtomString& localNameLowercase() const LIFETIME_BOUND { return m_tagName.localNameLowercase(); }

    ElementName elementName() const { return m_tagName.nodeName(); }
    Namespace nodeNamespace() const { return m_tagName.nodeNamespace(); }

    void setPrefixForCustomElementUpgrade(const AtomString&);

    String nodeName() const override;

    Ref<Element> cloneElementWithChildren(Document&, CustomElementRegistry*) const;
    Ref<Element> cloneElementWithoutChildren(Document&, CustomElementRegistry*) const;
    void cloneShadowTreeIfPossible(Element& newHost, ShouldCloneChild = nullptr) const;
    template<typename ShadowRoot> std::optional<ShadowRoot> serializeShadowRoot() const;

    void normalizeAttributes();

    // For exposing to DOM only.
    WEBCORE_EXPORT NamedNodeMap& attributesMap() const;

    enum class AttributeModificationReason : uint8_t { Directly, ByCloning, Parser, ParserFastPath };
    // This function is called whenever an attribute is added, changed or removed.
    // Do not call this function directly. notifyAttributeChanged() should be used instead
    // in order to update state dependent on attribute changes.
    virtual void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason = AttributeModificationReason::Directly);

    // Only called by the parser immediately after element construction.
    void parserSetAttributes(std::span<const Attribute>, AttributeModificationReason = AttributeModificationReason::Parser);

    bool isEventHandlerAttribute(const Attribute&) const;
    NODELETE virtual FormListedElement* asFormListedElement();
    NODELETE virtual ValidatedFormListedElement* asValidatedFormListedElement();
    virtual bool attributeContainsJavaScriptURL(const Attribute&) const;

#if ENABLE(ATTACHMENT_ELEMENT)
    NODELETE virtual AttachmentAssociatedElement* asAttachmentAssociatedElement();
#endif

    // Remove attributes that might introduce scripting from the vector leaving the element unchanged.
    void stripScriptingAttributes(Vector<Attribute>&) const;

    const ElementData* elementData() const LIFETIME_BOUND { return m_elementData.get(); }
    static constexpr ptrdiff_t elementDataMemoryOffset() { return OBJECT_OFFSETOF(Element, m_elementData); }
    inline UniqueElementData& ensureUniqueElementData();

    void synchronizeAllAttributes() const;

    // Clones attributes only.
    void cloneAttributesFromElement(const Element&);

    // Clones all attribute-derived data, including subclass specifics (through copyNonAttributeProperties.)
    void cloneDataFromElement(const Element&);

    virtual void didMoveToNewDocument(Document& oldDocument, Document& newDocument);

    bool hasEquivalentAttributes(const Element& other) const;

    virtual void copyNonAttributePropertiesFromElement(const Element&) { }

    virtual RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&);
    virtual bool rendererIsNeeded(const Style::ComputedStyle&);
    virtual bool isReplaced(const Style::ComputedStyle* = nullptr) const { return false; }

    // Call when state that the renderer depends on changes. RenderTreeUpdater transfers it in the next render tree update.
    void invalidateRendererState();

    inline ShadowRoot* shadowRoot() const;
    RefPtr<ShadowRoot> shadowRootForBindings(JSC::JSGlobalObject&) const;
    RefPtr<ShadowRoot> openOrClosedShadowRoot() const;
    RefPtr<Element> resolveReferenceTarget() const;
    RefPtr<Element> retargetReferenceTargetForBindings(RefPtr<Element>) const;

    bool isInLargestContentfulPaintTextContentSet() const { return hasStateFlag(StateFlag::InLargestContentfulPaintTextContentSet); }
    void setInLargestContentfulPaintTextContentSet() { setStateFlag(StateFlag::InLargestContentfulPaintTextContentSet); }

    enum class CustomElementRegistryKind : bool { Window, Null };

    WEBCORE_EXPORT ExceptionOr<ShadowRoot&> attachShadow(const ShadowRootInit&, std::optional<CustomElementRegistryKind> = std::nullopt);
    ExceptionOr<ShadowRoot&> attachDeclarativeShadow(ShadowRootMode, ShadowRootDelegatesFocus, ShadowRootClonable, ShadowRootSerializable, SlotAssignmentMode, String&& referenceTarget, CustomElementRegistryKind);

    NODELETE WEBCORE_EXPORT ShadowRoot* userAgentShadowRoot() const;
    WEBCORE_EXPORT ShadowRoot& ensureUserAgentShadowRoot();
    WEBCORE_EXPORT ShadowRoot& createUserAgentShadowRoot();

    void setIsDefinedCustomElement(JSCustomElementInterface&);
    void setIsFailedCustomElement();
    void setIsFailedOrPrecustomizedCustomElementWithoutClearingReactionQueue();
    void clearReactionQueueFromFailedCustomElement();
    void setIsCustomElementUpgradeCandidate();
    void enqueueToUpgrade(JSCustomElementInterface&);
    NODELETE CustomElementReactionQueue* reactionQueue() const;
    CustomElementRegistry* customElementRegistry() const;
    bool keepsCustomElementRegistryNull() const { return hasStateFlag(StateFlag::KeepsCustomElementRegistryNull); }
    void setKeepsCustomElementRegistryNull()
    {
        ASSERT(usesNullCustomElementRegistry());
        setStateFlag(StateFlag::KeepsCustomElementRegistryNull);
    }

    CustomElementDefaultARIA& customElementDefaultARIA();
    NODELETE CustomElementDefaultARIA* customElementDefaultARIAIfExists() const;

    inline bool isInActiveChain() const;
    inline bool active() const;
    inline bool hovered() const;
    inline bool focused() const;
    inline bool isBeingDragged() const;
    inline bool hasFocusVisible() const;
    inline bool hasFocusWithin() const;

    virtual void setActive(bool = true, Style::InvalidationScope = Style::InvalidationScope::All);
    virtual void setHovered(bool = true, Style::InvalidationScope = Style::InvalidationScope::All, HitTestRequest = {});
    virtual void setFocus(bool, FocusVisibility = FocusVisibility::Invisible);
    void setBeingDragged(bool);
    void setHasFocusVisible(bool);
    void setHasFocusWithin(bool);
    void setHasTentativeFocus(bool);

    NODELETE std::optional<int> tabIndexSetExplicitly() const;
    bool shouldBeIgnoredInSequentialFocusNavigation() const { return defaultTabIndex() < 0 && !supportsFocus(); }
    bool hasFocusableStyle() const;
    virtual bool supportsFocus() const;
    virtual bool isFocusable() const;
    virtual bool isKeyboardFocusable(const FocusEventData&) const;
    virtual bool isMouseFocusable() const;
    // True for elements that transferred focus to a non-web-content picker upon activation.
    // An example of this is the DateTimeFieldElement (which is what the day / month /
    // year subfields are rendered as in an <input type="date">). Activating these
    // elements opens an external date picker on some platforms (e.g. a NSDatePicker inside
    // a wrapping NSWindow on macOS).
    virtual bool transferredFocusToPicker() const { return false; }
    virtual void didSuppressBlurDueToPickerFocusTransfer() { }

    virtual bool shouldUseInputMethod();

    WEBCORE_EXPORT int tabIndexForBindings() const;
    WEBCORE_EXPORT void setTabIndexForBindings(int);

    // Used by the HTMLElement and SVGElement IDLs.
    WEBCORE_EXPORT const AtomString& nonce() const;
    WEBCORE_EXPORT void setNonce(const AtomString&);
    inline void hideNonce(); // Defined in ElementInlines.h.

    ExceptionOr<void> insertAdjacentHTML(const String& where, const String& html, NodeVector* addedNodes);

    WEBCORE_EXPORT ExceptionOr<Element*> insertAdjacentElement(const String& where, Element& newChild);
    WEBCORE_EXPORT ExceptionOr<void> insertAdjacentHTML(const String& where, Variant<Ref<TrustedHTML>, String>&&);
    WEBCORE_EXPORT ExceptionOr<void> insertAdjacentText(const String& where, String&& text);

    using Node::computedStyle;
    const Style::ComputedStyle* computedStyle(const std::optional<Style::PseudoElementIdentifier>&) override;
    const Style::ComputedStyle* computedStyleForEditability();

    NODELETE bool needsStyleInvalidation() const;

    // Methods for indicating the style is affected by dynamic updates (e.g., children changing, our position changing in our sibling list, etc.)
    bool styleAffectedByEmpty() const { return hasStyleFlag(NodeStyleFlag::StyleAffectedByEmpty); }
    bool descendantsAffectedByPreviousSibling() const { return hasStyleFlag(NodeStyleFlag::DescendantsAffectedByPreviousSibling); }
    bool childrenAffectedByFirstChildRules() const { return hasStyleFlag(NodeStyleFlag::ChildrenAffectedByFirstChildRules); }
    bool childrenAffectedByLastChildRules() const { return hasStyleFlag(NodeStyleFlag::ChildrenAffectedByLastChildRules); }
    bool childrenAffectedByForwardPositionalRules() const { return hasStyleFlag(NodeStyleFlag::ChildrenAffectedByForwardPositionalRules); }
    bool descendantsAffectedByForwardPositionalRules() const { return hasStyleFlag(NodeStyleFlag::DescendantsAffectedByForwardPositionalRules); }
    bool childrenAffectedByBackwardPositionalRules() const { return hasStyleFlag(NodeStyleFlag::ChildrenAffectedByBackwardPositionalRules); }
    bool descendantsAffectedByBackwardPositionalRules() const { return hasStyleFlag(NodeStyleFlag::DescendantsAffectedByBackwardPositionalRules); }
    bool affectsNextSiblingElementStyle() const { return hasStyleFlag(NodeStyleFlag::AffectsNextSiblingElementStyle); }
    bool styleIsAffectedByPreviousSibling() const { return hasStyleFlag(NodeStyleFlag::StyleIsAffectedByPreviousSibling); }
    bool affectedByHasWithBackwardSiblingRelationship() const { return hasStyleFlag(NodeStyleFlag::AffectedByHasWithBackwardSiblingRelationship); }
    bool affectedByHasWithForwardSiblingRelationship() const { return hasStyleFlag(NodeStyleFlag::AffectedByHasWithForwardSiblingRelationship); }
    bool affectedByHasWithAdjacentSiblingRelationship() const { return hasStyleFlag(NodeStyleFlag::AffectedByHasWithAdjacentSiblingRelationship); }
    inline unsigned childIndex() const;

    void setStyleAffectedByEmpty() { setStyleFlag(NodeStyleFlag::StyleAffectedByEmpty); }
    void setDescendantsAffectedByPreviousSibling() { setStyleFlag(NodeStyleFlag::DescendantsAffectedByPreviousSibling); }
    void setChildrenAffectedByFirstChildRules() { setStyleFlag(NodeStyleFlag::ChildrenAffectedByFirstChildRules); }
    void setChildrenAffectedByLastChildRules() { setStyleFlag(NodeStyleFlag::ChildrenAffectedByLastChildRules); }
    void setChildrenAffectedByForwardPositionalRules() { setStyleFlag(NodeStyleFlag::ChildrenAffectedByForwardPositionalRules); }
    void setDescendantsAffectedByForwardPositionalRules() { setStyleFlag(NodeStyleFlag::DescendantsAffectedByForwardPositionalRules); }
    void setChildrenAffectedByBackwardPositionalRules() { setStyleFlag(NodeStyleFlag::ChildrenAffectedByBackwardPositionalRules); }
    void setDescendantsAffectedByBackwardPositionalRules() { setStyleFlag(NodeStyleFlag::DescendantsAffectedByBackwardPositionalRules); }
    void setAffectsNextSiblingElementStyle() { setStyleFlag(NodeStyleFlag::AffectsNextSiblingElementStyle); }
    void setStyleIsAffectedByPreviousSibling() { setStyleFlag(NodeStyleFlag::StyleIsAffectedByPreviousSibling); }
    void setAffectedByHasWithBackwardSiblingRelationship() { setStyleFlag(NodeStyleFlag::AffectedByHasWithBackwardSiblingRelationship); }
    void setAffectedByHasWithForwardSiblingRelationship() { setStyleFlag(NodeStyleFlag::AffectedByHasWithForwardSiblingRelationship); }
    void setAffectedByHasWithAdjacentSiblingRelationship() { setStyleFlag(NodeStyleFlag::AffectedByHasWithAdjacentSiblingRelationship); }
    void setChildIndex(unsigned);

    const AtomString& effectiveLang() const;
    const AtomString& langFromAttribute() const;
    Locale& locale() const;
    bool effectiveLangKnownToMatchDocumentElement() const { return hasStateFlag(StateFlag::EffectiveLangKnownToMatchDocumentElement); }

    void updateEffectiveLangStateAndPropagateToDescendants();

    virtual bool accessKeyAction(bool /*sendToAnyEvent*/) { return false; }

    NODELETE virtual bool isURLAttribute(const Attribute&) const { return false; }
    NODELETE virtual bool attributeContainsURL(const Attribute& attribute) const { return isURLAttribute(attribute); }
    String resolveURLStringIfNeeded(const String& urlString, ResolveURLs = ResolveURLs::YesExcludingURLsForPrivacy, const URL& base = URL()) const;
    virtual String completeURLsInAttributeValue(const URL& base, const Attribute&, ResolveURLs = ResolveURLs::YesExcludingURLsForPrivacy) const;
    virtual Attribute replaceURLsInAttributeValue(const Attribute&, const CSS::SerializationContext&) const;
    NODELETE virtual bool isHTMLContentAttribute(const Attribute&) const { return false; }

    WEBCORE_EXPORT URL getURLAttribute(const QualifiedName&) const;
    inline URL getURLAttributeForBindings(const QualifiedName&) const;
    URL getNonEmptyURLAttribute(const QualifiedName&) const;

    virtual String imageSourceURL() const;
    virtual AtomString target() const { return nullAtom(); }

    static RefPtr<Element> findFocusDelegateForTarget(ContainerNode&, FocusTrigger);
    RefPtr<Element> findFocusDelegate(FocusTrigger = FocusTrigger::Other);
    RefPtr<Element> findAutofocusDelegate(FocusTrigger = FocusTrigger::Other);

    static AXTextStateChangeIntent defaultFocusTextStateChangeIntent() { return AXTextStateChangeIntent(AXTextStateChangeType::SelectionMove, AXTextSelection { AXTextSelectionDirection::Discontiguous, AXTextSelectionGranularity::Unknown, true }); }
    virtual void focus(const FocusOptions& = { });
    virtual void focusForBindings(FocusOptions&&);
    void findTargetAndUpdateFocusAppearance(SelectionRestorationMode, SelectionRevealMode = SelectionRevealMode::Reveal);
    virtual RefPtr<Element> focusAppearanceUpdateTarget();
    virtual void updateFocusAppearance(SelectionRestorationMode, SelectionRevealMode = SelectionRevealMode::Reveal);
    virtual void blur();
    virtual void runFocusingStepsForAutofocus();

    ExceptionOr<void> setHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&&);
    String getHTML(GetHTMLOptions&&) const;

    WEBCORE_EXPORT String innerHTML() const;
    WEBCORE_EXPORT String outerHTML() const;
    WEBCORE_EXPORT ExceptionOr<void> setInnerHTML(Variant<Ref<TrustedHTML>, String>&&);
    WEBCORE_EXPORT ExceptionOr<void> setOuterHTML(Variant<Ref<TrustedHTML>, String>&&);
    WEBCORE_EXPORT String innerText();
    WEBCORE_EXPORT String outerText();

    virtual String title() const;

    NODELETE WEBCORE_EXPORT const AtomString& userAgentPart() const;
    WEBCORE_EXPORT void setUserAgentPart(const AtomString&);

    // Use Document::registerForDocumentActivationCallbacks() to subscribe to these
    virtual void prepareForDocumentSuspension() { }
    virtual void resumeFromDocumentSuspension() { }

    void willBecomeFullscreenElement();
    virtual void ancestorWillEnterFullscreen() { }
    virtual void didBecomeFullscreenElement() { }
    virtual void willStopBeingFullscreenElement() { }
    virtual void didStopBeingFullscreenElement() { }

    bool isFinishedParsingChildren() const { return isParsingChildrenFinished(); }
    // Overriding these functions to make parsing a special case should be avoided if possible
    // as that could lead to elements responding differently to the parser vs. other kinds of DOM mutations.
    void beginParsingChildren() { clearIsParsingChildrenFinished(); }
    virtual void finishParsingChildren();

    // Calls descendantsChanged() on this element and its ancestors, up to the outermost select or datalist element.
    void notifyDescendantsChanged();

    PseudoElement& ensurePseudoElement(PseudoElementType);
    NODELETE WEBCORE_EXPORT PseudoElement* beforePseudoElement() const;
    NODELETE WEBCORE_EXPORT PseudoElement* afterPseudoElement() const;
    RefPtr<PseudoElement> pseudoElementIfExists(Style::PseudoElementIdentifier);
    RefPtr<const PseudoElement> pseudoElementIfExists(Style::PseudoElementIdentifier) const;

    bool childNeedsShadowWalker() const;
    void didShadowTreeAwareChildrenChange();

    virtual bool matchesValidPseudoClass() const;
    virtual bool matchesInvalidPseudoClass() const;
    virtual bool matchesUserValidPseudoClass() const;
    virtual bool matchesUserInvalidPseudoClass() const;
    virtual bool matchesReadWritePseudoClass() const;
    virtual bool matchesIndeterminatePseudoClass() const;
    virtual bool matchesDefaultPseudoClass() const;
    WEBCORE_EXPORT ExceptionOr<bool> matches(const String& selectors);
    WEBCORE_EXPORT ExceptionOr<RefPtr<Element>> closest(const String& selectors);

    WEBCORE_EXPORT DOMTokenList& classList();

    NODELETE SpaceSplitString partNames() const;
    DOMTokenList& part();

    DatasetDOMStringMap& dataset();

#if ENABLE(VIDEO)
    virtual bool isMediaElement() const { return false; }
#endif

    NODELETE virtual bool isFormListedElement() const { return false; }
    NODELETE virtual bool isValidatedFormListedElement() const { return false; }
    NODELETE virtual bool isMaybeFormAssociatedCustomElement() const { return false; }
    NODELETE virtual bool isSpinButtonElement() const { return false; }
    NODELETE virtual bool isTextFormControlElement() const { return false; }
    NODELETE virtual bool isTextField() const { return false; }
    NODELETE virtual bool isTextPlaceholderElement() const { return false; }
    NODELETE virtual bool isOptionalFormControl() const { return false; }
    NODELETE virtual bool isRequiredFormControl() const { return false; }
    NODELETE virtual bool isSliderContainerElement() const { return false; }
    NODELETE virtual bool isSliderThumbElement() const { return false; }
    NODELETE virtual bool isHTMLTablePartElement() const { return false; }

    virtual bool isInRange() const { return false; }
    virtual bool isOutOfRange() const { return false; }

    virtual bool isDevolvableWidget() const { return false; }

    bool canContainRangeEndPoint() const override;

    // Used for disabled form elements; if true, prevents mouse events from being dispatched
    // to event listeners, and prevents DOMActivate events from being sent at all.
    virtual bool isDisabledFormControl() const { return false; }
    NODELETE virtual bool supportsBaseAppearance(StyleAppearance) const { return false; }

    virtual bool childShouldCreateRenderer(const Node&) const;

    NODELETE KeyframeEffectStack* keyframeEffectStack(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    KeyframeEffectStack& ensureKeyframeEffectStack(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;
    NODELETE bool hasKeyframeEffects(const std::optional<Style::PseudoElementIdentifier>&) const;
    NODELETE bool mayHaveKeyframeEffects() const;

    NODELETE const AnimationCollection* animations(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    bool hasCompletedTransitionForProperty(const std::optional<Style::PseudoElementIdentifier>&, const AnimatableCSSProperty&) const;
    bool hasRunningTransitionForProperty(const std::optional<Style::PseudoElementIdentifier>&, const AnimatableCSSProperty&) const;
    NODELETE bool hasRunningTransitions(const std::optional<Style::PseudoElementIdentifier>&) const;
    AnimationCollection& ensureAnimations(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;

    NODELETE const AnimatableCSSPropertyToTransitionMap* completedTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    NODELETE const AnimatableCSSPropertyToTransitionMap* runningTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;

    AnimatableCSSPropertyToTransitionMap& ensureCompletedTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;
    AnimatableCSSPropertyToTransitionMap& ensureRunningTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;
    CSSAnimationCollection& animationsCreatedByMarkup(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;
    void setAnimationsCreatedByMarkup(const std::optional<Style::PseudoElementIdentifier>&, CSSAnimationCollection&&);

    NODELETE const Style::ComputedStyle* lastStyleChangeEventStyle(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    void setLastStyleChangeEventStyle(const std::optional<Style::PseudoElementIdentifier>&, std::unique_ptr<const Style::ComputedStyle>&&);
    NODELETE bool hasPropertiesOverridenAfterAnimation(const std::optional<Style::PseudoElementIdentifier>&) const;
    void setHasPropertiesOverridenAfterAnimation(const std::optional<Style::PseudoElementIdentifier>&, bool);
    NODELETE bool hasDisplayAffectedByAnimations(const std::optional<Style::PseudoElementIdentifier>&) const;
    void setHasDisplayAffectedByAnimations(const std::optional<Style::PseudoElementIdentifier>&, bool);

    void cssAnimationsDidUpdate(const std::optional<Style::PseudoElementIdentifier>&);
    void keyframesRuleDidChange(const std::optional<Style::PseudoElementIdentifier>&);
    NODELETE bool hasPendingKeyframesUpdate(const std::optional<Style::PseudoElementIdentifier>&) const;
    // FIXME: do we need a counter style didChange here? (rdar://103018993).

    bool isLink() const { return hasStateFlag(StateFlag::IsLink); }
    void setIsLink(bool flag);

    bool isInTopLayer() const { return hasEventTargetFlag(EventTargetFlag::IsInTopLayer); }
    void addToTopLayer();
    void removeFromTopLayer();

#if ENABLE(FULLSCREEN_API)
    bool hasFullscreenFlag() const { return hasStateFlag(StateFlag::IsFullscreen); }
    void setFullscreenFlag(bool);
    WEBCORE_EXPORT void webkitRequestFullscreen();
    virtual void requestFullscreen(FullscreenOptions&&, RefPtr<DeferredPromise>&&);
#endif

    // https://drafts.csswg.org/css-view-transitions-2/#additions-to-element-api
    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
#if !defined(__swift__) || __swift__ >= 60400
    using StartViewTransitionCallbackOptions = Variant<RefPtr<JSViewTransitionUpdateCallback>, StartViewTransitionOptions>;
    RefPtr<ViewTransition> startViewTransition(StartViewTransitionCallbackOptions&&);
#endif
    bool hasActiveScopedViewTransition() const;
    NODELETE ViewTransition* activeViewTransition() const;

    NODELETE PopoverData* popoverData() const LIFETIME_BOUND;
    PopoverData& ensurePopoverData() LIFETIME_BOUND;
    void clearPopoverData();
    NODELETE bool isPopoverShowing() const;
    NODELETE PopoverState popoverState() const;

    NODELETE Element* invokedPopover() const;
    void setInvokedPopover(RefPtr<Element>&&);

    virtual bool isValidCommandType(const CommandType) { return false; }
    virtual bool handleCommandInternal(HTMLButtonElement&, const CommandType&) { return false; }

    ExceptionOr<void> setPointerCapture(int32_t);
    ExceptionOr<void> releasePointerCapture(int32_t);
    bool hasPointerCapture(int32_t);

#if ENABLE(POINTER_LOCK)
    void requestPointerLock(PointerLockOptions&&, Ref<DeferredPromise>&&);
#endif

    NODELETE OptionSet<VisibilityAdjustment> visibilityAdjustment() const;
    void setVisibilityAdjustment(OptionSet<VisibilityAdjustment>);
    bool isInVisibilityAdjustmentSubtree() const;

    bool isSpellCheckingEnabled() const;
    bool computedWritingSuggestionsValue() const;
    WEBCORE_EXPORT bool isWritingSuggestionsEnabled() const;

    inline bool hasID() const;
    inline bool hasClass() const;
    NODELETE bool idOrClassMayNeedCaseFoldingUpdate() const;
    inline bool hasName() const;
    inline const SpaceSplitString& classNames() const;
    inline bool hasClassName(const AtomString& className) const;
    inline bool hasClassNamePrefix(StringView prefix) const;

    NODELETE ScrollPosition savedLayerScrollPosition() const;
    void setSavedLayerScrollPosition(const ScrollPosition&);

    enum class EventIsDefaultPrevented : bool { No, Yes };
    enum class EventIsDispatched : bool { No, Yes };
    enum class ShouldDispatchPointerEvent : bool { No, Yes };
    using DispatchMouseEventResult = std::pair<EventIsDispatched, EventIsDefaultPrevented>;
    DispatchMouseEventResult dispatchMouseEvent(const PlatformMouseEvent& platformEvent, const AtomString& eventType, int clickCount = 0, Element* relatedTarget = nullptr, IsSyntheticClick = IsSyntheticClick::No, ShouldDispatchPointerEvent = ShouldDispatchPointerEvent::Yes);
    bool dispatchWheelEvent(const PlatformWheelEvent&, OptionSet<EventHandling>&, EventIsCancelable = EventIsCancelable::Yes);
    bool dispatchKeyEvent(const PlatformKeyboardEvent&);
    bool dispatchSimulatedClick(Event* underlyingEvent, SimulatedClickMouseEventOptions = SendNoEvents, SimulatedClickVisualOptions = ShowPressedLook);

    // FIXME: Consider changing signature to accept Element* because all callers perform copyRef().
    void dispatchFocusInEventIfNeeded(RefPtr<Element>&& oldFocusedElement);
    void dispatchFocusOutEventIfNeeded(RefPtr<Element>&& newFocusedElement);
    virtual void dispatchFocusEvent(RefPtr<Element>&& oldFocusedElement, const FocusOptions&);
    virtual void dispatchBlurEvent(RefPtr<Element>&& newFocusedElement);
    void enqueueFocusedElementDisconnectedEvent();
    void dispatchWebKitImageReadyEventForTesting();

    WEBCORE_EXPORT bool dispatchMouseForceWillBegin();

    void enqueueSecurityPolicyViolationEvent(SecurityPolicyViolationEventInit&&);

    virtual void willRecalcStyle(OptionSet<Style::Change>);
    virtual void didRecalcStyle(OptionSet<Style::Change>);
    virtual void willResetComputedStyle();
    virtual void willAttachRenderers();
    virtual void didAttachRenderers();
    virtual void willDetachRenderers();
    virtual void didDetachRenderers();
    virtual std::optional<Style::UnadjustedStyle> resolveCustomStyle(const Style::ResolutionContext&, const Style::ComputedStyle* shadowHostStyle);

    LayoutRect absoluteEventHandlerBounds(bool& includesFixedPositionElements) override;

    NODELETE const Style::ComputedStyle* existingComputedStyle() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT const Style::ComputedStyle* renderOrDisplayContentsStyle() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT const Style::ComputedStyle* renderOrDisplayContentsStyle(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    // The style RenderTreeUpdater keeps, in the renderer or for display:{contents|none}. Unlike existingComputedStyle(),
    // never a style resolved on demand.
    NODELETE const Style::ComputedStyle* renderOrDisplayContentsOrNoneStyle() const LIFETIME_BOUND;

    void clearBeforePseudoElement();
    void clearAfterPseudoElement();
    void resetComputedStyle();
    NODELETE void resetStyleRelations();
    void resetStyleResolutionFlags();
    void resetChildStyleRelations();
    void resetAllDescendantStyleRelations();
    void resetHasSiblingFlags();
    void clearHoverAndActiveStatusBeforeDetachingRenderer();

    WEBCORE_EXPORT URL absoluteLinkURL() const;

#if ENABLE(TWO_PHASE_CLICKS)
    bool allowsDoubleTapGesture() const override;
#endif

    Style::Resolver& styleResolver();
    Style::UnadjustedStyle resolveStyle(const Style::ResolutionContext&);

    // Invalidates the style of a single element. Style is resolved lazily.
    // Descendant elements are resolved as needed, for example if an inherited property changes.
    // This should be called whenever an element changes in a manner that can affect its style.
    void invalidateStyle();

    // As above but also call RenderElement::setStyle with Style::DifferenceResult::RecompositeLayer flag for
    // the element even when the style doesn't change. This is mostly needed by the animation code.
    WEBCORE_EXPORT void invalidateStyleAndLayerComposition();

    // Invalidate the element and all its descendants. This is used when there is some sort of change
    // in the tree that may affect the style of any of the descendants and we don't know how to optimize
    // the case to limit the scope. This is expensive and should be avoided.
    void invalidateStyleForSubtree();

    // Invalidates renderers for the element and all its descendants causing them to be torn down
    // and rebuild during style resolution. Style is also recomputed. This is used in code dealing with
    // custom (not style based) renderers. This is expensive and should be avoided.
    // Elements newly added to the tree are also in this state.
    void invalidateStyleAndRenderersForSubtree();
    // As above, for an element that moved to a different slot while staying in the tree.
    void invalidateStyleAndRenderersAfterSlotReassignment();
    void invalidateRenderer();

    void invalidateStyleForAnimation();
    void invalidateForQueryContainerChange();
    void invalidateForAnchorRectChange();
    void invalidateForResumingQueryContainerResolution();
    void invalidateForResumingAnchorPositionedElementResolution();

    NODELETE bool needsUpdateQueryContainerDependentStyle() const;
    NODELETE void clearNeedsUpdateQueryContainerDependentStyle();

    bool styleUsesViewportUnits() const { return hasStateFlag(StateFlag::StyleUsesViewportUnits); }
    void setStyleUsesViewportUnits() const { setStateFlag(StateFlag::StyleUsesViewportUnits); }
    bool styleHasExplicitlyInheritedProperties() const { return hasStateFlag(StateFlag::StyleHasExplicitlyInheritedProperties); }
    void setStyleHasExplicitlyInheritedProperties() const { setStateFlag(StateFlag::StyleHasExplicitlyInheritedProperties); }
    bool styleDisallowsFastPathInheritance() const { return hasStateFlag(StateFlag::StyleDisallowsFastPathInheritance); }
    void setStyleDisallowsFastPathInheritance() const { setStateFlag(StateFlag::StyleDisallowsFastPathInheritance); }

    void invalidateEventListenerRegions();

    NODELETE bool hasDisplayContents() const;
    NODELETE bool hasDisplayNone() const;
    bool computedStyleIsDisplayNone();
    void storeDisplayContentsOrNoneStyle(std::unique_ptr<Style::ComputedStyle>);
    void clearDisplayContentsOrNoneStyle();

    using ContainerNode::setAttributeEventListener;
    void setAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& value);

    virtual IntersectionObserverData& ensureIntersectionObserverData() LIFETIME_BOUND;
    NODELETE virtual IntersectionObserverData* intersectionObserverDataIfExists() const LIFETIME_BOUND;

    ResizeObserverData& ensureResizeObserverData() LIFETIME_BOUND;
    NODELETE ResizeObserverData* resizeObserverDataIfExists() const LIFETIME_BOUND;

    ElementLargestContentfulPaintData& ensureLargestContentfulPaintData() LIFETIME_BOUND;
    NODELETE ElementLargestContentfulPaintData* largestContentfulPaintDataIfExists() const LIFETIME_BOUND;

    NODELETE std::optional<LayoutUnit> lastRememberedLogicalWidth() const;
    NODELETE std::optional<LayoutUnit> lastRememberedLogicalHeight() const;
    void setLastRememberedLogicalWidth(LayoutUnit);
    NODELETE void clearLastRememberedLogicalWidth();
    void setLastRememberedLogicalHeight(LayoutUnit);
    NODELETE void clearLastRememberedLogicalHeight();

    NODELETE std::optional<TransformationMatrix> canvasTransform() const;
    void setCanvasTransform(const std::optional<TransformationMatrix>&);

    RefPtr<Element> findAnchorElementForLink(String& outAnchorName);

    ExceptionOr<Ref<WebAnimation>> animate(JSC::JSGlobalObject&, JSC::Strong<JSC::JSObject>&&, Variant<double, KeyframeAnimationOptions>&&);
    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
#if !defined(__swift__) || __swift__ >= 60400
    Vector<Ref<WebAnimation>> getAnimations(std::optional<GetAnimationsOptions>);
#endif

    String description() const override;
    String debugDescription() const override;
    String attributesForDescription() const;

    NODELETE bool hasDuplicateAttribute() const;
    NODELETE void setHasDuplicateAttribute(bool);

    virtual void updateUserAgentShadowTree() { }

    StylePropertyMapReadOnly& computedStyleMap();

    ExplicitlySetAttrElementsMap& explicitlySetAttrElementsMap() LIFETIME_BOUND;
    NODELETE ExplicitlySetAttrElementsMap* explicitlySetAttrElementsMapIfExists() const LIFETIME_BOUND;

    NODELETE bool isRelevantToUser() const;

    NODELETE std::optional<OptionSet<ContentRelevancy>> contentRelevancy() const;
    void setContentRelevancy(OptionSet<ContentRelevancy>);

    NODELETE bool hasCustomState(const AtomString& state) const;
    CustomStateSet& ensureCustomStateSet();

    bool hasValidTextDirectionState() const;
    bool hasAutoTextDirectionState() const;

    void updateEffectiveTextDirection();
    void updateEffectiveTextDirectionIfNeeded();

    NODELETE AtomString viewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>&) const;
    void setViewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>&, const AtomString&);

    double lookupCSSRandomBaseValue(const std::optional<Style::PseudoElementIdentifier>&, const CSSCalc::RandomCachingKey&) const;
    NODELETE bool hasRandomCachingKeyMap() const;

    void addShadowRoot(Ref<ShadowRoot>&&);

    NODELETE bool shouldNotifyTextManipulationControllerIfDisplayed() const;
    NODELETE void clearShouldNotifyTextManipulationControllerIfDisplayed();

#if ENABLE(SPATIAL_PORTAL)
    SpatialPortalController& ensureSpatialPortalController();
    WEBCORE_EXPORT SpatialPortalController* spatialPortalController() const;
    void clearSpatialPortalController();
    WEBCORE_EXPORT bool establishesSpatialPortal() const;
#endif

protected:
    Element(const QualifiedName&, Document&, OptionSet<TypeFlag>);

    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) override;
    void removingSteps(RemovalType, ContainerNode&) override;
    void movingSteps(MovingType, ContainerNode&) override;
    void childrenChanged(const ChildChange&) override;
    virtual void descendantsChanged() { }
    void setIsInSelectOrDataListSubtree() { setStateFlag(StateFlag::IsInSelectOrDataListSubtree); }
    void removeAllEventListeners() override;

    void setTabIndexExplicitly(std::optional<int>);

    void classAttributeChanged(const AtomString& newClassString, AttributeModificationReason);
    void partAttributeChanged(const AtomString& newValue);

    ExceptionOr<void> replaceChildrenWithMarkup(const String&, OptionSet<ParserContentPolicy>);

    static ExceptionOr<void> mergeWithNextTextNode(Text&);

    NODELETE StylePropertyMap* attributeStyleMap();
    void initializeAttributeStyleMap(Ref<StylePropertyMap>&&);

    // For StyledElement. Null when no attribute has been tracked.
    NODELETE Vector<QualifiedName>* dirtyPresentationalHintAttributes() const LIFETIME_BOUND;
    Vector<QualifiedName>& ensureDirtyPresentationalHintAttributes() LIFETIME_BOUND;

    NODELETE FormAssociatedCustomElement& formAssociatedCustomElementUnsafe() const;
    void ensureFormAssociatedCustomElement();

    void disconnectFromIntersectionObservers();
    static AtomString makeTargetBlankIfHasDanglingMarkup(const AtomString& target);

    template<typename Attribute> Vector<Attribute> serializeAttributes() const;

private:
    Element(ClangVTableWorkaroundTag, const QualifiedName&, Document&);

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    friend class ElementVolumetricScene;
    NODELETE bool isVolumetricSceneEstablished() const;
    void setVolumetricSceneEstablished(bool);
#endif

    LocalFrame* documentFrameWithNonNullView() const;
    void hideNonceSlow();

    NODELETE bool isUserActionElementInActiveChain() const;
    NODELETE bool isUserActionElementActive() const;
    NODELETE bool isUserActionElementFocused() const;
    NODELETE bool isUserActionElementHovered() const;
    NODELETE bool isUserActionElementDragged() const;
    NODELETE bool isUserActionElementHasFocusVisible() const;
    NODELETE bool isUserActionElementHasFocusWithin() const;

    bool isNonceable() const;

    virtual void didAddUserAgentShadowRoot(ShadowRoot&) { }

    void didAddAttribute(const QualifiedName&, const AtomString&);
    void willModifyAttribute(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue);
    void didModifyAttribute(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue);
    void didRemoveAttribute(const QualifiedName&, const AtomString& oldValue);

    void synchronizeAttribute(const QualifiedName&) const;
    void synchronizeAttribute(const AtomString& localName) const;

    inline const Attribute* getAttributeInternal(const QualifiedName&) const;
    inline const Attribute* getAttributeInternal(const AtomString& qualifiedName) const;

    void updateName(const AtomString& oldName, const AtomString& newName);
    void updateNameForTreeScope(TreeScope&, const AtomString& oldName, const AtomString& newName);
    void updateNameForDocument(HTMLDocument&, const AtomString& oldName, const AtomString& newName);

    enum class NotifyObservers : bool { No, Yes };
    void updateId(const AtomString& oldId, const AtomString& newId, NotifyObservers = NotifyObservers::Yes);
    void updateIdForTreeScope(TreeScope&, const AtomString& oldId, const AtomString& newId, NotifyObservers = NotifyObservers::Yes);

    enum class HTMLDocumentNamedItemMapsUpdatingCondition : bool { Always, UpdateOnlyIfDiffersFromNameAttribute };
    void updateIdForDocument(HTMLDocument&, const AtomString& oldId, const AtomString& newId, HTMLDocumentNamedItemMapsUpdatingCondition);

    void addToIdAndNameMaps(TreeScope&, HTMLDocument*);
    void removeFromIdAndNameMaps(TreeScope&, HTMLDocument*);

    ExceptionOr<Node*> insertAdjacent(const String& where, Ref<Node>&& newChild);

    NODELETE bool childTypeAllowed(NodeType) const final;

    void notifyAttributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason = AttributeModificationReason::Directly);
    void parserNotifyAttributeAdded(const QualifiedName&, const AtomString& value, AttributeModificationReason = AttributeModificationReason::Directly);
    void notifyAttributeChangedCommon(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason);
    enum class InSynchronizationOfLazyAttribute : bool { No, Yes };
    void setAttributeInternal(unsigned index, const QualifiedName&, const AtomString& value, InSynchronizationOfLazyAttribute);
    void addAttributeInternal(const QualifiedName&, const AtomString& value, InSynchronizationOfLazyAttribute);
    void removeAttributeInternal(unsigned index, InSynchronizationOfLazyAttribute);

    void setSavedLayerScrollPositionSlow(const ScrollPosition&);
    void clearBeforePseudoElementSlow();
    void clearAfterPseudoElementSlow();

    LayoutRect absoluteEventBounds(bool& boundsIncludeAllDescendantElements, bool& includesFixedPositionElements);
    LayoutRect absoluteEventBoundsOfElementAndDescendants(bool& includesFixedPositionElements);

    void disconnectFromIntersectionObserversSlow(IntersectionObserverData&);

    void disconnectFromResizeObservers();
    void disconnectFromResizeObserversSlow();

    // The cloneNode function is private so that non-virtual cloneElementWith/WithoutChildren are used instead.
    Ref<Node> cloneNodeInternal(Document&, CloningOperation, CustomElementRegistry*) const override;
    SerializedNode serializeNode(CloningOperation) const override;
    virtual Ref<Element> cloneElementWithoutAttributesAndChildren(Document&, CustomElementRegistry*) const;

    inline void removeShadowRoot();
    void removeShadowRootSlow(ShadowRoot&);

    enum class ResolveComputedStyleMode : uint8_t { Normal, RenderedOnly, Editability };
    const Style::ComputedStyle* resolveComputedStyle(ResolveComputedStyleMode = ResolveComputedStyleMode::Normal);
    const Style::ComputedStyle& resolvePseudoElementStyle(const Style::PseudoElementIdentifier&);

    NODELETE unsigned rareDataChildIndex() const;

    void createUniqueElementData();

    inline ElementRareData* elementRareData() const LIFETIME_BOUND;
    ElementRareData& ensureElementRareData() LIFETIME_BOUND;

    NODELETE ElementAnimationRareData* animationRareData(const std::optional<Style::PseudoElementIdentifier>&) const LIFETIME_BOUND;
    ElementAnimationRareData& ensureAnimationRareData(const std::optional<Style::PseudoElementIdentifier>&) LIFETIME_BOUND;

    virtual int defaultTabIndex() const;

    void detachAllAttrNodesFromElement();
    void detachAttrNodeFromElementWithValue(Attr*, const AtomString& value);

    // Anyone thinking of using this should call document instead of ownerDocument.
    void ownerDocument() const = delete;

    void attachAttributeNodeIfNeeded(Attr&);

#if ASSERT_ENABLED
    WEBCORE_EXPORT bool fastAttributeLookupAllowed(const QualifiedName&) const;
#endif

    void dirAttributeChanged(const AtomString& newValue);

    NODELETE bool hasEffectiveLangState() const;
    void updateEffectiveLangState();
    void updateEffectiveLangStateFromParent();
    void setEffectiveLangStateOnOldDocumentElement();
    void clearEffectiveLangStateOnNewDocumentElement();

    NODELETE void updateIsInSelectOrDataListSubtree();

    bool hasLangAttr() const { return hasEventTargetFlag(EventTargetFlag::HasLangAttr); }
    void setHasLangAttr(bool has) { setEventTargetFlag(EventTargetFlag::HasLangAttr, has); }

    bool hasXMLLangAttr() const { return hasEventTargetFlag(EventTargetFlag::HasXMLLangAttr); }
    void setHasXMLLangAttr(bool has) { setEventTargetFlag(EventTargetFlag::HasXMLLangAttr, has); }

    void setEffectiveLangKnownToMatchDocumentElement(bool matches) { setStateFlag(StateFlag::EffectiveLangKnownToMatchDocumentElement, matches); }

    bool hasLanguageAttribute() const { return hasLangAttr() || hasXMLLangAttr(); }
    bool hasLangAttrKnownToMatchDocumentElement() const { return hasLanguageAttribute() && effectiveLangKnownToMatchDocumentElement(); }

    bool hasEverHadSmoothScroll() const { return hasStateFlag(StateFlag::EverHadSmoothScroll); }
    void setHasEverHadSmoothScroll(bool value) { return setStateFlag(StateFlag::EverHadSmoothScroll, value); }

    void parentOrShadowHostNode() const = delete; // Call parentNode() instead.

    QualifiedName m_tagName;
    RefPtr<ElementData> m_elementData;
    RefPtr<ShadowRoot> m_shadowRoot;
};

inline bool isInTopLayerOrBackdrop(const Style::ComputedStyle&, const Element*);

WEBCORE_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, ContentRelevancy);

inline ShadowRoot* Node::shadowRoot() const
{
    return is<Element>(*this) ? uncheckedDowncast<Element>(*this).shadowRoot() : nullptr;
}

inline ShadowRoot* Element::shadowRoot() const
{
    return m_shadowRoot.get();
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::Element)
    static bool isType(const WebCore::Node& node) { return node.isElementNode(); }
    static bool isType(const WebCore::EventTarget& target)
    {
        auto* node = dynamicDowncast<WebCore::Node>(target);
        return node && isType(*node);
    }
SPECIALIZE_TYPE_TRAITS_END()

extern template class mpark::variant<WebCore::CSSPropertyID, WTF::AtomString>;
