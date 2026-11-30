/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Peter Kelly (pmk@post.com)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *           (C) 2007 Eric Seidel (eric@webkit.org)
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

#include "config.h"
#include "Element.h"

#include "AXObjectCache.h"
#include "AriaNotifyOptions.h"
#include "Attr.h"
#include "AttributeChangeInvalidation.h"
#include "CheckVisibilityOptions.h"
#include "ChildChangeInvalidation.h"
#include "ChildListMutationScope.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ClassChangeInvalidation.h"
#include "ComposedTreeAncestorIterator.h"
#include "ComposedTreeIterator.h"
#include "ComputedStylePropertyMapReadOnly.h"
#include "ContainerNodeAlgorithms.h"
#include "ContainerNodeInlines.h"
#include "ContentVisibilityDocumentState.h"
#include "CustomElementReactionQueue.h"
#include "CustomElementRegistry.h"
#include "CustomStateSet.h"
#include "DOMRect.h"
#include "DOMRectList.h"
#include "DOMTokenList.h"
#include "DocumentFullscreen.h"
#include "DocumentInlines.h"
#include "DocumentQuirks.h"
#include "DocumentSettingsValues.h"
#include "DocumentSharedObjectPool.h"
#include "DocumentView.h"
#include "EditingInlines.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementAnimationRareData.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "ElementTextDirection.h"
#include "EventDispatcher.h"
#include "EventHandler.h"
#include "EventNames.h"
#include "FocusController.h"
#include "FocusEvent.h"
#include "FormAssociatedCustomElement.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "FullscreenOptions.h"
#include "GetAnimationsOptions.h"
#include "GetHTMLOptions.h"
#include "HTMLBDIElement.h"
#include "HTMLBodyElement.h"
#include "HTMLCanvasElement.h"
#include "HTMLDataListElement.h"
#include "HTMLDialogElement.h"
#include "HTMLDocument.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLLabelElement.h"
#include "HTMLNameCollection.h"
#include "HTMLObjectElement.h"
#include "HTMLOptGroupElement.h"
#include "HTMLOptionElement.h"
#include "HTMLParserIdioms.h"
#include "HTMLScriptElement.h"
#include "HTMLSelectElement.h"
#include "HTMLTemplateElement.h"
#include "HTMLTextAreaElement.h"
#include "IdChangeInvalidation.h"
#include "IdTargetObserverRegistry.h"
#include "InputType.h"
#include "InspectorInstrumentation.h"
#include "JSCustomElementRegistry.h"
#include "JSDOMPromiseDeferred.h"
#include "JSLazyEventListener.h"
#include "KeyboardEvent.h"
#include "KeyframeAnimationOptions.h"
#include "KeyframeEffect.h"
#include "LargestContentfulPaintData.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "MutationObserverInterestGroup.h"
#include "MutationRecord.h"
#include "NameValidation.h"
#include "NodeName.h"
#include "NodeRenderStyle.h"
#include "PlatformMouseEvent.h"
#include "PlatformWheelEvent.h"
#include "PointerCaptureController.h"
#include "PointerEvent.h"
#include "PointerLockController.h"
#include "PointerLockOptions.h"
#include "PopoverData.h"
#include "PseudoClassChangeInvalidation.h"
#include "RenderAncestorIterator.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFragmentedFlow.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerScrollableArea.h"
#include "RenderListBox.h"
#include "RenderObjectInlines.h"
#include "RenderSVGInline.h"
#include "RenderSVGModelObject.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "RenderTreeUpdater.h"
#include "RenderView.h"
#include "RenderWidgetInlines.h"
#include "ResolvedStyle.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "SVGSVGElement.h"
#include "SVGScriptElement.h"
#include "Sanitizer.h"
#include "ScriptDisallowedScope.h"
#include "ScriptElement.h"
#include "ScrollIntoViewOptions.h"
#include "ScrollLatchingController.h"
#include "ScrollSnapOffsetsInfo.h"
#include "ScrollToOptions.h"
#include "SecurityPolicyViolationEvent.h"
#include "SelectorQuery.h"
#include "SerializedNode.h"
#include "SetHTMLOptions.h"
#include "SetHTMLUnsafeOptions.h"
#include "Settings.h"
#include "ShadowRootInit.h"
#include "SimulatedClick.h"
#include "SlotAssignment.h"
#include "StyleDocumentScope.h"
#include "StyleableInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleInvalidator.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleProperties.h"
#include "StyleResolver.h"
#include "StyleTreeResolver.h"
#include "StyleZoomPrimitivesInlines.h"
#include "TextIterator.h"
#include "TouchAction.h"
#include "TrustedType.h"
#include "UnsafeHTMLParserOptions.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "VisibilityAdjustment.h"
#include "VoidCallback.h"
#include "WebAnimation.h"
#include "WebAnimationTypes.h"
#include "WheelEvent.h"
#include "WritableStream.h"
#include "XLinkNames.h"
#include "XMLNSNames.h"
#include "XMLNames.h"
#include "markup.h"
#include <JavaScriptCore/JSCJSValue.h>
#include <JavaScriptCore/JSONObject.h>
#include <ranges>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(MATHML)
#include "MathMLElement.h"
#endif

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if PLATFORM(IOS_FAMILY)
#import <pal/system/ios/UserInterfaceIdiom.h>
#endif

#if ENABLE(SPATIAL_PORTAL)
#include "SpatialPortalController.h"
#endif

template class mpark::variant<WebCore::CSSPropertyID, WTF::AtomString>;

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Element);

struct SameSizeAsElement : public ContainerNode {
    QualifiedName tagName;
    void* elementData;
    void* shadowRoot;
};

static_assert(sizeof(Element) == sizeof(SameSizeAsElement), "Element should stay small");

using namespace HTMLNames;
using namespace XMLNames;

NODELETE static HashMap<WeakRef<Element, WeakPtrImplWithEventTargetData>, Vector<Ref<Attr>>>& attrNodeListMap()
{
    static NeverDestroyed<HashMap<WeakRef<Element, WeakPtrImplWithEventTargetData>, Vector<Ref<Attr>>>> map;
    return map;
}

NODELETE static Vector<Ref<Attr>>* attrNodeListForElement(Element& element)
{
    if (!element.hasSyntheticAttrChildNodes())
        return nullptr;
    ASSERT(attrNodeListMap().contains(element));
    return &attrNodeListMap().find(element)->value;
}

static Vector<Ref<Attr>>& ensureAttrNodeListForElement(Element& element)
{
    if (element.hasSyntheticAttrChildNodes()) {
        ASSERT(attrNodeListMap().contains(element));
        return attrNodeListMap().find(element)->value;
    }
    ASSERT(!attrNodeListMap().contains(element));
    element.setHasSyntheticAttrChildNodes(true);
    return attrNodeListMap().add(element, Vector<Ref<Attr>>()).iterator->value;
}

static void removeAttrNodeListForElement(Element& element)
{
    ASSERT(element.hasSyntheticAttrChildNodes());
    ASSERT(attrNodeListMap().contains(element));
    attrNodeListMap().remove(element);
    element.setHasSyntheticAttrChildNodes(false);
}

NODELETE static Attr* findAttrNodeInList(Vector<Ref<Attr>>& attrNodeList, const QualifiedName& name)
{
    for (auto& node : attrNodeList) {
        if (node->qualifiedName().matches(name))
            return node.ptr();
    }
    return nullptr;
}

// Insertion steps from https://html.spec.whatwg.org/multipage/interaction.html#the-autofocus-attribute
static bool shouldAutofocus(const Element& element)
{
    Ref document = element.document();
    RefPtr page = document->page();
    if (!page || page->autofocusProcessed())
        return false;

    if (!element.hasAttributeWithoutSynchronization(HTMLNames::autofocusAttr))
        return false;

    if (!element.isInDocumentTree() || !document->hasBrowsingContext())
        return false;

    if (document->isSandboxed(SandboxFlag::AutomaticFeatures)) {
        // FIXME: This message should be moved off the console once a solution to https://bugs.webkit.org/show_bug.cgi?id=103274 exists.
        document->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Blocked autofocusing on a form control because the form's frame is sandboxed and the 'allow-scripts' permission is not set."_s);
        return false;
    }

    // Make sure all navigable ancestors are of the same origin.
    bool allAncestorsAreSameOrigin = [&] {
        RefPtr<Frame> currentFrame = document->frame();
        RefPtr<Document> currentDocument = document.ptr();
        while (currentFrame) {
            if (!currentDocument || !protect(document->topOrigin())->isSameOriginDomain(protect(currentDocument->securityOrigin())))
                return false;

            RefPtr parentFrame = currentFrame->tree().parent();
            if (!parentFrame)
                return currentFrame->isMainFrame();

            // If the parent frame is not local then it is definitely a different origin.
            RefPtr localParent = dynamicDowncast<LocalFrame>(parentFrame.get());
            if (!localParent)
                return false;

            currentFrame = WTF::move(parentFrame);
            currentDocument = localParent->document();
        }
        return true;
    }();

    if (!allAncestorsAreSameOrigin)
        document->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Blocked autofocusing on a form control in a cross-origin subframe."_s);

    return allAncestorsAreSameOrigin;
}

Ref<Element> Element::create(const QualifiedName& tagName, Document& document)
{
    return adoptRef(*new Element(tagName, document, { }));
}

Element::Element(const QualifiedName& tagName, Document& document, OptionSet<TypeFlag> typeFlags)
    : ContainerNode(document, NodeType::Element, typeFlags | TypeFlag::IsElement)
    , m_tagName(tagName)
{
}

Element::Element(ClangVTableWorkaroundTag, const QualifiedName& tagName, Document& document)
    : Element(tagName, document, { })
{
}

Element::~Element()
{
    ASSERT(!beforePseudoElement());
    ASSERT(!afterPseudoElement());

    ASSERT(!is<HTMLImageElement>(*this) || !intersectionObserverDataIfExists());
    disconnectFromIntersectionObservers();

    disconnectFromResizeObservers();

    removeShadowRoot();

    if (hasSyntheticAttrChildNodes())
        detachAllAttrNodesFromElement();
}

inline ElementRareData& Element::ensureElementRareData()
{
    // Node::materializeRareData() always creates ElementRareData for Elements.
    return uncheckedDowncast<ElementRareData>(ensureRareData());
}

Vector<QualifiedName>* Element::dirtyPresentationalHintAttributes() const
{
    return hasRareData() ? &elementRareData()->dirtyPresentationalHintAttributes() : nullptr;
}

Vector<QualifiedName>& Element::ensureDirtyPresentationalHintAttributes()
{
    return ensureElementRareData().dirtyPresentationalHintAttributes();
}

void Element::setTabIndexExplicitly(std::optional<int> tabIndex)
{
    if (!tabIndex) {
        setTabIndexState(TabIndexState::NotSet);
        return;
    }
    setTabIndexState([this, value = tabIndex.value()]() {
        switch (value) {
        case 0:
            return TabIndexState::Zero;
        case -1:
            return TabIndexState::NegativeOne;
        default:
            ensureElementRareData().setUnusualTabIndex(value);
            return TabIndexState::InRareData;
        }
    }());
}

std::optional<int> Element::tabIndexSetExplicitly() const
{
    switch (tabIndexState()) {
    case TabIndexState::NotSet:
        return std::nullopt;
    case TabIndexState::Zero:
        return 0;
    case TabIndexState::NegativeOne:
        return -1;
    case TabIndexState::InRareData:
        ASSERT(hasRareData());
        return elementRareData()->unusualTabIndex();
    }
    ASSERT_NOT_REACHED();
    return std::nullopt;
}

int Element::defaultTabIndex() const
{
    return -1;
}

bool Element::isNonceable() const
{
    // https://www.w3.org/TR/CSP3/#is-element-nonceable
    // '<link' is not in the published algorithm yet. See https://github.com/w3c/webappsec-csp/pull/810
    if (elementRareData()->nonce().isNull())
        return false;

    if (hasDuplicateAttribute())
        return false;

    if (hasAttributes() && isAnyOf<HTMLScriptElement, SVGScriptElement>(*this)) {
        static constexpr auto scriptString = "<script"_s;
        static constexpr auto styleString = "<style"_s;
        static constexpr auto linkString = "<link"_s;

        for (auto& attribute : attributes()) {
            auto name = attribute.localNameLowercase();
            auto value = attribute.value();
            if (name.contains(scriptString)
                || name.contains(styleString)
                || name.contains(linkString)
                || value.containsIgnoringASCIICase(scriptString)
                || value.containsIgnoringASCIICase(styleString)
                || value.containsIgnoringASCIICase(linkString))
                return false;
        }
    }

    return true;
}

const AtomString& Element::nonce() const
{
    if (hasRareData() && isNonceable())
        return elementRareData()->nonce();

    return emptyAtom();
}

void Element::setNonce(const AtomString& newValue)
{
    if (newValue == emptyAtom() && !hasRareData())
        return;

    ensureElementRareData().setNonce(newValue);
}

void Element::hideNonceSlow()
{
    // https://html.spec.whatwg.org/multipage/urls-and-fetching.html#nonce-attributes
    ASSERT(isConnected());
    ASSERT(hasAttributeWithoutSynchronization(nonceAttr));

    if (!document().contentSecurityPolicy()->isHeaderDelivered())
        return;

    // Retain previous IDL nonce.
    AtomString currentNonce = nonce();
    setAttribute(nonceAttr, emptyAtom());
    setNonce(currentNonce);
}

bool Element::supportsFocus() const
{
    return !!tabIndexSetExplicitly();
}

int Element::tabIndexForBindings() const
{
    return valueOrCompute(tabIndexSetExplicitly(), [&] { return defaultTabIndex(); });
}

void Element::setTabIndexForBindings(int value)
{
    setIntegralAttribute(tabindexAttr, value);
}

bool Element::isKeyboardFocusable(const FocusEventData&) const
{
    if (!isFocusable() || shouldBeIgnoredInSequentialFocusNavigation() || tabIndexSetExplicitly().value_or(0) < 0)
        return false;
    if (auto* root = shadowRoot()) {
        if (root->delegatesFocus())
            return false;
    }
    return true;
}

bool Element::isMouseFocusable() const
{
    return isFocusable();
}

bool Element::shouldUseInputMethod()
{
    return computeEditability(UserSelectAllTreatment::NotEditable, ShouldUpdateStyle::Update) != Editability::ReadOnly;
}

NODELETE static bool isForceEvent(const PlatformMouseEvent& platformEvent)
{
    return platformEvent.type() == PlatformEvent::Type::MouseForceChanged || platformEvent.type() == PlatformEvent::Type::MouseForceDown || platformEvent.type() == PlatformEvent::Type::MouseForceUp;
}

static bool isCompatibilityMouseEvent(const MouseEvent& mouseEvent)
{
    // https://www.w3.org/TR/pointerevents/#compatibility-mapping-with-mouse-events
    const auto& type = mouseEvent.type();
    auto& eventNames = WebCore::eventNames();
    return !isAnyClick(mouseEvent) && type != eventNames.mouseoverEvent && type != eventNames.mouseoutEvent && type != eventNames.mouseenterEvent && type != eventNames.mouseleaveEvent;
}

enum class ShouldIgnoreMouseEvent : bool { No, Yes };
static ShouldIgnoreMouseEvent dispatchPointerEventIfNeeded(Element& element, const MouseEvent& mouseEvent, const PlatformMouseEvent& platformEvent, bool& didNotSwallowEvent)
{
    if (RefPtr page = element.document().page()) {
        auto& pointerCaptureController = page->pointerCaptureController();
#if ENABLE(TOUCH_EVENTS)
        if (platformEvent.pointerId() != mousePointerID && !isAnyClick(mouseEvent) && pointerCaptureController.preventsCompatibilityMouseEventsForIdentifier(platformEvent.pointerId()))
            return ShouldIgnoreMouseEvent::Yes;
#else
        UNUSED_PARAM(platformEvent);
#endif

#if PLATFORM(MAC)
        // A tracked pointer's events are dispatched as its press happens, so the mouse events synthesized for
        // the same press must not derive them a second time.
        if (!isAnyClick(mouseEvent) && mouseEvent.type() != eventNames().contextmenuEvent && pointerCaptureController.mouseEventBelongsToTrackedPointer(platformEvent)) {
            if (isCompatibilityMouseEvent(mouseEvent) && pointerCaptureController.preventsCompatibilityMouseEventsForIdentifier(platformEvent.pointerId()))
                return ShouldIgnoreMouseEvent::Yes;
            return ShouldIgnoreMouseEvent::No;
        }
#endif

        // FIXME: <https://webkit.org/b/314881> This early-return is using synthetic click type
        // and input source to approximate "pointer events for this interaction have already been
        // dispatched upstream by other compat paths."
        // That state should live in PointerCaptureController, not be inferred from event tags.
        // Migrating there would make this short circuit unnecessary.
        bool isSyntheticTouchEvent = [&] {
            // Except on the macOS touch screen, where a tap's pointer events come from its synthetic click.
            if (platformEvent.syntheticClickType() != SyntheticClickType::NoTap && platformEvent.inputSource() != MouseEventInputSource::Touch)
                return true;
#if ENABLE(TOUCH_EVENTS) && !ENABLE(IOS_TOUCH_EVENTS)
            if (element.document().settings().isTouchEventEmulationEnabled())
                return true;
#endif
#if PLATFORM(GTK)
            if (platformEvent.isTouchEvent())
                return true;
#endif
            return false;
        }();
        if (isSyntheticTouchEvent && !isAnyClick(mouseEvent) && mouseEvent.type() != eventNames().contextmenuEvent) {
#if ENABLE(TOUCH_EVENTS) && !ENABLE(IOS_TOUCH_EVENTS)
            if (isCompatibilityMouseEvent(mouseEvent) && pointerCaptureController.preventsCompatibilityMouseEventsForPrimaryTouch())
                return ShouldIgnoreMouseEvent::Yes;
#endif
            return ShouldIgnoreMouseEvent::No;
        }

        if (RefPtr pointerEvent = pointerCaptureController.pointerEventForMouseEvent(mouseEvent, platformEvent.pointerId(), platformEvent.pointerType())) {
            pointerCaptureController.dispatchEvent(*pointerEvent, &element);
            if (isCompatibilityMouseEvent(mouseEvent) && pointerCaptureController.preventsCompatibilityMouseEventsForIdentifier(pointerEvent->pointerId()))
                return ShouldIgnoreMouseEvent::Yes;

            if (pointerEvent->defaultPrevented() || pointerEvent->defaultHandled()) {
                didNotSwallowEvent = false;
                if (pointerEvent->type() == eventNames().pointerdownEvent)
                    return ShouldIgnoreMouseEvent::Yes;
            }
        }
    }

    return ShouldIgnoreMouseEvent::No;
}

Element::DispatchMouseEventResult Element::dispatchMouseEvent(const PlatformMouseEvent& platformEvent, const AtomString& eventType, int detail, Element* relatedTarget, IsSyntheticClick isSyntheticClick, ShouldDispatchPointerEvent shouldDispatchPointerEvent)
{
    auto eventIsDefaultPrevented = Element::EventIsDefaultPrevented::No;
    if (isForceEvent(platformEvent) && !document().hasListenerTypeForEventType(platformEvent.type()))
        return { Element::EventIsDispatched::No, eventIsDefaultPrevented };

    auto childMouseEvents = WTF::map(platformEvent.coalescedEvents(), [&](auto&& childPlatformEvent) {
        return MouseEvent::create(eventType, document().windowProxy(), childPlatformEvent, { }, { }, detail, relatedTarget);
    });

    auto predictedEvents = WTF::map(platformEvent.predictedEvents(), [&](auto&& childPlatformEvent) {
        return MouseEvent::create(eventType, document().windowProxy(), childPlatformEvent, { }, { }, detail, relatedTarget);
    });

    Ref mouseEvent = MouseEvent::create(eventType, document().windowProxy(), platformEvent, childMouseEvents, predictedEvents, detail, relatedTarget);

    if (mouseEvent->type().isEmpty())
        return { Element::EventIsDispatched::Yes, eventIsDefaultPrevented }; // Shouldn't happen.

    Ref protectedThis { *this };
    bool didNotSwallowEvent = true;

    if (shouldDispatchPointerEvent == ShouldDispatchPointerEvent::Yes
        && dispatchPointerEventIfNeeded(*this, mouseEvent, platformEvent, didNotSwallowEvent) == ShouldIgnoreMouseEvent::Yes)
        return { Element::EventIsDispatched::No, eventIsDefaultPrevented };

    auto isParentProcessAFullWebBrowser = false;
#if PLATFORM(IOS_FAMILY)
    if (RefPtr frame = document().frame())
        isParentProcessAFullWebBrowser = frame->loader().client().isParentProcessAFullWebBrowser();
#elif PLATFORM(MAC)
    isParentProcessAFullWebBrowser = WTF::MacApplication::isSafari();
#endif
    if (Quirks::StorageAccessResult::ShouldCancelEvent == document().quirks().triggerOptionalStorageAccessQuirk(*this, platformEvent, eventType, detail, relatedTarget, isParentProcessAFullWebBrowser, isSyntheticClick))
        return { Element::EventIsDispatched::No, eventIsDefaultPrevented };

    bool shouldNotDispatchMouseEvent = isAnyClick(mouseEvent) || mouseEvent->type() == eventNames().contextmenuEvent;
    if (!shouldNotDispatchMouseEvent) {
        ASSERT(!mouseEvent->target() || mouseEvent->target() != relatedTarget);
        dispatchEvent(mouseEvent);
        if (mouseEvent->defaultPrevented())
            eventIsDefaultPrevented = Element::EventIsDefaultPrevented::Yes;
        if (mouseEvent->defaultPrevented() || mouseEvent->defaultHandled())
            didNotSwallowEvent = false;
    }

    // The document should not receive dblclick for non-primary buttons.
    if (mouseEvent->type() == eventNames().clickEvent && mouseEvent->detail() == 2) {
        // Special case: If it's a double click event, we also send the dblclick event. This is not part
        // of the DOM specs, but is used for compatibility with the ondblclick="" attribute. This is treated
        // as a separate event in other DOM-compliant browsers like Firefox, and so we do the same.
        // FIXME: Is it okay that mouseEvent may have been mutated by scripts via initMouseEvent in dispatchEvent above?
        Ref doubleClickEvent = MouseEvent::create(eventNames().dblclickEvent,
            mouseEvent->bubbles() ? Event::CanBubble::Yes : Event::CanBubble::No,
            mouseEvent->cancelable() ? Event::IsCancelable::Yes : Event::IsCancelable::No,
            Event::IsComposed::Yes,
            MonotonicTime::now(),
            mouseEvent->view(), mouseEvent->detail(),
            mouseEvent->screenX(), mouseEvent->screenY(), mouseEvent->clientX(), mouseEvent->clientY(),
            mouseEvent->modifierKeys(), mouseEvent->button(), mouseEvent->buttons(), mouseEvent->syntheticClickType(), relatedTarget);

        if (mouseEvent->defaultHandled())
            doubleClickEvent->setDefaultHandled();

        dispatchEvent(doubleClickEvent);
        if (doubleClickEvent->defaultHandled() || doubleClickEvent->defaultPrevented())
            return { Element::EventIsDispatched::No, eventIsDefaultPrevented };
    }
    return { didNotSwallowEvent ? Element::EventIsDispatched::Yes : Element::EventIsDispatched::No, eventIsDefaultPrevented };
}

bool Element::dispatchWheelEvent(const PlatformWheelEvent& platformEvent, OptionSet<EventHandling>& processing, Event::IsCancelable isCancelable)
{
    Ref event = WheelEvent::create(platformEvent, document().windowProxy(), isCancelable);

    // Events with no deltas are important because they convey platform information about scroll gestures
    // and momentum beginning or ending. However, those events should not be sent to the DOM since some
    // websites will break. They need to be dispatched because dispatching them will call into the default
    // event handler, and our platform code will correctly handle the phase changes. Calling stopPropagation()
    // will prevent the event from being sent to the DOM, but will still call the default event handler.
    // FIXME: Move this logic into WheelEvent::create.
    if (platformEvent.delta().isZero())
        event->stopPropagation();
    else
        processing.add(EventHandling::DispatchedToDOM);

    dispatchEvent(event);
    
    LOG_WITH_STREAM(Scrolling, stream << "Element " << *this << " dispatchWheelEvent: (cancelable " << event->cancelable() << ") defaultPrevented " << event->defaultPrevented() << " defaultHandled " << event->defaultHandled());
    
    if (event->defaultPrevented())
        processing.add(EventHandling::DefaultPrevented);

    if (event->defaultHandled())
        processing.add(EventHandling::DefaultHandled);

    return !event->defaultPrevented() && !event->defaultHandled();
}

bool Element::dispatchKeyEvent(const PlatformKeyboardEvent& platformEvent)
{
    Ref event = KeyboardEvent::create(platformEvent, document().windowProxy());

    if (RefPtr frame = document().frame()) {
        if (frame->eventHandler().accessibilityPreventsEventPropagation(event))
            event->stopPropagation();
    }

    dispatchEvent(event);
    return !event->defaultPrevented() && !event->defaultHandled();
}

bool Element::dispatchSimulatedClick(Event* underlyingEvent, SimulatedClickMouseEventOptions eventOptions, SimulatedClickVisualOptions visualOptions)
{
    auto simulatedClickSource = [&] {
        if (!underlyingEvent)
            return SimulatedClickSource::UserAgent;

        return underlyingEvent->isTrusted() ? SimulatedClickSource::UserAgent : SimulatedClickSource::Bindings;
    }();

    return simulateClick(*this, underlyingEvent, eventOptions, visualOptions, simulatedClickSource);
}

Ref<Node> Element::cloneNodeInternal(Document& document, CloningOperation type, CustomElementRegistry* fallbackRegistry) const
{
    switch (type) {
    case CloningOperation::SelfWithShadowTree: {
        Ref clone = cloneElementWithoutChildren(document, fallbackRegistry);
        ScriptDisallowedScope::EventAllowedScope eventAllowedScope { clone };
        cloneShadowTreeIfPossible(clone);
        return clone;
    }
    case CloningOperation::SelfWithTemplateContent:
        return cloneElementWithoutChildren(document, fallbackRegistry);
    case CloningOperation::Everything:
        break;
    }
    return cloneElementWithChildren(document, fallbackRegistry);
}

template<typename ShadowRoot>
std::optional<ShadowRoot> Element::serializeShadowRoot() const
{
    RefPtr oldShadowRoot = this->shadowRoot();
    if (!oldShadowRoot || !oldShadowRoot->isClonable())
        return std::nullopt;
    auto shadowRoot = std::get<ShadowRoot>(oldShadowRoot->serializeNode(Node::CloningOperation::SelfWithTemplateContent).data);
    shadowRoot.children = oldShadowRoot->serializeChildNodes();
    return shadowRoot;
}
template std::optional<SerializedNode::ShadowRoot> Element::serializeShadowRoot() const;

template<typename Attribute>
Vector<Attribute> Element::serializeAttributes() const
{
    return this->elementData() ? WTF::map(this->attributes(), [] (const auto& attribute) {
        return Attribute { { attribute.name() }, attribute.value() };
    }) : Vector<Attribute>();
}
template Vector<SerializedNode::Element::Attribute> Element::serializeAttributes() const;

SerializedNode Element::serializeNode(CloningOperation type) const
{
    Vector<SerializedNode> children;
    std::optional<SerializedNode::ShadowRoot> shadowRoot;
    switch (type) {
    case CloningOperation::SelfWithShadowTree:
        shadowRoot = serializeShadowRoot<SerializedNode::ShadowRoot>();
        break;
    case CloningOperation::SelfWithTemplateContent:
        break;
    case CloningOperation::Everything:
        shadowRoot = serializeShadowRoot<SerializedNode::ShadowRoot>();
        children = serializeChildNodes();
        break;
    }

    return { SerializedNode::Element {
        { WTF::move(children) },
        { tagQName() },
        serializeAttributes<SerializedNode::Element::Attribute>(),
        WTF::move(shadowRoot)
    } };
}

void Element::cloneShadowTreeIfPossible(Element& newHost, ShouldCloneChild shouldCloneChild) const
{
    RefPtr oldShadowRoot = this->shadowRoot();
    if (!oldShadowRoot || !oldShadowRoot->isClonable())
        return;

    Ref clonedShadowRoot = [&] {
        Ref clone = oldShadowRoot->cloneNodeInternal(protect(newHost.document()), Node::CloningOperation::SelfWithTemplateContent, nullptr);
        return downcast<ShadowRoot>(WTF::move(clone));
    }();
    newHost.addShadowRoot(clonedShadowRoot.copyRef());
    if (shouldCloneChild)
        oldShadowRoot->cloneChildNodes(protect(newHost.document()), nullptr, clonedShadowRoot, shouldCloneChild);
    else
        oldShadowRoot->cloneChildNodes(protect(newHost.document()), nullptr, clonedShadowRoot);
}

Ref<Element> Element::cloneElementWithChildren(Document& document, CustomElementRegistry* fallbackRegistry) const
{
    Ref clone = cloneElementWithoutChildren(document, fallbackRegistry);
    ScriptDisallowedScope::EventAllowedScope eventAllowedScope { clone };
    cloneShadowTreeIfPossible(clone);
    cloneChildNodes(document, fallbackRegistry, clone);
    return clone;
}

Ref<Element> Element::cloneElementWithoutChildren(Document& document, CustomElementRegistry* fallbackRegistry) const
{
    RefPtr registry = CustomElementRegistry::registryForElement(*this);
    if (!registry && !keepsCustomElementRegistryNull())
        registry = fallbackRegistry;
    if (registry && !registry->isScoped() && registry != document.customElementRegistry())
        registry = document.effectiveGlobalCustomElementRegistry();

    Ref clone = cloneElementWithoutAttributesAndChildren(document, registry.get());

    // This will catch HTML elements in the wrong namespace that are not correctly copied.
    // This is a sanity check as HTML overloads some of the DOM methods.
    ASSERT(isHTMLElement() == clone->isHTMLElement());

    clone->cloneDataFromElement(*this);

    if (keepsCustomElementRegistryNull()) [[unlikely]] {
        clone->setUsesNullCustomElementRegistry();
        clone->setKeepsCustomElementRegistryNull();
    } else if (!registry && document.customElementRegistry())
        clone->setUsesNullCustomElementRegistry();

    return clone;
}

Ref<Element> Element::cloneElementWithoutAttributesAndChildren(Document& document, CustomElementRegistry* registry) const
{
    return document.createElement(tagQName(), false, registry);
}

Ref<Attr> Element::detachAttribute(unsigned index)
{
    ASSERT(elementData());

    const Attribute& attribute = elementData()->attributeAt(index);

    RefPtr attrNode = attrIfExists(attribute.name());
    if (attrNode)
        detachAttrNodeFromElementWithValue(attrNode.get(), attribute.value());
    else
        attrNode = Attr::create(protect(document()), attribute.name(), attribute.value());

    removeAttributeInternal(index, InSynchronizationOfLazyAttribute::No);
    return attrNode.releaseNonNull();
}

bool Element::removeAttribute(const QualifiedName& name)
{
    if (!elementData())
        return false;

    unsigned index = elementData()->findAttributeIndexByName(name);
    if (index == ElementData::attributeNotFound)
        return false;

    removeAttributeInternal(index, InSynchronizationOfLazyAttribute::No);
    return true;
}

void Element::setBooleanAttribute(const QualifiedName& name, bool value)
{
    if (value)
        setAttributeWithoutSynchronization(name, emptyAtom());
    else
        removeAttribute(name);
}

NamedNodeMap& Element::attributesMap() const
{
    ElementRareData& rareData = const_cast<Element*>(this)->ensureElementRareData();
    if (NamedNodeMap* attributeMap = rareData.attributeMap())
        return *attributeMap;

    rareData.setAttributeMap(makeUniqueWithoutRefCountedCheck<NamedNodeMap>(const_cast<Element&>(*this)));
    return *rareData.attributeMap();
}

bool Element::hasAttribute(const QualifiedName& name) const
{
    if (!elementData())
        return false;
    synchronizeAttribute(name);
    return elementData()->findAttributeByName(name);
}

void Element::synchronizeAllAttributes() const
{
    if (!elementData())
        return;
    // FIXME: Use downcast<> if affordable. Relies on only StyledElement marking the style attribute as dirty.
    if (elementData()->styleAttributeIsDirty())
        uncheckedDowncast<StyledElement>(*this).synchronizeStyleAttributeInternal();

    if (auto* svgElement = dynamicDowncast<SVGElement>(*this)) {
        const_cast<SVGElement&>(*svgElement).synchronizeAllAttributes();
    }
}

ALWAYS_INLINE void Element::synchronizeAttribute(const QualifiedName& name) const
{
    if (!elementData())
        return;
    if (name == styleAttr && elementData()->styleAttributeIsDirty()) [[unlikely]] {
        // FIXME: Use downcast<> if affordable. Relies on only StyledElement marking the style attribute as dirty.
        uncheckedDowncast<StyledElement>(*this).synchronizeStyleAttributeInternal();
        return;
    }

    if (!elementData()->animatedSVGAttributesAreDirty())
        return;

    if (auto* svgElement = dynamicDowncast<SVGElement>(*this)) {
        const_cast<SVGElement&>(*svgElement).synchronizeAttribute(name);
    }
}

static ALWAYS_INLINE bool isStyleAttribute(const Element& element, const AtomString& attributeLocalName)
{
    if (shouldIgnoreAttributeCase(element))
        return equalLettersIgnoringASCIICase(attributeLocalName, "style"_s);
    return attributeLocalName == styleAttr->localName();
}

ALWAYS_INLINE void Element::synchronizeAttribute(const AtomString& localName) const
{
    // This version of synchronizeAttribute() is streamlined for the case where you don't have a full QualifiedName,
    // e.g when called from DOM API.
    if (!elementData())
        return;
    if (elementData()->styleAttributeIsDirty() && isStyleAttribute(*this, localName)) {
        // FIXME: Use downcast<> if affordable. Relies on only StyledElement marking the style attribute as dirty.
        uncheckedDowncast<StyledElement>(*this).synchronizeStyleAttributeInternal();
        return;
    }

    if (!elementData()->animatedSVGAttributesAreDirty())
        return;

    if (auto* svgElement = dynamicDowncast<SVGElement>(*this)) {
        const_cast<SVGElement&>(*svgElement).synchronizeAttribute(QualifiedName(nullAtom(), localName, nullAtom()));
    }
}

const AtomString& Element::getAttribute(const QualifiedName& name) const
{
    if (auto* attribute = getAttributeInternal(name))
        return attribute->value();
    return nullAtom();
}

AtomString Element::getAttributeForBindings(const QualifiedName& name, ResolveURLs resolveURLs) const
{
    auto* attribute = getAttributeInternal(name);
    if (!attribute)
        return nullAtom();

    if (!attributeContainsURL(*attribute))
        return attribute->value();

    switch (resolveURLs) {
    case ResolveURLs::Yes:
    case ResolveURLs::YesExcludingURLsForPrivacy:
    case ResolveURLs::NoExcludingURLsForPrivacy:
        return AtomString(completeURLsInAttributeValue(URL(), *attribute, resolveURLs));

    case ResolveURLs::No:
        break;
    }

    return attribute->value();
}

Vector<String> Element::getAttributeNames() const
{
    if (!hasAttributes())
        return { };

    auto attributes = this->attributes();
    return WTF::map(attributes, [](auto& attribute) {
        return attribute.name().toString();
    });
}

bool Element::hasFocusableStyle() const
{
    auto isFocusableStyle = [](const Style::ComputedStyle* style) {
        return style && style->display().doesGenerateBox()
            && style->visibility() == Visibility::Visible && !style->effectiveInert()
            && (style->usedContentVisibility() != ContentVisibility::Hidden || style->contentVisibility() != ContentVisibility::Visible);
    };

    if (renderStyle())
        return isFocusableStyle(renderStyle());

    // Compute style in yet unstyled subtree without resolving full style.
    CheckedPtr style = const_cast<Element&>(*this).resolveComputedStyle(ResolveComputedStyleMode::RenderedOnly);
    return isFocusableStyle(style.get());
}

// https://w3c.github.io/svgwg/svg2-draft/render.html#TermNeverRenderedElement
// https://drafts.csswg.org/filter-effects-1/#FilterElement
static bool isNeverRenderedSVGElement(const Element& element)
{
    switch (element.elementName()) {
    case ElementNames::SVG::clipPath:
    case ElementNames::SVG::defs:
    case ElementNames::SVG::desc:
    case ElementNames::SVG::filter:
    case ElementNames::SVG::linearGradient:
    case ElementNames::SVG::marker:
    case ElementNames::SVG::mask:
    case ElementNames::SVG::metadata:
    case ElementNames::SVG::pattern:
    case ElementNames::SVG::radialGradient:
    case ElementNames::SVG::script:
    case ElementNames::SVG::style:
    case ElementNames::SVG::symbol:
    case ElementNames::SVG::title:
        return true;
    default:
        return false;
    }
}

bool Element::isFocusable() const
{
    if (!isConnected() || !supportsFocus())
        return false;

    if (!renderer()) {
        // Elements in canvas fallback content are not rendered, but they are allowed to be
        // focusable as long as their canvas is displayed and visible.
        RefPtr canvas = ancestorsOfType<HTMLCanvasElement>(*this).first();
        if (canvas && !canvas->hasFocusableStyle())
            return false;
    }

    // https://w3c.github.io/svgwg/svg2-draft/render.html#Rendered-vs-NonRendered
    if (is<SVGElement>(*this)) {
        for (auto* ancestor = parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
            if (isNeverRenderedSVGElement(*ancestor))
                return false;
        }
    }

    // Children of a display: none <g> keep renderers, inside a hidden container.
    for (auto* ancestor = renderer(); ancestor; ancestor = ancestor->parent()) {
        if (ancestor->isRenderSVGHiddenContainer() || ancestor->isLegacyRenderSVGHiddenContainer())
            return false;
    }

    return hasFocusableStyle();
}

bool Element::isInsideDrawableCanvas() const
{
    RefPtr canvasElement = ancestorsOfType<HTMLCanvasElement>(*this).first();
    if (!canvasElement)
        return false;

    return canvasElement->hasDrawableContent();
}

bool Element::isCanvasDrawable() const
{
    return isDrawable() && isInsideDrawableCanvas();
}

bool Element::isUserActionElementInActiveChain() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().isInActiveChain(*this);
}

bool Element::isUserActionElementActive() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().isActive(*this);
}

bool Element::isUserActionElementFocused() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().isFocused(*this);
}

bool Element::isUserActionElementHovered() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().isHovered(*this);
}

bool Element::isUserActionElementDragged() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().isBeingDragged(*this);
}

bool Element::isUserActionElementHasFocusVisible() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().hasFocusVisible(*this);
}

FormListedElement* Element::asFormListedElement()
{
    return nullptr;
}

ValidatedFormListedElement* Element::asValidatedFormListedElement()
{
    return nullptr;
}

#if ENABLE(ATTACHMENT_ELEMENT)
AttachmentAssociatedElement* Element::asAttachmentAssociatedElement()
{
    return nullptr;
}
#endif

bool Element::isUserActionElementHasFocusWithin() const
{
    ASSERT(isUserActionElement());
    return document().userActionElements().hasFocusWithin(*this);
}

void Element::setActive(bool value, Style::InvalidationScope invalidationScope)
{
    if (value == active())
        return;
    {
        Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Active, value, invalidationScope);
        document().userActionElements().setActive(*this, value);
    }

    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    if (!isDisabledFormControl() && renderer->style().hasUsedAppearance())
        renderer->repaint();
}

static bool shouldAlwaysHaveFocusVisibleWhenFocused(const Element& element)
{
    return element.isTextField() || element.isContentEditable() || is<HTMLSelectElement>(element);
}

void Element::setFocus(bool value, FocusVisibility visibility)
{
    if (value == focused())
        return;
    
    Style::PseudoClassChangeInvalidation focusStyleInvalidation(*this, { { CSSSelector::PseudoClass::Focus, value }, { CSSSelector::PseudoClass::FocusVisible, value } });
    document().userActionElements().setFocused(*this, value);

    // Shadow host with a slot that contain focused element is not considered focused.
    for (RefPtr root = containingShadowRoot(); root; root = root->host()->containingShadowRoot()) {
        root->setContainsFocusedElement(value);
        protect(root->host())->invalidateStyle();
    }

    for (Ref element : composedTreeLineage(*this)) {
        element->setHasFocusWithin(value);
        if (element->isInTopLayer())
            break;
    }

    setHasFocusVisible(value && (visibility == FocusVisibility::Visible || (visibility == FocusVisibility::Invisible && shouldAlwaysHaveFocusVisibleWhenFocused(*this))));
}

void Element::setHasFocusVisible(bool value)
{
    Ref document = this->document();

#if ASSERT_ENABLED
    ASSERT(!value || focused());
#endif

    if (hasFocusVisible() == value)
        return;

    document->userActionElements().setHasFocusVisible(*this, value);
}

void Element::setHasFocusWithin(bool value)
{
    if (hasFocusWithin() == value)
        return;
    {
        Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::FocusWithin, value);
        document().userActionElements().setHasFocusWithin(*this, value);
    }
}

void Element::setHasTentativeFocus(bool value)
{
    // Tentative focus is used when trying to set the focus on a new element.
    if (isInTopLayer())
        return;
    for (Ref ancestor : composedTreeAncestors(*this)) {
        ASSERT(ancestor->hasFocusWithin() != value);
        document().userActionElements().setHasFocusWithin(ancestor, value);
        if (ancestor->isInTopLayer())
            break;
    }
}

void Element::setHovered(bool value, Style::InvalidationScope invalidationScope, HitTestRequest)
{
    if (value == hovered())
        return;
    {
        Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Hover, value, invalidationScope);
        document().userActionElements().setHovered(*this, value);
    }

    if (CheckedPtr style = renderStyle(); style && style->hasUsedAppearance()) {
        if (CheckedPtr renderer = this->renderer(); renderer && renderer->theme().supportsHover())
            renderer->repaint();
    }
}

void Element::setBeingDragged(bool value)
{
    if (value == isBeingDragged())
        return;

    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::WebKitDrag, value);
    document().userActionElements().setBeingDragged(*this, value);
}

NODELETE inline ScrollAlignment toScrollAlignmentForInlineDirection(std::optional<ScrollLogicalPosition> position, WritingMode writingMode)
{
    switch (position.value_or(ScrollLogicalPosition::Nearest)) {
    case ScrollLogicalPosition::Start: {
        switch (writingMode.blockDirection()) {
        case FlowDirection::TopToBottom:
        case FlowDirection::BottomToTop: {
            return writingMode.isInlineLeftToRight() ? ScrollAlignment::alignLeftAlways : ScrollAlignment::alignRightAlways;
        }
        case FlowDirection::LeftToRight:
        case FlowDirection::RightToLeft: {
            return writingMode.isInlineTopToBottom() ? ScrollAlignment::alignTopAlways : ScrollAlignment::alignBottomAlways;
        }
        default:
            ASSERT_NOT_REACHED();
            return ScrollAlignment::alignLeftAlways;
        }
    }
    case ScrollLogicalPosition::Center:
        return ScrollAlignment::alignCenterAlways;
    case ScrollLogicalPosition::End: {
        switch (writingMode.blockDirection()) {
        case FlowDirection::TopToBottom:
        case FlowDirection::BottomToTop: {
            return writingMode.isInlineLeftToRight() ? ScrollAlignment::alignRightAlways : ScrollAlignment::alignLeftAlways;
        }
        case FlowDirection::LeftToRight:
        case FlowDirection::RightToLeft: {
            return writingMode.isInlineTopToBottom() ? ScrollAlignment::alignBottomAlways : ScrollAlignment::alignTopAlways;
        }
        default:
            ASSERT_NOT_REACHED();
            return ScrollAlignment::alignRightAlways;
        }
    }
    case ScrollLogicalPosition::Nearest:
        return ScrollAlignment::alignToEdgeIfNeeded;
    default:
        ASSERT_NOT_REACHED();
        return ScrollAlignment::alignToEdgeIfNeeded;
    }
}

NODELETE inline ScrollAlignment toScrollAlignmentForBlockDirection(std::optional<ScrollLogicalPosition> position, WritingMode writingMode)
{
    switch (position.value_or(ScrollLogicalPosition::Start)) {
    case ScrollLogicalPosition::Start: {
        switch (writingMode.blockDirection()) {
        case FlowDirection::TopToBottom:
            return ScrollAlignment::alignTopAlways;
        case FlowDirection::BottomToTop:
            return ScrollAlignment::alignBottomAlways;
        case FlowDirection::LeftToRight:
            return ScrollAlignment::alignLeftAlways;
        case FlowDirection::RightToLeft:
            return ScrollAlignment::alignRightAlways;
        default:
            ASSERT_NOT_REACHED();
            return ScrollAlignment::alignTopAlways;
        }
    }
    case ScrollLogicalPosition::Center:
        return ScrollAlignment::alignCenterAlways;
    case ScrollLogicalPosition::End: {
        switch (writingMode.blockDirection()) {
        case FlowDirection::TopToBottom:
            return ScrollAlignment::alignBottomAlways;
        case FlowDirection::BottomToTop:
            return ScrollAlignment::alignTopAlways;
        case FlowDirection::LeftToRight:
            return ScrollAlignment::alignRightAlways;
        case FlowDirection::RightToLeft:
            return ScrollAlignment::alignLeftAlways;
        default:
            ASSERT_NOT_REACHED();
            return ScrollAlignment::alignBottomAlways;
        }
    }
    case ScrollLogicalPosition::Nearest:
        return ScrollAlignment::alignToEdgeIfNeeded;
    default:
        ASSERT_NOT_REACHED();
        return ScrollAlignment::alignToEdgeIfNeeded;
    }
}

NODELETE static HTMLSelectElement* owningSelectElement(const Element& element)
{
    if (auto* optionElement = dynamicDowncast<HTMLOptionElement>(element))
        return optionElement->ownerSelectElement();

    if (auto* optGroupElement = dynamicDowncast<HTMLOptGroupElement>(element))
        return optGroupElement->ownerSelectElement();

    return nullptr;
}

NODELETE static HTMLSelectElement* listBoxSelectElement(const Element& element)
{
    auto* selectElement = owningSelectElement(element);
    return selectElement && is<RenderListBox>(selectElement->renderer()) ? selectElement : nullptr;
}

static std::optional<std::pair<SingleThreadWeakPtr<RenderElement>, LayoutRect>> listBoxElementScrollIntoView(const Element& element)
{
    RefPtr selectElement = listBoxSelectElement(element);
    if (!selectElement)
        return std::nullopt;

    CheckedPtr renderListBox = downcast<RenderListBox>(selectElement->renderer());

    auto itemIndex = selectElement->listItems().find(&element);
    if (itemIndex != notFound)
        renderListBox->scrollToRevealElementAtListIndex(itemIndex);
    else
        itemIndex = 0;

    auto itemLocalRect = renderListBox->itemBoundingBoxRect({ }, itemIndex);
    return std::pair<SingleThreadWeakPtr<RenderElement>, LayoutRect> { renderListBox.get(), itemLocalRect };
}

void Element::scrollIntoView(Variant<bool, ScrollIntoViewOptions>&& arg)
{
    Ref document = this->document();
    document->updateContentRelevancyForScrollIfNeeded(*this);

    document->updateLayoutIgnorePendingStylesheets(LayoutOptions::UpdateCompositingLayers);

    CheckedPtr<RenderElement> renderer;
    bool insideFixed = false;
    LayoutRect absoluteBounds;

    if (auto listBoxScrollResult = listBoxElementScrollIntoView(*this)) {
        renderer = listBoxScrollResult->first.get();
        absoluteBounds = listBoxScrollResult->second;

        auto listBoxAbsoluteBounds = renderer->absoluteAnchorRectWithScrollMargin(&insideFixed).marginRect;
        absoluteBounds.moveBy(listBoxAbsoluteBounds.location());
    } else {
        renderer = this->renderer();
        if (!renderer)
            return;

        absoluteBounds = renderer->absoluteAnchorRectWithScrollMargin(&insideFixed).marginRect;
    }

    auto options = WTF::switchOn(arg,
        [&](bool boolArg) -> ScrollIntoViewOptions {
            ScrollIntoViewOptions options;
            // The legacy boolean argument explicitly requests top (true) or bottom (false) alignment,
            // so treat the block axis as author-specified (not eligible for scroll-snap adjustment).
            options.blockPosition = boolArg ? ScrollLogicalPosition::Start : ScrollLogicalPosition::End;
            return options;
        },
        [](ScrollIntoViewOptions options) -> ScrollIntoViewOptions {
            return options;
        }
    );

    auto writingMode = renderer->writingMode();
    auto alignX = toScrollAlignmentForInlineDirection(options.inlinePosition, writingMode);
    auto alignY = toScrollAlignmentForBlockDirection(options.blockPosition, writingMode);
    alignX.disableLegacyHorizontalVisibilityThreshold();

    bool isHorizontal = writingMode.isHorizontal();
    auto physicalAlignX = isHorizontal ? alignX : alignY;
    auto physicalAlignY = isHorizontal ? alignY : alignX;

    // Honor the target's scroll-snap-align even when the scroll container has scroll-snap-type: none, but only
    // for an axis whose alignment the author did not explicitly specify. https://drafts.csswg.org/cssom-view/#determine-the-scroll-into-view-position
    bool blockSpecified = options.blockPosition.has_value();
    bool inlineSpecified = options.inlinePosition.has_value();
    bool adjustX = isHorizontal ? !inlineSpecified : !blockSpecified;
    bool adjustY = isHorizontal ? !blockSpecified : !inlineSpecified;
    adjustScrollAlignmentForScrollSnapAlign(*renderer, adjustX ? &physicalAlignX : nullptr, adjustY ? &physicalAlignY : nullptr);

    auto visibleOptions = ScrollRectToVisibleOptions {
        .revealMode = SelectionRevealMode::Reveal,
        .alignX = physicalAlignX,
        .alignY = physicalAlignY,
        .behavior = options.behavior,
        .skipScrollingTargetElement = SkipScrollingTargetElement::Yes,
        .container = options.container
    };
    LocalFrameView::scrollRectToVisible(absoluteBounds, *renderer, insideFixed, visibleOptions);
}

void Element::scrollIntoView(bool alignToTop) 
{
    protect(document())->updateLayoutIgnorePendingStylesheets(LayoutOptions::UpdateCompositingLayers);

    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    bool insideFixed;
    LayoutRect absoluteBounds = renderer->absoluteAnchorRectWithScrollMargin(&insideFixed).marginRect;

    // Align to the top / bottom and to the closest edge.
    auto alignX = ScrollAlignment::alignToEdgeIfNeeded;
    alignX.disableLegacyHorizontalVisibilityThreshold();

    auto options = ScrollRectToVisibleOptions {
        .revealMode = SelectionRevealMode::Reveal,
        .alignX = alignX,
        .alignY = alignToTop ? ScrollAlignment::alignTopAlways : ScrollAlignment::alignBottomAlways,
        .skipScrollingTargetElement = SkipScrollingTargetElement::Yes
    };

    LocalFrameView::scrollRectToVisible(absoluteBounds, *renderer, insideFixed, options);
}

void Element::scrollIntoViewIfNeeded(bool centerIfNeeded)
{
    Ref document = this->document();
    document->updateContentRelevancyForScrollIfNeeded(*this);

    document->updateLayoutIgnorePendingStylesheets(LayoutOptions::UpdateCompositingLayers);

    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    bool insideFixed;
    LayoutRect absoluteBounds = renderer->absoluteAnchorRectWithScrollMargin(&insideFixed).marginRect;

    auto alignX = centerIfNeeded ? ScrollAlignment::alignCenterIfNeeded : ScrollAlignment::alignToEdgeIfNeeded;
    alignX.disableLegacyHorizontalVisibilityThreshold();

    auto options = ScrollRectToVisibleOptions {
        .revealMode = SelectionRevealMode::Reveal,
        .alignX = alignX,
        .alignY = centerIfNeeded ? ScrollAlignment::alignCenterIfNeeded : ScrollAlignment::alignToEdgeIfNeeded,
        .skipScrollingTargetElement = SkipScrollingTargetElement::Yes
    };
    LocalFrameView::scrollRectToVisible(absoluteBounds, *renderer, insideFixed, options);
}

void Element::scrollIntoViewIfNotVisible(bool centerIfNotVisible, AllowScrollingOverflowHidden allowScrollingOverflowHidden)
{
    protect(document())->updateLayoutIgnorePendingStylesheets(LayoutOptions::UpdateCompositingLayers);

    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return;

    bool insideFixed;
    LayoutRect absoluteBounds = renderer->absoluteAnchorRectWithScrollMargin(&insideFixed).marginRect;
    auto align = centerIfNotVisible ? ScrollAlignment::alignCenterIfNotVisible : ScrollAlignment::alignToEdgeIfNotVisible;
    auto options = ScrollRectToVisibleOptions {
        .revealMode = SelectionRevealMode::Reveal,
        .alignX = align,
        .alignY = align,
        .allowScrollingOverflowHidden = allowScrollingOverflowHidden,
        .skipScrollingTargetElement = SkipScrollingTargetElement::Yes
    };

    LocalFrameView::scrollRectToVisible(absoluteBounds, *renderer, insideFixed, options);
}

void Element::scrollBy(const ScrollToOptions& options)
{
    ScrollToOptions scrollToOptions = normalizeNonFiniteCoordinatesOrFallBackTo(options, 0, 0);
    FloatSize originalDelta(scrollToOptions.left.value(), scrollToOptions.top.value());
    scrollToOptions.left.value() += scrollLeft();
    scrollToOptions.top.value() += scrollTop();
    scrollTo(scrollToOptions, ScrollClamping::Clamped, ScrollSnapPointSelectionMethod::Directional, originalDelta);
}

void Element::scrollBy(double x, double y)
{
    scrollBy(ScrollToOptions { { ScrollBehavior::Auto }, x, y });
}

void Element::scrollTo(const ScrollToOptions& options, ScrollClamping clamping, ScrollSnapPointSelectionMethod snapPointSelectionMethod, std::optional<FloatSize> originalScrollDelta)
{
    LOG_WITH_STREAM(Scrolling, stream << "Element " << *this << " scrollTo " << options.left << ", " << options.top << " behavior " << options.behavior);

    Ref document = this->document();
    if (RefPtr view = document->view())
        view->cancelScheduledScrolls();

    // We can avoid triggering layout if this is a scrollTo(0,0) on a element that cannot be the scrollingElement,
    // and was last scrolled to 0,0.
    auto canShortCircuitScroll = [&]() {
        if (!options.left || !options.top)
            return false;

        if (*options.left || *options.top)
            return false;

        // document().scrollingElement() requires up-to-date style, so bail if this element could be the scrollingElement().
        if (document->documentElement() == this || document->body() == this)
            return false;

        if (hasEverHadSmoothScroll())
            return false;

        return savedLayerScrollPosition().isZero();
    };

    if (canShortCircuitScroll())
        return;

    document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::UpdateCompositingLayers, LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    if (document->scrollingElement() == this) {
        // If the element is the scrolling element and is not potentially scrollable,
        // invoke scroll() on window with options as the only argument, and terminate these steps.
        // FIXME: Scrolling an independently scrollable body is broken: webkit.org/b/161612.
        RefPtr window = document->window();
        if (!window)
            return;

        window->scrollTo(options, clamping, snapPointSelectionMethod, originalScrollDelta);
        return;
    }

    // If the element does not have any associated CSS layout box, the element has no associated scrolling box,
    // or the element has no overflow, terminate these steps.
    CheckedPtr renderer = renderBox();
    if (!renderer)
        return;

    auto rendererCanScroll = [&] {
        if (CheckedPtr renderTextControlSingleLine = dynamicDowncast<RenderTextControlSingleLine>(*renderer))
            return renderTextControlSingleLine->innerTextElementHasNonVisibleOverflow();
        return renderer->hasNonVisibleOverflow();
    };
    if (!rendererCanScroll())
        return;

    auto scrollToOptions = normalizeNonFiniteCoordinatesOrFallBackTo(options,
        Style::unapplyingZoom<int>(renderer->scrollLeft(), *renderer),
        Style::unapplyingZoom<int>(renderer->scrollTop(), *renderer)
    );
    IntPoint scrollPosition(
        clampTo<int>(scrollToOptions.left.value() * renderer->style().usedZoom()),
        clampTo<int>(scrollToOptions.top.value() * renderer->style().usedZoom())
    );

    auto animated = useSmoothScrolling(scrollToOptions.behavior, this) ? ScrollIsAnimated::Yes : ScrollIsAnimated::No;
    if (animated == ScrollIsAnimated::Yes)
        setHasEverHadSmoothScroll(true);

    auto scrollPositionChangeOptions = ScrollPositionChangeOptions::createProgrammaticWithOptions(clamping, animated, snapPointSelectionMethod, originalScrollDelta);
    renderer->setScrollPosition(scrollPosition, scrollPositionChangeOptions);
}

void Element::scrollTo(double x, double y)
{
    scrollTo(ScrollToOptions { { ScrollBehavior::Auto }, x, y });
}

NODELETE static double localZoomForRenderer(const RenderElement& renderer)
{
    // FIXME: This does the wrong thing if two opposing zooms are in effect and canceled each
    // other out, but the alternative is that we'd have to crawl up the whole render tree every
    // time (or store an additional bit in the Style::ComputedStyle to indicate that a zoom was specified).
    double zoomFactor = 1;
    if (renderer.style().usedZoom() != 1) {
        // Need to find the nearest enclosing RenderElement that set up
        // a differing zoom, and then we divide our result by it to eliminate the zoom.
        auto* prev = &renderer;
        for (auto* curr = prev->parent(); curr; curr = curr->parent()) {
            if (curr->style().usedZoom() != prev->style().usedZoom()) {
                zoomFactor = Style::evaluate<double>(prev->style().zoom());
                break;
            }
            prev = curr;
        }
        if (prev->isRenderView())
            zoomFactor = Style::evaluate<double>(prev->style().zoom());
    }
    return zoomFactor;
}

static int adjustContentsScrollPositionOrSizeForZoom(int value, const LocalFrame& frame)
{
    double zoomFactor = frame.pageZoomFactor() * frame.frameScaleFactor();
    if (zoomFactor == 1)
        return value;
    // FIXME (webkit.org/b/189397): Why can't we just ceil/floor?
    // Needed because of truncation (rather than rounding) when scaling up.
    if (zoomFactor > 1)
        value++;
    return static_cast<int>(value / zoomFactor);
}

enum class LegacyCSSOMElementMetricsRoundingStrategy : bool { Round, Floor };

static int convertToNonSubpixelValue(double value, const LegacyCSSOMElementMetricsRoundingStrategy roundStrategy = LegacyCSSOMElementMetricsRoundingStrategy::Round)
{
    return roundStrategy == LegacyCSSOMElementMetricsRoundingStrategy::Round ? std::round(value) : std::floor(value);
}

static int adjustOffsetForZoomAndSubpixelLayout(RenderBoxModelObject& renderer, const LayoutUnit& offset)
{
    auto offsetLeft = LayoutUnit { roundToInt(offset) };
    double zoomFactor = localZoomForRenderer(renderer);
    if (zoomFactor == 1)
        return convertToNonSubpixelValue(offsetLeft, LegacyCSSOMElementMetricsRoundingStrategy::Floor);
    return convertToNonSubpixelValue(offsetLeft / zoomFactor, LegacyCSSOMElementMetricsRoundingStrategy::Round);
}

static HashSet<TreeScope*> collectAncestorTreeScopeAsHashSet(Node& node)
{
    HashSet<TreeScope*> ancestors;
    for (RefPtr currentScope = &node.treeScope(); currentScope; currentScope = currentScope->parentTreeScope())
        ancestors.add(currentScope);
    return ancestors;
}

int Element::offsetLeftForBindings()
{
    auto offset = offsetLeft();

    RefPtr parent = offsetParent();
    if (!parent || !parent->isInShadowTree())
        return offset;

    ASSERT(&parent->document() == &document());
    if (&parent->treeScope() == &treeScope())
        return offset;

    auto ancestorTreeScopes = collectAncestorTreeScopeAsHashSet(*this);
    while (parent && !ancestorTreeScopes.contains(&parent->treeScope())) {
        offset += parent->offsetLeft();
        parent = parent->offsetParent();
    }

    return offset;
}

int Element::offsetLeft()
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);
    if (CheckedPtr renderer = renderBoxModelObject())
        return adjustOffsetForZoomAndSubpixelLayout(*renderer, renderer->offsetLeft());
    return 0;
}

int Element::offsetTopForBindings()
{
    auto offset = offsetTop();

    RefPtr parent = offsetParent();
    if (!parent || !parent->isInShadowTree())
        return offset;

    ASSERT(&parent->document() == &document());
    if (&parent->treeScope() == &treeScope())
        return offset;

    auto ancestorTreeScopes = collectAncestorTreeScopeAsHashSet(*this);
    while (parent && !ancestorTreeScopes.contains(&parent->treeScope())) {
        offset += parent->offsetTop();
        parent = parent->offsetParent();
    }

    return offset;
}

int Element::offsetTop()
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);
    if (CheckedPtr renderer = renderBoxModelObject())
        return adjustOffsetForZoomAndSubpixelLayout(*renderer, renderer->offsetTop());
    return 0;
}

int Element::offsetWidth()
{
    protect(document())->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Width, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });
    if (CheckedPtr renderer = renderBoxModelObject()) {
        auto offsetWidth = LayoutUnit { roundToInt(renderer->offsetWidth()) };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(offsetWidth, *renderer).toDouble());
    }
    return 0;
}

int Element::offsetHeight()
{
    protect(document())->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Height, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });
    if (CheckedPtr renderer = renderBoxModelObject()) {
        auto offsetHeight = LayoutUnit { roundToInt(renderer->offsetHeight()) };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(offsetHeight, *renderer).toDouble());
    }
    return 0;
}

RefPtr<Element> Element::offsetParentForBindings()
{
    RefPtr element = offsetParent();
    if (!element || !element->isInShadowTree())
        return element;
    while (element && !isShadowIncludingDescendantOf(&element->rootNode()))
        element = element->offsetParent();
    return element;
}

Element* Element::offsetParent()
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);
    CheckedPtr renderer = this->renderer();
    if (!renderer)
        return nullptr;
    CheckedPtr offsetParent = renderer->offsetParent();
    return offsetParent ? offsetParent->element() : nullptr;
}

int Element::clientLeft()
{
    protect(document())->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Left, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });

    if (CheckedPtr renderer = renderBox()) {
        auto clientLeft = LayoutUnit { roundToInt(renderer->borderLeft()) };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(clientLeft, *renderer).toDouble());
    }
    return 0;
}

int Element::clientTop()
{
    protect(document())->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Top, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });

    if (CheckedPtr renderer = renderBox()) {
        auto clientTop = LayoutUnit { roundToInt(renderer->borderTop()) };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(clientTop, *renderer).toDouble());
    }
    return 0;
}

int Element::clientWidth()
{
    Ref document = this->document();
    document->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Width, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });

    if (document->renderTreeState() != Document::RenderTreeState::Built)
        return 0;

    CheckedRef renderView = *document->renderView();

    // When in strict mode, clientWidth for the document element should return the width of the containing frame.
    // When in quirks mode, clientWidth for the body element should return the width of the containing frame.
    bool inQuirksMode = document->inQuirksMode();
    if ((!inQuirksMode && document->documentElement() == this) || (inQuirksMode && isHTMLElement() && document->bodyOrFrameset() == this))
        return Style::unapplyingZoom<int>(protect(renderView->frameView())->layoutWidth(), renderView);
    
    if (CheckedPtr renderer = renderBox()) {
        auto clientWidth = LayoutUnit { roundToInt(renderer->paddingBoxWidth()) };
        // clientWidth/Height is the visual portion of the box content, not including
        // borders or scroll bars, but includes padding. And per
        // https://www.w3.org/TR/CSS2/tables.html#model,
        // table wrapper box is a principal block box that contains the table box
        // itself and any caption boxes, and table grid box is a block-level box that
        // contains the table's internal table boxes. When table's border is specified
        // in CSS, the border is added to table grid box, not table wrapper box.
        // Currently, WebKit doesn't have table wrapper box, and we are supposed to
        // retrieve clientWidth/Height from table wrapper box, not table grid box. So
        // when we retrieve clientWidth/Height, it includes table's border size.
        if (renderer->isRenderTable()) {
            if (renderer->style().boxSizing() == BoxSizing::ContentBox)
                clientWidth += renderer->paddingLeft() + renderer->paddingRight();
            clientWidth += renderer->borderLeft() + renderer->borderRight();
        }
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(clientWidth, *renderer).toDouble());
    }
    return 0;
}

int Element::clientHeight()
{
    Ref document = this->document();
    document->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Height, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });
    if (document->renderTreeState() != Document::RenderTreeState::Built)
        return 0;

    CheckedRef renderView = *document->renderView();

    // When in strict mode, clientHeight for the document element should return the height of the containing frame.
    // When in quirks mode, clientHeight for the body element should return the height of the containing frame.
    bool inQuirksMode = document->inQuirksMode();
    if ((!inQuirksMode && document->documentElement() == this) || (inQuirksMode && isHTMLElement() && document->bodyOrFrameset() == this))
        return Style::unapplyingZoom<int>(protect(renderView->frameView())->layoutHeight(), renderView);

    if (CheckedPtr renderer = renderBox()) {
        auto clientHeight = LayoutUnit { roundToInt(renderer->paddingBoxHeight()) };
        // clientWidth/Height is the visual portion of the box content, not including
        // borders or scroll bars, but includes padding. And per
        // https://www.w3.org/TR/CSS2/tables.html#model,
        // table wrapper box is a principal block box that contains the table box
        // itself and any caption boxes, and table grid box is a block-level box that
        // contains the table's internal table boxes. When table's border is specified
        // in CSS, the border is added to table grid box, not table wrapper box.
        // Currently, WebKit doesn't have table wrapper box, and we are supposed to
        // retrieve clientWidth/Height from table wrapper box, not table grid box. So
        // when we retrieve clientWidth/Height, it includes table's border size.
        if (renderer->isRenderTable()) {
            if (renderer->style().boxSizing() == BoxSizing::ContentBox)
                clientHeight += renderer->paddingTop() + renderer->paddingBottom();
            clientHeight += renderer->borderTop() + renderer->borderBottom();
        }
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(clientHeight, *renderer).toDouble());
    }
    return 0;
}

double Element::currentCSSZoom()
{
    Ref document = this->document();

    document->updateStyleIfNeeded();

    float initialZoom = 1.0f;
    if (auto* frame = document->frame()) {
        if (!document->printing())
            initialZoom = frame->pageZoomFactor();
    }

    if (auto* renderer = this->renderer())
        return renderer->style().usedZoom() / initialZoom;
    return 1.0;
}

ALWAYS_INLINE LocalFrame* Element::documentFrameWithNonNullView() const
{
    auto* frame = document().frame();
    return frame && frame->view() ? frame : nullptr;
}

int Element::scrollLeft()
{
    Ref document = this->document();
    document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    if (document->scrollingElement() == this) {
        if (RefPtr frame = documentFrameWithNonNullView())
            return adjustContentsScrollPositionOrSizeForZoom(protect(frame->view())->contentsScrollPosition().x(), *frame);
        return 0;
    }

    if (CheckedPtr renderer = renderBox())
        return Style::unapplyingZoom<int>(renderer->scrollLeft(), *renderer);
    return 0;
}

int Element::scrollTop()
{
    Ref document = this->document();
    document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    if (document->scrollingElement() == this) {
        if (RefPtr frame = documentFrameWithNonNullView())
            return adjustContentsScrollPositionOrSizeForZoom(protect(frame->view())->contentsScrollPosition().y(), *frame);
        return 0;
    }

    if (CheckedPtr renderer = renderBox())
        return Style::unapplyingZoom<int>(renderer->scrollTop(), *renderer);
    return 0;
}

void Element::setScrollLeft(int newLeft)
{
    LOG_WITH_STREAM(Scrolling, stream << "Element " << *this << " setScrollLeft " << newLeft);

    Ref document = this->document();
    document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    auto options = ScrollPositionChangeOptions::createProgrammatic();
    options.animated = useSmoothScrolling(ScrollBehavior::Auto, this) ? ScrollIsAnimated::Yes : ScrollIsAnimated::No;
    if (options.animated == ScrollIsAnimated::Yes)
        setHasEverHadSmoothScroll(true);

    if (document->scrollingElement() == this) {
        if (RefPtr frame = documentFrameWithNonNullView()) {
            IntPoint position(clampTo<int>(newLeft * frame->pageZoomFactor() * frame->frameScaleFactor()), protect(frame->view())->scrollY());
            protect(frame->view())->setScrollPosition(position, options);
        }
        return;
    }

    if (CheckedPtr renderer = renderBox()) {
        int clampedLeft = clampTo<int>(newLeft * renderer->style().usedZoom());
        renderer->setScrollLeft(clampedLeft, options);
        if (auto* layer = renderer->layer()) {
            if (auto* scrollableArea = layer->scrollableArea())
                scrollableArea->setScrollShouldClearLatchedState(true);
        }
    }
}

void Element::setScrollTop(int newTop)
{
    LOG_WITH_STREAM(Scrolling, stream << "Element " << *this << " setScrollTop " << newTop);

    Ref document = this->document();
    document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    auto options = ScrollPositionChangeOptions::createProgrammatic();
    options.animated = useSmoothScrolling(ScrollBehavior::Auto, this) ? ScrollIsAnimated::Yes : ScrollIsAnimated::No;
    if (options.animated == ScrollIsAnimated::Yes)
        setHasEverHadSmoothScroll(true);

    if (document->scrollingElement() == this) {
        if (RefPtr frame = documentFrameWithNonNullView()) {
            IntPoint position(protect(frame->view())->scrollX(), clampTo<int>(newTop * frame->pageZoomFactor() * frame->frameScaleFactor()));
            protect(frame->view())->setScrollPosition(position, options);
        }
        return;
    }

    if (CheckedPtr renderer = renderBox()) {
        int clampedTop = clampTo<int>(newTop * renderer->style().usedZoom());
        renderer->setScrollTop(clampedTop, options);
        if (auto* layer = renderer->layer()) {
            if (auto* scrollableArea = layer->scrollableArea())
                scrollableArea->setScrollShouldClearLatchedState(true);
        }
    }
}

int Element::scrollWidth()
{
    Ref document = this->document();
    document->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Width, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });

    if (document->scrollingElement() == this) {
        // FIXME (webkit.org/b/182289): updateLayoutIfDimensionsOutOfDate seems to ignore zoom level change.
        document->updateLayoutIgnorePendingStylesheets();
        if (RefPtr frame = documentFrameWithNonNullView())
            return adjustContentsScrollPositionOrSizeForZoom(protect(frame->view())->contentsWidth(), *frame);
        return 0;
    }

    if (CheckedPtr renderer = renderBox()) {
        auto scrollWidth = LayoutUnit { renderer->scrollWidth() };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(scrollWidth, *renderer).toDouble());
    }
    return 0;
}

int Element::scrollHeight()
{
    Ref document = this->document();
    document->updateLayoutIfDimensionsOutOfDate(*this, DimensionsCheck::Height, { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::IgnorePendingStylesheets });

    if (document->scrollingElement() == this) {
        // FIXME (webkit.org/b/182289): updateLayoutIfDimensionsOutOfDate seems to ignore zoom level change.
        document->updateLayoutIgnorePendingStylesheets();
        if (RefPtr frame = documentFrameWithNonNullView())
            return adjustContentsScrollPositionOrSizeForZoom(protect(frame->view())->contentsHeight(), *frame);
        return 0;
    }

    if (CheckedPtr renderer = renderBox()) {
        auto scrollHeight = LayoutUnit { renderer->scrollHeight() };
        return convertToNonSubpixelValue(Style::unapplyingZoom<LayoutUnit>(scrollHeight, *renderer).toDouble());
    }
    return 0;
}

inline RefPtr<const SVGElement> elementWithSVGLayoutBox(const Element& element)
{
    auto* svg = dynamicDowncast<SVGElement>(element);
    if (!svg || !svg->hasAssociatedSVGLayoutBox())
        return nullptr;

    if (is<RenderSVGInline>(svg->renderer()))
        return { };

    return svg;
}

// SVG containers such as <defs>, <mask> and <g display="none"> keep renderers for their
// descendants so that resources remain referenceable, but none of that subtree generates
// a box. Per CSSOM View, getClientRects() returns an empty list for an element with no
// associated box, and that test precedes the SVG layout box branch, so it has to be asked
// before dispatching on renderer type: descendants of a hidden container are spread across
// RenderElement, RenderSVGModelObject and RenderBoxModelObject (SVG <text> is a
// RenderBlockFlow), and each of those otherwise reports geometry through a different path.
// The walk stops at the SVG root: hidden containers only exist inside an SVG fragment, and
// <foreignObject> gets no renderer at all under one (SVGForeignObjectElement::rendererIsNeeded),
// so there is no hidden container to find above a root.
NODELETE inline bool isInNonRenderedSVGSubtree(const Element& element)
{
    if (!element.isSVGElement())
        return false;

    auto* renderer = element.renderer();
    if (!renderer)
        return false;

    for (auto& ancestor : lineageOfType<RenderElement>(*renderer)) {
        if (ancestor.isRenderOrLegacyRenderSVGHiddenContainer())
            return true;
        if (ancestor.isRenderOrLegacyRenderSVGRoot())
            return false;
    }

    return false;
}

NODELETE inline bool shouldObtainBoundsFromBoxModel(const Element* element)
{
    ASSERT(element);
    if (!element->renderer())
        return false;

    if (is<RenderBoxModelObject>(element->renderer()))
        return true;

    if (is<RenderSVGModelObject>(element->renderer()))
        return true;

    return false;
}

static std::optional<IntRect> elementBoundingBox(Element& element)
{
    Ref document = element.document();
    document->updateLayoutIgnorePendingStylesheets();

    if (!document->view())
        return std::nullopt;

    if (isInNonRenderedSVGSubtree(element))
        return std::nullopt;

    Vector<FloatQuad> quads;

    if (RefPtr svgElement = elementWithSVGLayoutBox(element)) {
        if (auto localRect = svgElement->getBoundingBox())
            quads.append(protect(element.renderer())->localToAbsoluteQuad(*localRect));
    } else if (shouldObtainBoundsFromBoxModel(&element)) {
        // Get the bounding rectangle from the box model.
        protect(element.renderer())->absoluteQuads(quads);
    }

    return enclosingIntRect(unitedBoundingBoxes(quads));
}

IntRect Element::boundsInRootViewSpace()
{
    auto bounds = elementBoundingBox(*this);
    if (!bounds)
        return IntRect();
    return protect(document().view())->contentsToRootView(*bounds);
}

IntRect Element::boundsInMainFrameViewSpace()
{
    auto bounds = elementBoundingBox(*this);
    if (!bounds)
        return IntRect();
    return protect(document().view())->contentsToMainFrameView(*bounds);
}

IntRect Element::boundingBoxInRootViewCoordinates() const
{
    if (CheckedPtr renderer = this->renderer())
        return protect(document().view())->contentsToRootView(renderer->absoluteBoundingBoxRect());
    return IntRect();
}

IntRect Element::boundingBoxInMainFrameViewCoordinates() const
{
    if (CheckedPtr renderer = this->renderer())
        return protect(document().view())->contentsToMainFrameView(renderer->absoluteBoundingBoxRect());
    return IntRect();
}

static bool layoutOverflowRectContainsAllDescendants(const RenderBox& renderBox)
{
    if (renderBox.isRenderView())
        return true;

    if (!renderBox.element())
        return false;

    // If there are any position:fixed inside of us, game over.
    if (auto* viewPositionedOutOfFlowBoxes = renderBox.view().outOfFlowBoxes()) {
        for (auto& viewPositionedOutOfFlowBox : *viewPositionedOutOfFlowBoxes) {
            if (&viewPositionedOutOfFlowBox == &renderBox)
                continue;
            if (viewPositionedOutOfFlowBox.isFixedPositioned() && renderBox.element()->contains(viewPositionedOutOfFlowBox.element()))
                return false;
        }
    }

    if (renderBox.canContainAbsolutelyPositionedObjects()) {
        // Our layout overflow will include all descendant positioned elements.
        return true;
    }

    // This renderer may have positioned descendants whose containing block is some ancestor.
    if (auto* containingBlock = RenderObject::containingBlockForPositionType(PositionType::Absolute, renderBox)) {
        if (auto* outOfFlowBoxes = containingBlock->outOfFlowBoxes()) {
            for (auto& outOfFlowBox : *outOfFlowBoxes) {
                if (&outOfFlowBox == &renderBox)
                    continue;
                if (renderBox.element()->contains(outOfFlowBox.element()))
                    return false;
            }
        }
    }
    return false;
}

LayoutRect Element::absoluteEventBounds(bool& boundsIncludeAllDescendantElements, bool& includesFixedPositionElements)
{
    boundsIncludeAllDescendantElements = false;
    includesFixedPositionElements = false;

    if (!renderer())
        return LayoutRect();

    LayoutRect result;
    if (RefPtr svgElement = elementWithSVGLayoutBox(*this)) {
        if (auto localRect = svgElement->getBoundingBox())
            result = LayoutRect(protect(renderer())->localToAbsoluteQuad(*localRect, MapCoordinatesMode::UseTransforms, &includesFixedPositionElements).boundingBox());
    } else {
        CheckedPtr renderer = this->renderer();
        if (CheckedPtr box = dynamicDowncast<RenderBox>(renderer.get())) {
            bool computedBounds = false;
            
            if (CheckedPtr fragmentedFlow = box->enclosingFragmentedFlow()) {
                bool wasFixed = false;
                Vector<FloatQuad> quads;
                if (fragmentedFlow->absoluteQuadsForBox(quads, &wasFixed, *box)) {
                    result = LayoutRect(unitedBoundingBoxes(quads));
                    computedBounds = true;
                } else {
                    // Probably columns. Just return the bounds of the multicol block for now.
                    // FIXME: this doesn't handle nested columns.
                    if (CheckedPtr multicolContainer = dynamicDowncast<RenderBox>(fragmentedFlow->parent())) {
                        auto overflowRect = multicolContainer->layoutOverflowRect();
                        result = LayoutRect(multicolContainer->localToAbsoluteQuad(FloatRect(overflowRect), MapCoordinatesMode::UseTransforms, &includesFixedPositionElements).boundingBox());
                        computedBounds = true;
                    }
                }
            }

            if (!computedBounds) {
                LayoutRect overflowRect = box->layoutOverflowRect();
                result = LayoutRect(box->localToAbsoluteQuad(FloatRect(overflowRect), MapCoordinatesMode::UseTransforms, &includesFixedPositionElements).boundingBox());
                boundsIncludeAllDescendantElements = layoutOverflowRectContainsAllDescendants(*box);
            }
        } else
            result = LayoutRect(renderer->absoluteBoundingBoxRect(true /* useTransforms */, &includesFixedPositionElements));
    }

    return result;
}

LayoutRect Element::absoluteEventBoundsOfElementAndDescendants(bool& includesFixedPositionElements)
{
    bool boundsIncludeDescendants;
    LayoutRect result = absoluteEventBounds(boundsIncludeDescendants, includesFixedPositionElements);
    if (boundsIncludeDescendants)
        return result;

    for (Ref child : childrenOfType<Element>(*this)) {
        bool includesFixedPosition = false;
        LayoutRect childBounds = child->absoluteEventBoundsOfElementAndDescendants(includesFixedPosition);
        includesFixedPositionElements |= includesFixedPosition;
        result.unite(childBounds);
    }

    return result;
}

LayoutRect Element::absoluteEventHandlerBounds(bool& includesFixedPositionElements)
{
    // This is not web-exposed, so don't call the FOUC-inducing updateLayoutIgnorePendingStylesheets().
    if (!document().view())
        return LayoutRect();

    return absoluteEventBoundsOfElementAndDescendants(includesFixedPositionElements);
}

static std::optional<std::pair<CheckedRef<RenderListBox>, LayoutRect>> listBoxElementBoundingBox(const Element& element)
{
    RefPtr selectElement = listBoxSelectElement(element);
    if (!selectElement)
        return std::nullopt;

    CheckedPtr listBoxRenderer = downcast<RenderListBox>(selectElement->renderer());

    std::optional<LayoutRect> boundingBox;
    if (RefPtr optionElement = dynamicDowncast<HTMLOptionElement>(element))
        boundingBox = listBoxRenderer->localBoundsOfOption(*optionElement);
    else if (RefPtr optGroupElement = dynamicDowncast<HTMLOptGroupElement>(element))
        boundingBox = listBoxRenderer->localBoundsOfOptGroup(*optGroupElement);

    if (!boundingBox)
        return { };

    return std::pair<CheckedRef<RenderListBox>, LayoutRect> { listBoxRenderer.releaseNonNull(), boundingBox.value() };
}

Ref<DOMRectList> Element::getClientRects()
{
    protect(document())->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, this);

    if (isInNonRenderedSVGSubtree(*this))
        return DOMRectList::create();

    CheckedPtr renderer = this->renderer();

    Vector<FloatQuad> quads;

    if (RefPtr svgElement = elementWithSVGLayoutBox(*this)) {
        if (auto localRect = svgElement->getBoundingBox())
            quads.append(renderer->localToAbsoluteQuad(*localRect));
    } else if (auto pair = listBoxElementBoundingBox(*this)) {
        renderer = WTF::move(pair.value().first);
        quads.append(renderer->localToAbsoluteQuad(FloatQuad { pair.value().second }));
    } else if (shouldObtainBoundsFromBoxModel(this))
        renderer->absoluteQuads(quads);

    // FIXME: Handle table/inline-table with a caption.

    if (quads.isEmpty())
        return DOMRectList::create();

    protect(document())->convertAbsoluteToClientQuads(quads, protect(renderer->style()));
    return DOMRectList::create(quads);
}

std::optional<std::pair<CheckedPtr<RenderElement>, FloatRect>> Element::boundingAbsoluteRectWithoutLayout() const
{
    if (isInNonRenderedSVGSubtree(*this))
        return std::nullopt;

    CheckedPtr renderer = this->renderer();
    Vector<FloatQuad> quads;
    if (RefPtr svgElement = elementWithSVGLayoutBox(*this)) {
        if (auto localRect = svgElement->getBoundingBox())
            quads.append(renderer->localToAbsoluteQuad(*localRect));
    } else if (auto pair = listBoxElementBoundingBox(*this)) {
        renderer = WTF::move(pair.value().first);
        quads.append(renderer->localToAbsoluteQuad(FloatQuad { pair.value().second }));
    } else if (shouldObtainBoundsFromBoxModel(this))
        renderer->absoluteQuads(quads);

    if (quads.isEmpty())
        return std::nullopt;

    return std::make_pair(WTF::move(renderer), unitedBoundingBoxes(quads));
}

FloatRect Element::boundingClientRect()
{
    Ref document = this->document();
    OptionSet<DimensionsCheck> dimensionsCheck { DimensionsCheck::Left, DimensionsCheck::Top, DimensionsCheck::Width, DimensionsCheck::Height, DimensionsCheck::IgnoreOverflow };
    OptionSet<LayoutOptions> layoutOptions { LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible, LayoutOptions::CanDeferUpdateLayerPositions, LayoutOptions::IgnorePendingStylesheets };
    document->updateLayoutIfDimensionsOutOfDate(*this, dimensionsCheck, layoutOptions);
    if (RefPtr selectElement = listBoxSelectElement(*this))
        document->updateLayoutIfDimensionsOutOfDate(*selectElement, dimensionsCheck, layoutOptions);
    LocalFrameView::AutoPreventLayerAccess preventAccess(document->view());
    auto pair = boundingAbsoluteRectWithoutLayout();
    if (!pair)
        return { };
    CheckedPtr renderer = WTF::move(pair->first);
    FloatRect result = pair->second;
    document->convertAbsoluteToClientRect(result, protect(renderer->style()));
    return result;
}

Ref<DOMRect> Element::getBoundingClientRect()
{
    return DOMRect::create(boundingClientRect());
}

IntRect Element::screenRect() const
{
    CheckedPtr renderer = this->renderer();
    RefPtr page = document().page();
    if (!renderer || !page)
        return IntRect();
    if (RefPtr view = document().view(); view && view->platformWidget())
        return view->contentsToScreen(renderer->absoluteBoundingBoxRect());
    return page->chrome().rootViewToScreen(boundingBoxInMainFrameViewCoordinates());
}

const AtomString& Element::getAttribute(const AtomString& qualifiedName) const
{
    if (auto* attribute = getAttributeInternal(qualifiedName))
        return attribute->value();
    return nullAtom();
}

AtomString Element::getAttributeForBindings(const AtomString& qualifiedName, ResolveURLs resolveURLs) const
{
    auto* attribute = getAttributeInternal(qualifiedName);
    if (!attribute)
        return nullAtom();

    if (!attributeContainsURL(*attribute))
        return attribute->value();

    switch (resolveURLs) {
    case ResolveURLs::Yes:
    case ResolveURLs::YesExcludingURLsForPrivacy:
    case ResolveURLs::NoExcludingURLsForPrivacy:
        return AtomString(completeURLsInAttributeValue(URL(), *attribute, resolveURLs));

    case ResolveURLs::No:
        break;
    }

    return attribute->value();
}

const AtomString& Element::getAttributeNS(const AtomString& namespaceURI, const AtomString& localName) const
{
    return getAttribute(QualifiedName(nullAtom(), localName, namespaceURI));
}

ALWAYS_INLINE unsigned Element::validateAttributeIndex(unsigned index, const QualifiedName& qname) const
{
    if (!elementData())
        return ElementData::attributeNotFound;

    if ((index < elementData()->length()) && (elementData()->attributeAt(index).name() == qname))
        return index;

    return elementData()->findAttributeIndexByName(qname.localName(), false);
}

// https://dom.spec.whatwg.org/#dom-element-toggleattribute
ExceptionOr<bool> Element::toggleAttribute(const AtomString& qualifiedName, std::optional<bool> force)
{
    if (!NameValidation::isValidAttributeName(qualifiedName))
        return Exception { ExceptionCode::InvalidCharacterError, makeString("Invalid attribute name: '"_s, qualifiedName, '\'') };

    synchronizeAttribute(qualifiedName);

    auto caseAdjustedQualifiedName = shouldIgnoreAttributeCase(*this) ? qualifiedName.convertToASCIILowercase() : qualifiedName;
    unsigned index = elementData() ? elementData()->findAttributeIndexByName(caseAdjustedQualifiedName, false) : ElementData::attributeNotFound;
    if (index == ElementData::attributeNotFound) {
        if (!force || *force) {
            setAttributeInternal(index, QualifiedName { nullAtom(), caseAdjustedQualifiedName, nullAtom() }, emptyAtom(), InSynchronizationOfLazyAttribute::No);
            return true;
        }
        return false;
    }

    if (!force || !*force) {
        removeAttributeInternal(index, InSynchronizationOfLazyAttribute::No);
        return false;
    }
    return true;
}

ExceptionOr<void> Element::setAttribute(const AtomString& qualifiedName, const AtomString& value)
{
    return setAttribute(qualifiedName, TrustedTypeOrString { value });
}

ExceptionOr<void> Element::setAttribute(const AtomString& qualifiedName, const TrustedTypeOrString& value)
{
    if (!NameValidation::isValidAttributeName(qualifiedName))
        return Exception { ExceptionCode::InvalidCharacterError, makeString("Invalid attribute name: '"_s, qualifiedName, '\'') };

    synchronizeAttribute(qualifiedName);
    auto caseAdjustedQualifiedName = shouldIgnoreAttributeCase(*this) ? qualifiedName.convertToASCIILowercase() : qualifiedName;
    unsigned index = elementData() ? elementData()->findAttributeIndexByName(caseAdjustedQualifiedName, false) : ElementData::attributeNotFound;
    auto name = index != ElementData::attributeNotFound ? attributeAt(index).name() : QualifiedName { nullAtom(), caseAdjustedQualifiedName, nullAtom() };
    if (!document().settings().trustedTypesEnabled())
        setAttributeInternal(index, name, std::get<AtomString>(value), InSynchronizationOfLazyAttribute::No);
    else {
        AttributeTypeAndSink type;
        if (protect(document().contextDocument())->requiresTrustedTypes())
            type = trustedTypeForAttribute(nodeName(), name.localName().convertToASCIILowercase(), this->namespaceURI(), name.namespaceURI());
        auto compliantValue = trustedTypesCompliantAttributeValue(protect(document().contextDocument()), type.attributeType, value, type.sink);

        if (compliantValue.hasException())
            return compliantValue.releaseException();

        if (!type.attributeType.isNull())
            index = validateAttributeIndex(index, name);

        setAttributeInternal(index, name, compliantValue.releaseReturnValue(), InSynchronizationOfLazyAttribute::No);
    }
    return { };
}

void Element::setAttribute(const QualifiedName& name, const AtomString& value)
{
    synchronizeAttribute(name);
    unsigned index = elementData() ? elementData()->findAttributeIndexByName(name) : ElementData::attributeNotFound;
    setAttributeInternal(index, name, value, InSynchronizationOfLazyAttribute::No);
}

void Element::setAttributeWithoutOverwriting(const QualifiedName& name, const AtomString& value)
{
    synchronizeAttribute(name);
    if (!elementData() || elementData()->findAttributeIndexByName(name) == ElementData::attributeNotFound)
        addAttributeInternal(name, value, InSynchronizationOfLazyAttribute::No);
}

void Element::setAttributeWithoutSynchronization(const QualifiedName& name, const AtomString& value)
{
    unsigned index = elementData() ? elementData()->findAttributeIndexByName(name) : ElementData::attributeNotFound;
    setAttributeInternal(index, name, value, InSynchronizationOfLazyAttribute::No);
}

void Element::setSynchronizedLazyAttribute(const QualifiedName& name, const AtomString& value)
{
    unsigned index = elementData() ? elementData()->findAttributeIndexByName(name) : ElementData::attributeNotFound;
    setAttributeInternal(index, name, value, InSynchronizationOfLazyAttribute::Yes);
}

inline void Element::setAttributeInternal(unsigned index, const QualifiedName& name, const AtomString& newValue, InSynchronizationOfLazyAttribute inSynchronizationOfLazyAttribute)
{
    ASSERT_WITH_MESSAGE(refCount() || parentNode(), "Attribute must not be set on an element before adoptRef");

    if (newValue.isNull()) {
        if (index != ElementData::attributeNotFound)
            removeAttributeInternal(index, inSynchronizationOfLazyAttribute);
        return;
    }

    if (index == ElementData::attributeNotFound) {
        addAttributeInternal(name, newValue, inSynchronizationOfLazyAttribute);
        return;
    }

    if (inSynchronizationOfLazyAttribute == InSynchronizationOfLazyAttribute::Yes) {
        ensureUniqueElementData().attributeAt(index).setValue(newValue);
        return;
    }

    const Attribute& attribute = attributeAt(index);
    QualifiedName attributeName = attribute.name();
    AtomString oldValue = attribute.value();

    willModifyAttribute(attributeName, oldValue, newValue);

    if (newValue != oldValue) {
        Style::AttributeChangeInvalidation styleInvalidation(*this, name, oldValue, newValue);
        ensureUniqueElementData().attributeAt(index).setValue(newValue);
    }

    didModifyAttribute(attributeName, oldValue, newValue);
}

static inline AtomString makeIdForStyleResolution(const AtomString& value, bool inQuirksMode)
{
    if (inQuirksMode)
        return value.convertToASCIILowercase();
    return value;
}

bool Element::isElementReflectionAttribute(const Settings& settings, const QualifiedName& name)
{
    return name == HTMLNames::aria_activedescendantAttr
        || (settings.popoverAttributeEnabled() && name == HTMLNames::popovertargetAttr)
        || name == HTMLNames::commandforAttr;
}

bool Element::isElementsArrayReflectionAttribute(const QualifiedName& name)
{
    switch (name.nodeName()) {
    case AttributeNames::aria_actionsAttr:
    case AttributeNames::aria_controlsAttr:
    case AttributeNames::aria_describedbyAttr:
    case AttributeNames::aria_detailsAttr:
    case AttributeNames::aria_errormessageAttr:
    case AttributeNames::aria_flowtoAttr:
    case AttributeNames::aria_labelledbyAttr:
    case AttributeNames::aria_ownsAttr:
        return true;
    default:
        break;
    }
    return false;
}

void Element::setUserInfo(JSC::JSGlobalObject& globalObject, JSC::JSValue userInfo)
{
    auto throwScope = DECLARE_THROW_SCOPE(globalObject.vm());

    auto serializedData = JSONStringify(&globalObject, userInfo, 0);
    if (throwScope.exception())
        return;

    ensureElementRareData().setUserInfo(WTF::move(serializedData));
}

String Element::userInfo() const
{
    if (!hasRareData())
        return { };
    return elementRareData()->userInfo();
}

ALWAYS_INLINE void Element::notifyAttributeChangedCommon(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason reason)
{
    attributeChanged(name, oldValue, newValue, reason);

    if (isDefinedCustomElement()) [[unlikely]]
        CustomElementReactionQueue::enqueueAttributeChangedCallbackIfNeeded(*this, name, oldValue, newValue);
}

void Element::notifyAttributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason reason)
{
    notifyAttributeChangedCommon(name, oldValue, newValue, reason);

    document().incDOMTreeVersion();

    if (oldValue != newValue) {
        IsMutationBySetInnerHTML isMutationBySetInnerHTML = reason == AttributeModificationReason::ParserFastPath
            ? IsMutationBySetInnerHTML::Yes
            : IsMutationBySetInnerHTML::No;
        invalidateNodeListCollectionAndInnerHTMLPrefixCachesInAncestorsForAttribute(name, isMutationBySetInnerHTML);
        if (SUPPRESS_UNCOUNTED_ARG CheckedPtr cache = document().existingAXObjectCache())
            cache->deferAttributeChangeIfNeeded(*this, name, oldValue, newValue);

        if (isConnected() && oldValue == nullAtom())
            protect(document())->attributeAddedToElement(name);
    }
}

void Element::parserNotifyAttributeAdded(const QualifiedName& name, const AtomString& value, AttributeModificationReason reason)
{
    ASSERT(!isConnected());
    ASSERT(!parentNode());
    notifyAttributeChangedCommon(name, nullAtom(), value, reason);
}

void Element::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason reason)
{
    if (oldValue == newValue)
        return;

    switch (name.nodeName()) {
    case AttributeNames::classAttr:
        classAttributeChanged(newValue, reason);
        break;
    case AttributeNames::idAttr: {
        AtomString oldId = elementData()->idForStyleResolution();
        AtomString newId = makeIdForStyleResolution(newValue, document().inQuirksMode());
        if (newId != oldId) {
            Style::IdChangeInvalidation styleInvalidation(*this, oldId, newId);
            protect(m_elementData)->setIdForStyleResolution(newId);
        }
        if (newId != newValue)
            m_elementData->setIdOrClassMayBeFoldedForQuirksMode(true);

        if (CheckedPtr observerRegistry = treeScope().idTargetObserverRegistryIfExists()) {
            if (!oldValue.isEmpty())
                observerRegistry->notifyObservers(*this, oldValue);
            if (!newValue.isEmpty())
                observerRegistry->notifyObservers(*this, newValue);
        }
        break;
    }
    case AttributeNames::nameAttr:
        elementData()->setHasNameAttribute(!newValue.isNull());
        break;
    case AttributeNames::nonceAttr:
#if ENABLE(MATHML)
        if (isAnyOf<HTMLElement, SVGElement, MathMLElement>(*this))
#else
        if (isAnyOf<HTMLElement, SVGElement>(*this))
#endif
            setNonce(newValue.isNull() ? emptyAtom() : newValue);
        break;
    case AttributeNames::useragentpartAttr:
        if (needsStyleInvalidation() && isInUserAgentShadowTree())
            invalidateStyleForSubtree();
        break;
    case AttributeNames::slotAttr:
        if (RefPtr parent = parentElement()) {
            if (RefPtr shadowRoot = parent->shadowRoot())
                shadowRoot->hostChildElementDidChangeSlotAttribute(*this, oldValue, newValue);
        }
        break;
    case AttributeNames::partAttr:
        partAttributeChanged(newValue);
        break;
    case AttributeNames::exportpartsAttr:
        if (RefPtr shadowRoot = this->shadowRoot()) {
            shadowRoot->invalidatePartMappings();
            Style::Invalidator::invalidateShadowParts(*shadowRoot);
        }
        break;
    case AttributeNames::accesskeyAttr:
        protect(document())->invalidateAccessKeyCache();
        break;
    case AttributeNames::dirAttr:
        dirAttributeChanged(newValue);
        return;
    case AttributeNames::XML::langAttr:
    case AttributeNames::langAttr: {
        if (name == HTMLNames::langAttr)
            setHasLangAttr(!newValue.isNull() && (isHTMLElement() || isSVGElement()));
        else
            setHasXMLLangAttr(!newValue.isNull());
        Ref document = this->document();
        if (document->documentElement() == this)
            document->setDocumentElementLanguage(langFromAttribute());
        else
            updateEffectiveLangStateAndPropagateToDescendants();
        break;
    }
    case AttributeNames::customelementregistryAttr:
        if (reason == AttributeModificationReason::Parser && isHTMLElement() && !isDefinedCustomElement()) {
            if (usesScopedCustomElementRegistryMap())
                CustomElementRegistry::removeFromScopedCustomElementRegistryMap(*this);
            setUsesNullCustomElementRegistry();
            setKeepsCustomElementRegistryNull();
        }
        break;
    default: {
        Ref document = this->document();
        if (isElementReflectionAttribute(document->settings(), name) || isElementsArrayReflectionAttribute(name)) {
            if (auto* map = explicitlySetAttrElementsMapIfExists())
                map->remove(name);
        }
        if (CheckedPtr cache = document->existingAXObjectCache(); cache && AXObjectCache::isRelationAttribute(name))
            cache->trackRelationAttributeElement(*this);
        break;
    }
    }
}

void Element::updateEffectiveLangStateAndPropagateToDescendants()
{
    Style::PseudoClassChangeInvalidation styleInvalidation(*this, CSSSelector::PseudoClass::Lang, Style::PseudoClassChangeInvalidation::AnyValue);
    updateEffectiveLangState();

    for (auto it = descendantsOfType<Element>(*this).begin(); it;) {
        Ref element = *it;
        if (element->hasLanguageAttribute()) {
            it.traverseNextSkippingChildren();
            continue;
        }
        Style::PseudoClassChangeInvalidation styleInvalidation(element, CSSSelector::PseudoClass::Lang, Style::PseudoClassChangeInvalidation::AnyValue);
        element->updateEffectiveLangStateFromParent();
        it.traverseNext();
    }
}

ExplicitlySetAttrElementsMap& Element::explicitlySetAttrElementsMap()
{
    return ensureElementRareData().explicitlySetAttrElementsMap();
}

ExplicitlySetAttrElementsMap* Element::explicitlySetAttrElementsMapIfExists() const
{
    return hasRareData() ? &elementRareData()->explicitlySetAttrElementsMap() : nullptr;
}

static RefPtr<Element> getElementByIdIncludingDisconnected(const Element& startElement, const AtomString& id)
{
    if (id.isEmpty())
        return nullptr;

    if (startElement.isInTreeScope()) [[likely]]
        return protect(startElement.treeScope())->getElementById(id);

    // https://html.spec.whatwg.org/#attr-associated-element
    // Attr associated element lookup does not depend on whether the element
    // is connected. However, the TreeScopeOrderedMap that is used for
    // TreeScope::getElementById() only stores connected elements.
    if (auto* root = startElement.rootElement()) {
        for (auto& element : descendantsOfType<Element>(*root)) {
            if (element.getIdAttribute() == id) {
                return const_cast<Element*>(&element);
            }
        }
    }

    return nullptr;
}

RefPtr<Element> Element::elementForAttributeInternal(const QualifiedName& attributeName) const
{
    RefPtr<Element> element;
    bool hasExplicitlySetElement = false;

    if (auto* map = explicitlySetAttrElementsMapIfExists()) {
        auto it = map->find(attributeName);
        if (it != map->end()) {
            ASSERT(it->value.size() == 1);
            hasExplicitlySetElement = true;
            RefPtr explicitlySetElement = it->value[0].get();
            if (explicitlySetElement && isShadowIncludingDescendantOf(explicitlySetElement->rootNode()))
                element = explicitlySetElement;
        }
    }

    if (!hasExplicitlySetElement) {
        const AtomString& id = getAttribute(attributeName);
        element = getElementByIdIncludingDisconnected(*this, id);
    }

    if (!element)
        return nullptr;

    return element->resolveReferenceTarget();
}

RefPtr<Element> Element::getElementAttributeForBindings(const QualifiedName& attributeName) const
{
    ASSERT(isElementReflectionAttribute(document().settings(), attributeName));
    return retargetReferenceTargetForBindings(elementForAttributeInternal(attributeName));
}

void Element::setElementAttribute(const QualifiedName& attributeName, Element* element)
{
    ASSERT(isElementReflectionAttribute(document().settings(), attributeName));

    if (!element) {
        if (auto* map = explicitlySetAttrElementsMapIfExists())
            map->remove(attributeName);
        removeAttribute(attributeName);
        return;
    }

    setAttribute(attributeName, emptyAtom());

    explicitlySetAttrElementsMap().set(attributeName, Vector<WeakPtr<Element, WeakPtrImplWithEventTargetData>> { element });
    
    if (CheckedPtr cache = document().existingAXObjectCache())
        cache->updateRelations(*this, attributeName);
}

std::optional<Vector<Ref<Element>>> Element::elementsArrayForAttributeInternal(const QualifiedName& attributeName) const
{
    std::optional<Vector<Ref<Element>>> elements;
    bool hasExplicitlySetElements = false;

    if (auto* map = explicitlySetAttrElementsMapIfExists()) {
        auto it = map->find(attributeName);
        if (it != map->end()) {
            hasExplicitlySetElements = true;
            elements = compactMap(it->value, [&](auto& weakElement) -> std::optional<Ref<Element>> {
                RefPtr element = weakElement.get();
                if (element && isShadowIncludingDescendantOf(element->rootNode()))
                    return element.releaseNonNull();
                return std::nullopt;
            });
        }
    }

    if (!hasExplicitlySetElements) {
        auto attr = attributeName;
        if (attr == HTMLNames::aria_labelledbyAttr && !hasAttribute(HTMLNames::aria_labelledbyAttr) && hasAttribute(HTMLNames::aria_labeledbyAttr))
            attr = HTMLNames::aria_labeledbyAttr;

        if (!hasAttribute(attr))
            return std::nullopt;

        SpaceSplitString ids(getAttribute(attr), SpaceSplitString::ShouldFoldCase::No);
        elements = compactMap(ids, [&](auto& id) {
            return getElementByIdIncludingDisconnected(*this, id);
        });
    }

    if (!elements)
        return std::nullopt;

    if (document().settings().shadowRootReferenceTargetEnabled()
        && (attributeName != aria_ownsAttr || document().settings().shadowRootReferenceTargetEnabledForAriaOwns())) {
        elements = compactMap(elements.value(), [&](Ref<Element>& element) -> std::optional<Ref<Element>> {
            if (RefPtr deepReferenceTarget = element->resolveReferenceTarget())
                return *deepReferenceTarget;
            return std::nullopt;
        });
    }

    return elements;
}

std::optional<Vector<Ref<Element>>> Element::getElementsArrayAttributeForBindings(const QualifiedName& attributeName) const
{
    ASSERT(isElementsArrayReflectionAttribute(attributeName));
    std::optional<Vector<Ref<Element>>> elements = elementsArrayForAttributeInternal(attributeName);

    if (!elements)
        return std::nullopt;

    if (document().settings().shadowRootReferenceTargetEnabled()) {
        return map(elements.value(), [&](Ref<Element>& element) -> Ref<Element> {
            return *retargetReferenceTargetForBindings(element.ptr());
        });
    }

    return elements;
}

void Element::setElementsArrayAttribute(const QualifiedName& attributeName, std::optional<Vector<Ref<Element>>>&& elements)
{
    ASSERT(isElementsArrayReflectionAttribute(attributeName));

    if (!elements) {
        if (auto* map = explicitlySetAttrElementsMapIfExists())
            map->remove(attributeName);
        removeAttribute(attributeName);
        return;
    }

    setAttribute(attributeName, emptyAtom());

    auto newElements = copyToVectorOf<WeakPtr<Element, WeakPtrImplWithEventTargetData>>(*elements);
    explicitlySetAttrElementsMap().set(attributeName, WTF::move(newElements));

    if (CheckedPtr cache = document().existingAXObjectCache()) {
        for (auto element : elements.value()) {
            // FIXME: Should this pass `element` instead of `*this`?
            cache->updateRelations(*this, attributeName);
        }
    }
}

void Element::classAttributeChanged(const AtomString& newClassString, AttributeModificationReason reason)
{
    // Note: We'll need ElementData, but it doesn't have to be UniqueElementData.
    if (!elementData())
        ensureUniqueElementData();

    if (hasRareData()) {
        if (auto* classList = elementRareData()->classList())
            classList->associatedAttributeValueChanged();
    }

    if (reason == AttributeModificationReason::Parser || reason == AttributeModificationReason::ParserFastPath) {
        // If ElementData is ShareableElementData created in parserSetAttributes,
        // it is possible that SpaceSplitString is already created and set.
        // We also do not need to invalidate caches / styles since it is not inserted to the tree yet.
        if (elementData()->classNames().keyString() == newClassString)
            return;
        auto shouldFoldCase = document().inQuirksMode() ? SpaceSplitString::ShouldFoldCase::Yes : SpaceSplitString::ShouldFoldCase::No;
        SpaceSplitString newClassNames(newClassString, shouldFoldCase);
        if (!newClassNames.isEmpty() && newClassNames.keyString() != newClassString)
            m_elementData->setIdOrClassMayBeFoldedForQuirksMode(true);
        protect(m_elementData)->setClassNames(WTF::move(newClassNames));
        return;
    }

    auto shouldFoldCase = document().inQuirksMode() ? SpaceSplitString::ShouldFoldCase::Yes : SpaceSplitString::ShouldFoldCase::No;
    SpaceSplitString newClassNames(newClassString, shouldFoldCase);
    Style::ClassChangeInvalidation styleInvalidation(*this, elementData()->classNames(), newClassNames);
    protect(document())->invalidateQuerySelectorResultsForClassAttributeChange(*this, elementData()->classNames(), newClassNames);
    if (!newClassNames.isEmpty() && newClassNames.keyString() != newClassString)
        m_elementData->setIdOrClassMayBeFoldedForQuirksMode(true);
    protect(m_elementData)->setClassNames(WTF::move(newClassNames));
}

void Element::partAttributeChanged(const AtomString& newValue)
{
    SpaceSplitString newParts(newValue, SpaceSplitString::ShouldFoldCase::No);
    if (!newParts.isEmpty() || !partNames().isEmpty())
        ensureElementRareData().setPartNames(WTF::move(newParts));

    if (hasRareData()) {
        if (auto* partList = elementRareData()->partList())
            partList->associatedAttributeValueChanged();
    }

    if (needsStyleInvalidation() && isInShadowTree())
        invalidateStyle();
}

URL Element::absoluteLinkURL() const
{
    if (!isLink())
        return URL();

    AtomString linkAttribute;
    if (hasTagName(SVGNames::aTag))
        linkAttribute = getAttribute(SVGNames::hrefAttr, XLinkNames::hrefAttr);
    else
        linkAttribute = getAttribute(HTMLNames::hrefAttr);

    if (linkAttribute.isEmpty())
        return URL();

    return protect(document())->encodingParseURL(linkAttribute);
}

void Element::setIsLink(bool flag)
{
    if (isLink() == flag)
        return;
    Style::PseudoClassChangeInvalidation styleInvalidation(*this, {
        { CSSSelector::PseudoClass::AnyLink, flag },
        { CSSSelector::PseudoClass::Link, flag }
    });
    setStateFlag(StateFlag::IsLink, flag);
}

#if ENABLE(TWO_PHASE_CLICKS)

bool Element::allowsDoubleTapGesture() const
{
    if (renderStyle() && !renderStyle()->touchAction().isAuto())
        return false;

    RefPtr parent = parentElement();
    return !parent || parent->allowsDoubleTapGesture();
}

#endif

Style::Resolver& Element::styleResolver()
{
    if (RefPtr shadowRoot = containingShadowRoot())
        return protect(shadowRoot->styleScope())->resolver();

    return protect(document().styleScope())->resolver();
}

Style::UnadjustedStyle Element::resolveStyle(const Style::ResolutionContext& resolutionContext)
{
    return protect(styleResolver())->unadjustedStyleForElement(*this, resolutionContext);
}

void Element::invalidateStyle()
{
    Node::invalidateStyle(Style::Validity::ElementInvalid);
}

void Element::invalidateStyleAndLayerComposition()
{
    Node::invalidateStyle(Style::Validity::ElementInvalid, Style::InvalidationMode::RecompositeLayer);
}

void Element::invalidateStyleForSubtree()
{
    Node::invalidateStyle(Style::Validity::SubtreeInvalid);
}

void Element::invalidateStyleAndRenderersForSubtree()
{
    Node::invalidateStyle(Style::Validity::SubtreeInvalid, Style::InvalidationMode::RebuildRenderer);
}

void Element::invalidateStyleAndRenderersAfterSlotReassignment()
{
    // The ancestors on the new composed tree path need marking even if the element is already invalid.
    Node::invalidateStyle(Style::Validity::SubtreeInvalid, Style::InvalidationMode::InsertedIntoAncestor);
}

void Element::invalidateRenderer()
{
    Node::invalidateStyle(Style::Validity::Valid, Style::InvalidationMode::RebuildRenderer);
}

void Element::invalidateStyleForAnimation()
{
    ASSERT(!document().inStyleRecalc());
    Node::invalidateStyle(Style::Validity::AnimationInvalid);
}

void Element::invalidateForQueryContainerChange()
{
    // Called when a query container's evaluated state (size or scroll-state) changes, so that
    // container-query-dependent style in the subtree is recomputed.
    // FIXME: Ideally we would just recompute things that are actually affected by containers queries within the subtree.
    Node::invalidateStyle(Style::Validity::SubtreeInvalid);
    setStateFlag(StateFlag::NeedsUpdateQueryContainerDependentStyle);
}

void Element::invalidateForAnchorRectChange()
{
    Node::invalidateStyle(Style::Validity::ElementInvalid);
}

void Element::invalidateForResumingQueryContainerResolution()
{
    setChildNeedsStyleRecalc();
    markAncestorsForInvalidatedStyle();
}

void Element::invalidateForResumingAnchorPositionedElementResolution()
{
    invalidateStyle();
    markAncestorsForInvalidatedStyle();
}

bool Element::needsUpdateQueryContainerDependentStyle() const
{
    return hasStateFlag(StateFlag::NeedsUpdateQueryContainerDependentStyle);
}

void Element::clearNeedsUpdateQueryContainerDependentStyle()
{
    clearStateFlag(StateFlag::NeedsUpdateQueryContainerDependentStyle);
}

void Element::invalidateEventListenerRegions()
{
    // Event listener region is updated via style update.
    invalidateStyle();
}

bool Element::hasDisplayContents() const
{
    if (!hasRareData())
        return false;
    auto* style = elementRareData()->displayContentsOrNoneStyle();
    return style && style->display() == Style::DisplayType::Contents;
}

bool Element::hasDisplayNone() const
{
    if (!hasRareData())
        return false;
    auto* style = elementRareData()->displayContentsOrNoneStyle();
    return style && style->display() == Style::DisplayType::None;
}

bool Element::computedStyleIsDisplayNone()
{
    CheckedPtr style = computedStyle();
    return style && style->display() == Style::DisplayType::None;
}

void Element::storeDisplayContentsOrNoneStyle(std::unique_ptr<Style::ComputedStyle> style)
{
    // This is used by RenderTreeUpdater to store the style for Elements with display:{contents|none}, and for
    // renderer-less Elements that still need it (see renderOrDisplayContentsStyle()).
    // Normally style is held in renderers but display:contents doesn't generate one.
    // This is kept distinct from ElementRareData::computedStyle() which can update outside style resolution.
    // This way renderOrDisplayContentsStyle() always returns consistent styles matching the rendering state.
    ASSERT(style);
    ASSERT(!renderer() || isPseudoElement());
    ensureElementRareData().setDisplayContentsOrNoneStyle(WTF::move(style));
}

void Element::clearDisplayContentsOrNoneStyle()
{
    if (!hasRareData())
        return;
    elementRareData()->setDisplayContentsOrNoneStyle(nullptr);
}

// Returns true is the given attribute is an event handler.
// We consider an event handler any attribute that begins with "on".
// It is a simple solution that has the advantage of not requiring any
// code or configuration change if a new event handler is defined.

bool Element::isEventHandlerAttribute(const Attribute& attribute) const
{
    return attribute.name().namespaceURI().isNull() && attribute.name().localName().startsWith("on"_s);
}

bool Element::attributeContainsJavaScriptURL(const Attribute& attribute) const
{
    return isURLAttribute(attribute) && WTF::isValidJavaScriptURL(attribute.value());
}

void Element::stripScriptingAttributes(Vector<Attribute>& attributeVector) const
{
    attributeVector.removeAllMatching([this](auto& attribute) -> bool {
        return this->isEventHandlerAttribute(attribute)
            || this->attributeContainsJavaScriptURL(attribute)
            || this->isHTMLContentAttribute(attribute);
    });
}

void Element::parserSetAttributes(std::span<const Attribute> attributes, AttributeModificationReason reason)
{
    ASSERT(!isConnected());
    ASSERT(!parentNode());
    ASSERT(!m_elementData);

    if (attributes.size()) {
        if (auto* sharedObjectPool = document().sharedObjectPool())
            m_elementData = sharedObjectPool->cachedShareableElementDataWithAttributes(attributes);
        else
            m_elementData = ShareableElementData::createWithAttributes(attributes);
    }

    if (auto* inputElement = dynamicDowncast<HTMLInputElement>(*this)) {
        DelayedUpdateValidityScope delayedUpdateValidityScope(*inputElement);
        inputElement->initializeInputTypeAfterParsingOrCloning();
    }

    // Use attributes instead of m_elementData because attributeChanged might modify m_elementData.
    for (const auto& attribute : attributes)
        parserNotifyAttributeAdded(attribute.name(), attribute.value(), reason);

    if (!attributes.empty())
        document().incDOMTreeVersion();
}

void Element::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    ASSERT_WITH_SECURITY_IMPLICATION(&document() == &newDocument);

    if (oldDocument.inQuirksMode() != document().inQuirksMode() && idOrClassMayNeedCaseFoldingUpdate()) {
        ensureUniqueElementData().setIdOrClassMayBeFoldedForQuirksMode(false);
        // ElementData::m_classNames or ElementData::m_idForStyleResolution need to be updated with the right case.
        if (hasID())
            notifyAttributeChanged(idAttr, nullAtom(), getIdAttribute());
        if (hasClass())
            notifyAttributeChanged(classAttr, nullAtom(), getAttribute(classAttr));
    }

    if (isDefinedCustomElement()) [[unlikely]]
        CustomElementReactionQueue::enqueueAdoptedCallbackIfNeeded(*this, oldDocument, newDocument);

    if (auto* observerData = intersectionObserverDataIfExists()) {
        for (const auto& weakObserver : observerData->observers) {
            Ref observer = *weakObserver;
            if (observer->hasObservationTargets()) {
                oldDocument.removeIntersectionObserver(observer);
                newDocument.addIntersectionObserver(observer);
            }
        }
    }

    if (hasLangAttrKnownToMatchDocumentElement()) {
        oldDocument.removeElementWithLangAttrMatchingDocumentElement(*this);
        setEffectiveLangKnownToMatchDocumentElement(false);
    }

    updateEffectiveLangState();
}

static bool isUnchangedByASCIILowercasing(char16_t character)
{
    return !isASCIIUpper(character);
}

bool Element::idOrClassMayNeedCaseFoldingUpdate() const
{
    if (!elementData())
        return false;
    if (!document().inQuirksMode())
        return elementData()->idOrClassMayBeFoldedForQuirksMode();
    // The class attribute can lag behind an SVG className change.
    if (elementData()->animatedSVGAttributesAreDirty())
        return true;
    return (hasID() && !getIdAttribute().string().containsOnly<isUnchangedByASCIILowercasing>())
        || (hasClass() && !attributeWithoutSynchronization(classAttr).string().containsOnly<isUnchangedByASCIILowercasing>());
}

bool Element::hasValidTextDirectionState() const
{
    return elementHasValidTextDirectionState(*this);
}

bool Element::hasAutoTextDirectionState() const
{
    return elementHasAutoTextDirectionState(*this);
}

void Element::updateEffectiveTextDirection()
{
    auto textDirectionState = elementTextDirectionState(*this);
    updateEffectiveTextDirectionState(*this, textDirectionState);
}

void Element::updateEffectiveTextDirectionIfNeeded()
{
    if (selfOrPrecedingNodesAffectDirAuto()) [[unlikely]] {
        updateEffectiveTextDirection();
        return;
    }

    RefPtr parent = parentOrShadowHostElement();
    if (!(parent && parent->usesEffectiveTextDirection()))
        return;

    if (hasAttributeWithoutSynchronization(HTMLNames::dirAttr) || shadowRoot()) {
        updateEffectiveTextDirection();
        return;
    }

    if (auto* input = dynamicDowncast<HTMLInputElement>(*this); input && input->isTelephoneField()) {
        updateEffectiveTextDirection();
        return;
    }

    setUsesEffectiveTextDirection(parent->usesEffectiveTextDirection());
    setEffectiveTextDirection(parent->effectiveTextDirection());
}

void Element::dirAttributeChanged(const AtomString& newValue)
{
    auto textDirectionState = parseTextDirectionState(newValue);
    textDirectionStateChanged(*this, textDirectionState);
}

void Element::updateEffectiveLangStateFromParent()
{
    ASSERT(!hasLanguageAttribute());
    ASSERT(parentNode() != &document());

    RefPtr parent = parentOrShadowHostElement();

    if (!parent || parent == document().documentElement()) {
        setEffectiveLangKnownToMatchDocumentElement(parent.get());
        if (hasRareData())
            elementRareData()->setEffectiveLang(nullAtom());
        return;
    }

    setEffectiveLangKnownToMatchDocumentElement(parent->effectiveLangKnownToMatchDocumentElement());
    if (parent->hasRareData()) [[unlikely]] {
        if (!parent->elementRareData()->effectiveLang().isNull()) {
            ensureElementRareData().setEffectiveLang(parent->elementRareData()->effectiveLang());
            return;
        }
    }
    if (hasRareData())
        elementRareData()->setEffectiveLang(nullAtom());
}

void Element::updateEffectiveLangState()
{
    auto& lang = langFromAttribute();
    if (!lang) {
        updateEffectiveLangStateFromParent();
        return;
    }

    if (lang == document().effectiveDocumentElementLanguage()) {
        if (hasRareData())
            elementRareData()->setEffectiveLang(nullAtom());
        protect(document())->addElementWithLangAttrMatchingDocumentElement(*this);
        setEffectiveLangKnownToMatchDocumentElement(true);
        return;
    }

    if (hasLangAttrKnownToMatchDocumentElement())
        protect(document())->removeElementWithLangAttrMatchingDocumentElement(*this);

    setEffectiveLangKnownToMatchDocumentElement(false);
    ensureElementRareData().setEffectiveLang(lang);
}

void Element::updateIsInSelectOrDataListSubtree()
{
    auto* parent = parentElement();
    setStateFlag(StateFlag::IsInSelectOrDataListSubtree, (parent && parent->isInSelectOrDataListSubtree()) || isAnyOf<HTMLSelectElement, HTMLDataListElement>(*this));
}

void Element::notifyDescendantsChanged()
{
    for (RefPtr element = this; element && element->isInSelectOrDataListSubtree(); element = element->parentElement())
        element->descendantsChanged();
}

bool Element::hasAttributes() const
{
    synchronizeAllAttributes();
    return elementData() && elementData()->length();
}

bool Element::hasEquivalentAttributes(const Element& other) const
{
    synchronizeAllAttributes();
    other.synchronizeAllAttributes();
    if (elementData() == other.elementData())
        return true;
    if (elementData())
        return elementData()->isEquivalent(other.elementData());
    if (other.elementData())
        return other.elementData()->isEquivalent(elementData());
    return true;
}

String Element::nodeName() const
{
    return m_tagName.toString();
}

void Element::setPrefixForCustomElementUpgrade(const AtomString& prefix)
{
    ASSERT(!prefix.isEmpty());
    ASSERT(m_tagName.prefix().isNull());
    m_tagName.setPrefix(prefix);
}

String Element::imageSourceURL() const
{
    return attributeWithoutSynchronization(srcAttr);
}

bool Element::rendererIsNeeded(const Style::ComputedStyle& style)
{
    return style.display().doesGenerateBox();
}

RenderPtr<RenderElement> Element::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    return RenderElement::createFor(*this, WTF::move(style));
}

static void preserveCustomElementRegistryAfterLeavingTreeScope(Element& element, ContainerNode& oldParent)
{
    if (!oldParent.isInShadowTree() || element.usesNullCustomElementRegistry())
        return;
    if (RefPtr registry = oldParent.treeScope().customElementRegistry()) {
        if (registry->isScoped() && !element.usesScopedCustomElementRegistryMap() && !element.usesGlobalCustomElementRegistry()) [[unlikely]]
            CustomElementRegistry::addToScopedCustomElementRegistryMap(element, *registry);
    }
}

static void preserveCustomElementRegistryAfterEnteringTreeScope(Element& element)
{
    if (element.isInUserAgentShadowTree())
        return;
    if (element.usesScopedCustomElementRegistryMap()) {
        if (CustomElementRegistry::registryForElement(element) == element.treeScope().customElementRegistry())
            CustomElementRegistry::removeFromScopedCustomElementRegistryMap(element);
    } else if (!element.usesNullCustomElementRegistry()) {
        if (element.treeScope().customElementRegistry() != element.document().customElementRegistry()) [[unlikely]] {
            // This element was moved into a shadow tree with a different custom element registry.
            // Keep using the document's custom element registry.
            RefPtr registry = element.document().customElementRegistry();
            if (!registry)
                element.setUsesNullCustomElementRegistry();
            else if (registry->isScoped()) [[unlikely]] {
                // This happens when initialize() was called on a document without a browsing context.
                CustomElementRegistry::addToScopedCustomElementRegistryMap(element, *registry);
            } else
                element.setUsesGlobalCustomElementRegistry();
        } else if (element.usesGlobalCustomElementRegistry())
            element.resetCustomElementRegistryType();
    }
}

Node::NeedsPostConnectionSteps Element::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    ContainerNode::insertionSteps(insertionType, parentOfInsertedTree);

    if (insertionType.treeScopeChanged) {
        RefPtr<HTMLDocument> newHTMLDocument = insertionType.connectedToDocument && parentOfInsertedTree.isInDocumentTree()
            ? dynamicDowncast<HTMLDocument>(treeScope().documentScope()) : nullptr;
        addToIdAndNameMaps(protect(treeScope()), newHTMLDocument.get());

        if (parentOfInsertedTree.isInTreeScope())
            preserveCustomElementRegistryAfterEnteringTreeScope(*this);
    }

    if (insertionType.connectedToDocument) {
        if (isCustomElementUpgradeCandidate()) [[unlikely]] {
            ASSERT(isConnected());
            if (usesNullCustomElementRegistry() || !CustomElementReactionQueue::tryToUpgradeElement(*this))
                protect(document())->addCustomElementUpgradeCandidateLocalName(localName());
        }
        if (isDefinedCustomElement()) [[unlikely]]
            CustomElementReactionQueue::enqueueConnectedCallbackIfNeeded(*this);
        if (shouldAutofocus(*this)) {
            if (RefPtr topDocument = protect(document())->sameOriginTopLevelTraversable())
                topDocument->appendAutofocusCandidate(*this);
        }

        if (hasAttributesWithoutUpdate()) {
            Ref document = this->document();
            for (auto& attribute : attributes())
                document->attributeAddedToElement(attribute.name());
        }
    }

    if (parentNode() == &parentOfInsertedTree) {
        if (RefPtr shadowRoot = parentNode()->shadowRoot())
            shadowRoot->hostChildElementDidChange(*this);
    }

    updateIsInSelectOrDataListSubtree();

    if (parentNode() == &parentOfInsertedTree && is<Document>(*parentNode())) {
        clearEffectiveLangStateOnNewDocumentElement();
        protect(document())->setDocumentElementLanguage(langFromAttribute());
    } else if (!hasLanguageAttribute())
        updateEffectiveLangStateFromParent();

    if (!is<HTMLSlotElement>(*this))
        updateEffectiveTextDirectionIfNeeded();

    return NeedsPostConnectionSteps::No;
}

void Element::clearEffectiveLangStateOnNewDocumentElement()
{
    ASSERT(parentNode() == &document());

    if (hasLangAttrKnownToMatchDocumentElement())
        protect(document())->removeElementWithLangAttrMatchingDocumentElement(*this);

    setEffectiveLangKnownToMatchDocumentElement(true);

    if (hasRareData())
        elementRareData()->setEffectiveLang(nullAtom());
}

void Element::setEffectiveLangStateOnOldDocumentElement()
{
    setEffectiveLangKnownToMatchDocumentElement(false);

    if (auto& lang = langFromAttribute(); !lang.isNull() || hasRareData())
        ensureElementRareData().setEffectiveLang(lang);
}

bool Element::hasEffectiveLangState() const
{
    if (effectiveLangKnownToMatchDocumentElement())
        return true;

    if (hasRareData()) [[unlikely]]
        return !elementRareData()->effectiveLang().isNull();

    return false;
}

void Element::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    ContainerNode::removingSteps(removalType, oldParentOfRemovedTree);

    if (RefPtr<Page> page = document().page()) {
#if ENABLE(POINTER_LOCK)
        page->pointerLockController().elementWasRemoved(*this);
#endif
        page->pointerCaptureController().elementWasRemoved(*this);
#if ENABLE(WHEEL_EVENT_LATCHING)
        if (auto* scrollLatchingController = page->scrollLatchingControllerIfExists())
            scrollLatchingController->removeLatchingStateForTarget(*this);
#endif
    }

    if (removalType.treeScopeChanged) {
        Ref oldTreeScope = oldParentOfRemovedTree.treeScope();
        RefPtr<HTMLDocument> oldHTMLDocument = removalType.disconnectedFromDocument
            && oldParentOfRemovedTree.isInDocumentTree() ? dynamicDowncast<HTMLDocument>(oldTreeScope->documentScope()) : nullptr;

        removeFromIdAndNameMaps(oldTreeScope, oldHTMLDocument.get());
        preserveCustomElementRegistryAfterLeavingTreeScope(*this, oldParentOfRemovedTree);
    }

    if (removalType.disconnectedFromDocument) {
        Ref<Document> oldDocument = oldParentOfRemovedTree.treeScope().documentScope();
        ASSERT(&document() == oldDocument.ptr());

        if (lastRememberedLogicalWidth() || lastRememberedLogicalHeight()) {
            // The disconnected element could be unobserved because of other properties, here we need to make sure it is observed,
            // so that deliver could be triggered and it would clear lastRememberedSize.
            oldDocument->observeForContainIntrinsicSize(*this);
            oldDocument->resetObservationSizeForContainIntrinsicSize(*this);
        }

        oldDocument->elementDisconnectedFromDocument(*this);

        setSavedLayerScrollPosition({ });

        clearBeforePseudoElement();
        clearAfterPseudoElement();

#if ENABLE(FULLSCREEN_API)
        if (hasFullscreenFlag()) [[unlikely]]
            protect(oldDocument->fullscreen())->exitRemovedFullscreenElement(*this);
#endif

        if (isInTopLayer()) [[unlikely]]
            removeFromTopLayer();

        if (isDefinedCustomElement()) [[unlikely]]
            CustomElementReactionQueue::enqueueDisconnectedCallbackIfNeeded(*this);
    }

    if (!parentNode()) {
        if (RefPtr shadowRoot = oldParentOfRemovedTree.shadowRoot())
            shadowRoot->hostChildElementDidChange(*this);
    }

    if (isInSelectOrDataListSubtree())
        updateIsInSelectOrDataListSubtree();

    if (!parentNode()) {
        if (is<Document>(oldParentOfRemovedTree)) {
            setEffectiveLangStateOnOldDocumentElement();
            protect(document())->setDocumentElementLanguage(nullAtom());
        } else if (!hasLanguageAttribute()) {
            setEffectiveLangKnownToMatchDocumentElement(false);
            if (hasRareData())
                elementRareData()->setEffectiveLang(nullAtom());
        }
    }

    Styleable::fromElement(*this).elementWasRemoved();

    document().userActionElements().clearAllForElement(*this);

    if (usesEffectiveTextDirection()) [[unlikely]] {
        if (!hasValidTextDirectionState()) {
            if (auto* parent = parentOrShadowHostElement(); !(parent && parent->usesEffectiveTextDirection()))
                setUsesEffectiveTextDirection(false);
        }
    }
}

void Element::movingSteps(MovingType movingType, ContainerNode& oldParent)
{
    ContainerNode::movingSteps(movingType, oldParent);

    RefPtr htmlDocument = dynamicDowncast<HTMLDocument>(document());
    if (movingType.didRemoveFromOldTreeScope) {
        removeFromIdAndNameMaps(protect(oldParent.treeScope()), oldParent.isInDocumentTree() ? htmlDocument.get() : nullptr);
        preserveCustomElementRegistryAfterLeavingTreeScope(*this, oldParent);
    }
    if (movingType.didInsertIntoNewTreeScope) {
        addToIdAndNameMaps(protect(treeScope()), isInDocumentTree() ? htmlDocument.get() : nullptr);
        preserveCustomElementRegistryAfterEnteringTreeScope(*this);
    }

    if (!is<HTMLSlotElement>(*this))
        updateEffectiveTextDirectionIfNeeded();

    updateEffectiveLangState();

    updateIsInSelectOrDataListSubtree();

    if (movingType.isSubtreeRoot) {
        if (RefPtr shadowRoot = oldParent.shadowRoot())
            shadowRoot->hostChildElementDidChange(*this);
        if (RefPtr newParent = parentNode(); newParent != &oldParent) {
            if (RefPtr shadowRoot = newParent->shadowRoot())
                shadowRoot->hostChildElementDidChange(*this);
        }
    }

    if (!movingType.isSubtreeRoot || !hasFocusWithin())
        return;

    if (RefPtr oldParentElement = dynamicDowncast<Element>(oldParent))
        oldParentElement->setHasFocusWithin(false);
    for (Ref oldAncestor : composedTreeAncestors(oldParent))
        oldAncestor->setHasFocusWithin(false);

    for (Ref newAncestor : composedTreeAncestors(*this))
        newAncestor->setHasFocusWithin(true);

    // FIXME(314066): Audit removingSteps and insertionSteps and handle all internal state that needs updating here.
}

PopoverData* Element::popoverData() const
{
    return hasRareData() ? elementRareData()->popoverData() : nullptr;
}

PopoverData& Element::ensurePopoverData()
{
    ElementRareData& data = ensureElementRareData();
    if (!data.popoverData())
        data.setPopoverData(makeUnique<PopoverData>());
    return *data.popoverData();
}

void Element::clearPopoverData()
{
    if (hasRareData())
        elementRareData()->setPopoverData(nullptr);
}

Element* Element::invokedPopover() const
{
    return hasRareData() ? elementRareData()->invokedPopover() : nullptr;
}

void Element::setInvokedPopover(RefPtr<Element>&& element)
{
    auto& data = ensureElementRareData();
    data.setInvokedPopover(WTF::move(element));

    // Invalidate so isPopoverInvoker style bit gets updated.
    invalidateStyle();
}

void Element::addShadowRoot(Ref<ShadowRoot>&& newShadowRoot)
{
    ASSERT(!newShadowRoot->hasChildNodes());
    ASSERT(!shadowRoot());

    Ref shadowRoot = newShadowRoot;
    {
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        if (renderer() || hasDisplayContents())
            RenderTreeUpdater::tearDownRenderersForShadowRootInsertion(*this);

        m_shadowRoot = WTF::move(newShadowRoot);

        shadowRoot->setHost(*this);
        shadowRoot->setParentTreeScope(protect(treeScope()));

        NodeVector postInsertionNotificationTargets;
        notifyChildNodeInserted(*this, shadowRoot, postInsertionNotificationTargets);
        ASSERT_UNUSED(postInsertionNotificationTargets, postInsertionNotificationTargets.isEmpty());

        InspectorInstrumentation::didPushShadowRoot(*this, shadowRoot);

        invalidateStyleAndRenderersForSubtree();
    }

    if (shadowRoot->mode() == ShadowRootMode::UserAgent)
        didAddUserAgentShadowRoot(shadowRoot);
}

inline void Element::removeShadowRoot()
{
    RefPtr shadowRoot = this->shadowRoot();
    if (!shadowRoot) [[likely]]
        return;
    removeShadowRootSlow(*shadowRoot);
}

void Element::removeShadowRootSlow(ShadowRoot& oldRoot)
{
    ASSERT(&oldRoot == shadowRoot());

    InspectorInstrumentation::willPopShadowRoot(*this, oldRoot);
    protect(document())->adjustFocusedNodeOnNodeRemoval(oldRoot);

    ASSERT(!oldRoot.renderer());

    m_shadowRoot = nullptr;

    oldRoot.setHost(nullptr);
    oldRoot.setParentTreeScope(protect(document()));

    if (oldRoot.refCount() > 1)
        oldRoot.updateShadowIncludingRootForSubtree();
    else
        oldRoot.resetShadowIncludingRoot();
}

static bool canAttachAuthorShadowRoot(const Element& element)
{
    using namespace ElementNames;

    if (!is<HTMLElement>(element))
        return false;

    switch (element.elementName()) {
    case HTML::article:
    case HTML::aside:
    case HTML::blockquote:
    case HTML::body:
    case HTML::div:
    case HTML::footer:
    case HTML::h1:
    case HTML::h2:
    case HTML::h3:
    case HTML::h4:
    case HTML::h5:
    case HTML::h6:
    case HTML::header:
    case HTML::main:
    case HTML::nav:
    case HTML::p:
    case HTML::section:
    case HTML::span:
        return true;
    default:
        break;
    }

    if (auto localName = element.localName(); NameValidation::validateCustomElementName(localName) == CustomElementNameValidationStatus::Valid) {
        if (auto* registry = CustomElementRegistry::registryForElement(element)) {
            if (registry->isShadowDisabled(localName))
                return false;
        }

        return true;
    }

    return false;
}

ExceptionOr<ShadowRoot&> Element::attachShadow(const ShadowRootInit& init, std::optional<CustomElementRegistryKind> registryKind)
{
    if (init.mode == ShadowRootMode::UserAgent)
        return Exception { ExceptionCode::TypeError };
    if (!canAttachAuthorShadowRoot(*this))
        return Exception { ExceptionCode::NotSupportedError };
    if (RefPtr shadowRoot = this->shadowRoot()) {
        if (shadowRoot->isDeclarativeShadowRoot()) {
            if (init.mode != shadowRoot->mode())
                return Exception { ExceptionCode::NotSupportedError };
            ChildListMutationScope mutation(*shadowRoot);
            shadowRoot->removeChildren();
            shadowRoot->setIsDeclarativeShadowRoot(false);
            return *shadowRoot;
        }
        return Exception { ExceptionCode::NotSupportedError };
    }
    RefPtr<CustomElementRegistry> registry;
    if (init.customElementRegistry) {
        registry = *init.customElementRegistry;
        if (registry && !registry->isScoped() && registry != document().customElementRegistry())
            return Exception { ExceptionCode::NotSupportedError };
    } else if (registryKind != CustomElementRegistryKind::Null)
        registry = document().customElementRegistry();
    // Only declarative shadow roots pass a kind, and those with a null registry keep it null.
    auto keepsRegistryNull = registryKind == CustomElementRegistryKind::Null ? ShadowRootKeepsCustomElementRegistryNull::Yes : ShadowRootKeepsCustomElementRegistryNull::No;
    Ref shadow = ShadowRoot::create(protect(document()), init.mode, init.slotAssignment,
        init.delegatesFocus ? ShadowRootDelegatesFocus::Yes : ShadowRootDelegatesFocus::No,
        init.clonable ? ShadowRoot::Clonable::Yes : ShadowRoot::Clonable::No,
        init.serializable ? ShadowRootSerializable::Yes : ShadowRootSerializable::No,
        isPrecustomizedOrDefinedCustomElement() ? ShadowRootAvailableToElementInternals::Yes : ShadowRootAvailableToElementInternals::No,
        WTF::move(registry), keepsRegistryNull);
    shadow->setReferenceTarget(AtomString(init.referenceTarget));
    addShadowRoot(shadow.copyRef());
    return shadow.get();
}

ExceptionOr<ShadowRoot&> Element::attachDeclarativeShadow(ShadowRootMode mode, ShadowRootDelegatesFocus delegatesFocus, ShadowRootClonable clonable, ShadowRootSerializable serializable, SlotAssignmentMode slotAssignment, String&& referenceTarget, CustomElementRegistryKind registryKind)
{
    if (this->shadowRoot())
        return Exception { ExceptionCode::NotSupportedError };
    auto exceptionOrShadowRoot = attachShadow({
        mode,
        delegatesFocus == ShadowRootDelegatesFocus::Yes,
        clonable == ShadowRootClonable::Yes,
        serializable == ShadowRootSerializable::Yes,
        slotAssignment,
        std::nullopt,
        WTF::move(referenceTarget),
    }, registryKind);
    if (exceptionOrShadowRoot.hasException())
        return exceptionOrShadowRoot.releaseException();
    Ref shadowRoot = exceptionOrShadowRoot.releaseReturnValue();
    shadowRoot->setIsDeclarativeShadowRoot(true);
    shadowRoot->setIsAvailableToElementInternals(true);
    return shadowRoot.get();
}

RefPtr<ShadowRoot> Element::shadowRootForBindings(JSC::JSGlobalObject& lexicalGlobalObject) const
{
    auto* shadow = shadowRoot();
    if (!shadow)
        return nullptr;
    if (shadow->mode() == ShadowRootMode::Open)
        return shadow;
    if (downcast<JSDOMGlobalObject>(&lexicalGlobalObject)->world().shadowRootIsAlwaysOpen())
        return shadow;
    return nullptr;
}

RefPtr<ShadowRoot> Element::openOrClosedShadowRoot() const
{
    RefPtr shadow = shadowRoot();
    if (!shadow || shadow->mode() == ShadowRootMode::UserAgent)
        return nullptr;

    return shadow;
}

RefPtr<Element> Element::resolveReferenceTarget() const
{
    if (!document().settings().shadowRootReferenceTargetEnabled()) {
        return const_cast<Element*>(this);
    }

    RefPtr element = this;
    RefPtr shadow = shadowRoot();

    while (shadow && shadow->hasReferenceTarget()) {
        element = shadow->referenceTargetElement();
        shadow = element ? element->shadowRoot() : nullptr;
    }
    return const_cast<Element*>(element.get());
}

RefPtr<Element> Element::retargetReferenceTargetForBindings(RefPtr<Element> element) const
{
    if (!element)
        return nullptr;

    if (document().settings().shadowRootReferenceTargetEnabled()) {
        Ref<Node> retargeted = treeScope().retargetToScope(*element);
        return dynamicDowncast<Element>(retargeted);
    }

    return element;
}

ShadowRoot* Element::userAgentShadowRoot() const
{
    auto* root = shadowRoot();
    return root && root->mode() == ShadowRootMode::UserAgent ? root : nullptr;
}

ShadowRoot& Element::ensureUserAgentShadowRoot()
{
    if (auto* shadow = userAgentShadowRoot())
        return *shadow;
    return createUserAgentShadowRoot();
}

ShadowRoot& Element::createUserAgentShadowRoot()
{
    ASSERT(!userAgentShadowRoot());
    addShadowRoot(ShadowRoot::create(protect(document()), ShadowRootMode::UserAgent));
    return *userAgentShadowRoot();
}

inline void Node::setCustomElementState(CustomElementState state)
{
    Style::PseudoClassChangeInvalidation styleInvalidation(downcast<Element>(*this),
        CSSSelector::PseudoClass::Defined,
        state == CustomElementState::Custom || state == CustomElementState::Uncustomized
    );
    auto bitfields = rareDataBitfields();
    bitfields.customElementState = std::to_underlying(state);
    setRareDataBitfields(bitfields);
}

void Element::setIsDefinedCustomElement(JSCustomElementInterface& elementInterface)
{
    setCustomElementState(CustomElementState::Custom);
    auto& data = ensureElementRareData();
    if (!data.customElementReactionQueue())
        data.initializeCustomElementReactionQueue(makeUnique<CustomElementReactionQueue>(elementInterface));
    InspectorInstrumentation::didChangeCustomElementState(*this);
}

void Element::setIsFailedCustomElement()
{
    ASSERT(isUnknownElement());
    setIsFailedOrPrecustomizedCustomElementWithoutClearingReactionQueue();
    clearReactionQueueFromFailedCustomElement();
    ASSERT(isFailedCustomElement());
}

void Element::setIsFailedOrPrecustomizedCustomElementWithoutClearingReactionQueue()
{
    ASSERT(customElementState() == CustomElementState::Undefined);
    setCustomElementState(CustomElementState::FailedOrPrecustomized);
    InspectorInstrumentation::didChangeCustomElementState(*this);
}

void Element::clearReactionQueueFromFailedCustomElement()
{
    ASSERT(isFailedOrPrecustomizedCustomElement());
    if (hasRareData()) {
        // Clear the queue instead of deleting it since this function can be called inside CustomElementReactionQueue::invokeAll during upgrades.
        if (CheckedPtr queue = elementRareData()->customElementReactionQueue())
            queue->clear();
    }
}

void Element::setIsCustomElementUpgradeCandidate()
{
    ASSERT(customElementState() == CustomElementState::Uncustomized);
    setCustomElementState(CustomElementState::Undefined);
    InspectorInstrumentation::didChangeCustomElementState(*this);
}

void Element::enqueueToUpgrade(JSCustomElementInterface& elementInterface)
{
    ASSERT(isCustomElementUpgradeCandidate());
    auto& data = ensureElementRareData();
    bool alreadyScheduledToUpgrade = data.customElementReactionQueue();
    if (!alreadyScheduledToUpgrade)
        data.initializeCustomElementReactionQueue(makeUnique<CustomElementReactionQueue>(elementInterface));
    data.customElementReactionQueue()->enqueueElementUpgrade(*this, alreadyScheduledToUpgrade);
}

CustomElementReactionQueue* Element::reactionQueue() const
{
#if ASSERT_ENABLED
    if (isFailedOrPrecustomizedCustomElement()) {
        auto* queue = elementRareData()->customElementReactionQueue();
        ASSERT(queue);
    }
#endif
    if (!hasRareData())
        return nullptr;
    return elementRareData()->customElementReactionQueue();
}

CustomElementRegistry* Element::customElementRegistry() const
{
    return CustomElementRegistry::registryForElement(*this);
}

CustomElementDefaultARIA& Element::customElementDefaultARIA()
{
    ASSERT(isPrecustomizedOrDefinedCustomElement());
    if (!elementRareData()->customElementDefaultARIA())
        elementRareData()->initializeCustomElementDefaultARIA(makeUnique<CustomElementDefaultARIA>());
    return *elementRareData()->customElementDefaultARIA();
}

CustomElementDefaultARIA* Element::customElementDefaultARIAIfExists() const
{
    return isPrecustomizedOrDefinedCustomElement() && hasRareData() ? elementRareData()->customElementDefaultARIA() : nullptr;
}

bool Element::childTypeAllowed(NodeType type) const
{
    switch (type) {
    case NodeType::Element:
    case NodeType::Text:
    case NodeType::Comment:
    case NodeType::ProcessingInstruction:
    case NodeType::CDATASection:
        return true;
    default:
        break;
    }
    return false;
}

void Element::childrenChanged(const ChildChange& change)
{
    ContainerNode::childrenChanged(change);

    if (RefPtr shadowRoot = this->shadowRoot()) {
        switch (change.type) {
        case ChildChange::Type::ElementInserted:
        case ChildChange::Type::ElementRemoved:
        case ChildChange::Type::ElementMovedFrom:
        case ChildChange::Type::ElementMovedInto:
            // For elements, we notify shadowRoot in Element::insertionSteps, Element::removingSteps, and Element::movingSteps.
            break;
        case ChildChange::Type::AllChildrenRemoved:
        case ChildChange::Type::AllChildrenReplaced:
            shadowRoot->didRemoveAllChildrenOfShadowHost();
            break;
        case ChildChange::Type::ElementAndTextInserted:
        case ChildChange::Type::TextInserted:
        case ChildChange::Type::TextRemoved:
        case ChildChange::Type::TextChanged:
        case ChildChange::Type::TextMovedFrom:
        case ChildChange::Type::TextMovedInto:
            shadowRoot->didMutateTextNodesOfShadowHost(change.type);
            break;
        case ChildChange::Type::NonContentsChildInserted:
        case ChildChange::Type::NonContentsChildRemoved:
        case ChildChange::Type::NonContentsChildMovedFrom:
        case ChildChange::Type::NonContentsChildMovedInto:
            break;
        }
    }

    if (document().isDirAttributeDirty()) [[unlikely]] {
        if (selfOrPrecedingNodesAffectDirAuto()) {
            bool allInsertedElementsAreTreatedAsNeutralCharacter = false;
            if (change.siblingChanged && protect(change.siblingChanged)->isReplaced())
                allInsertedElementsAreTreatedAsNeutralCharacter = true;
            else if (change.insertedChildren) {
                allInsertedElementsAreTreatedAsNeutralCharacter = true;
                for (auto& child : *change.insertedChildren) {
                    if (RefPtr element = dynamicDowncast<Element>(child); !element || !element->isReplaced())
                        allInsertedElementsAreTreatedAsNeutralCharacter = false;
                }
            }
            if (!allInsertedElementsAreTreatedAsNeutralCharacter)
                updateEffectiveTextDirection();
        } else {
            // No light DOM dir=auto ancestor, but this element may be slotted
            // into a dir=auto slot whose direction depends on slotted content.
            for (Ref ancestor : composedTreeAncestors(*this)) {
                if (auto* slot = dynamicDowncast<HTMLSlotElement>(ancestor.get())) {
                    if (slot->selfOrPrecedingNodesAffectDirAuto())
                        slot->updateEffectiveTextDirection();
                    break;
                }
            }
        }
    }
}

void Element::setAttributeEventListener(const AtomString& eventType, const QualifiedName& attributeName, const AtomString& attributeValue)
{
    setAttributeEventListener(eventType, JSLazyEventListener::create(*this, attributeName, attributeValue), mainThreadNormalWorldSingleton());
}

void Element::removeAllEventListeners()
{
    ContainerNode::removeAllEventListeners();
    if (RefPtr shadowRoot = this->shadowRoot())
        shadowRoot->removeAllEventListeners();
}

void Element::finishParsingChildren()
{
    if (hasHeldBackChildrenChanged())
        parserNotifyChildrenChanged();

    setIsParsingChildrenFinished();

    Style::ChildChangeInvalidation::invalidateAfterFinishedParsingChildren(*this);
    protect(document())->processInternalResourceLinks(this);
}

static void appendAttributes(StringBuilder& builder, const Element& element)
{
    if (element.hasID())
        builder.append(" id=\'"_s, element.getIdAttribute(), '\'');

    if (element.hasClass()) {
        builder.append(" class=\'"_s);
        size_t classNamesToDump = element.classNames().size();
        constexpr size_t maxNumClassNames = 7;
        bool addEllipsis = false;
        if (classNamesToDump > maxNumClassNames) {
            classNamesToDump = maxNumClassNames;
            addEllipsis = true;
        }

        for (size_t i = 0; i < classNamesToDump; ++i) {
            if (i > 0)
                builder.append(' ');
            builder.append(element.classNames()[i]);
        }
        if (addEllipsis)
            builder.append(" ..."_s);
        builder.append('\'');
    }
}

String Element::attributesForDescription() const
{
    StringBuilder builder;
    appendAttributes(builder, *this);
    return builder.toString();
}

String Element::description() const
{
    StringBuilder builder;

    builder.append(ContainerNode::description());
    appendAttributes(builder, *this);

    return builder.toString();
}

String Element::debugDescription() const
{
    StringBuilder builder;

    builder.append(ContainerNode::debugDescription());
    appendAttributes(builder, *this);

    return builder.toString();
}

const Vector<Ref<Attr>>& Element::attrNodeList()
{
    ASSERT(hasSyntheticAttrChildNodes());
    return *attrNodeListForElement(*this);
}

void Element::attachAttributeNodeIfNeeded(Attr& attrNode)
{
    ASSERT(!attrNode.ownerElement() || attrNode.ownerElement() == this);
    if (attrNode.ownerElement() == this)
        return;

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    attrNode.attachToElement(*this);
    ensureAttrNodeListForElement(*this).append(attrNode);
}

ExceptionOr<RefPtr<Attr>> Element::setAttributeNode(Attr& attrNode)
{
    // Attr::value() will return its 'm_standaloneValue' member any time its Element is set to nullptr. We need to cache this value
    // before making changes to attrNode's Element connections.
    auto attrNodeValue = attrNode.value();

    if (protect(document().contextDocument())->requiresTrustedTypes()) {
        auto& name = attrNode.qualifiedName();
        auto type = trustedTypeForAttribute(nodeName(), name.localName().convertToASCIILowercase(), this->namespaceURI(), name.namespaceURI());
        auto compliantValue = trustedTypesCompliantAttributeValue(protect(document().contextDocument()), type.attributeType, attrNodeValue, type.sink);

        if (compliantValue.hasException())
            return compliantValue.releaseException();
        attrNodeValue = compliantValue.releaseReturnValue();
    }

    RefPtr oldAttrNode = attrIfExists(attrNode.qualifiedName());
    if (oldAttrNode.get() == &attrNode)
        return oldAttrNode;

    // InUseAttributeError: Raised if node is an Attr that is already an attribute of another Element object.
    // The DOM user must explicitly clone Attr nodes to re-use them in other elements.
    if (attrNode.ownerElement() && attrNode.ownerElement() != this)
        return Exception { ExceptionCode::InUseAttributeError };

    {
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        synchronizeAllAttributes();
    }

    Ref elementData = ensureUniqueElementData();

    auto existingAttributeIndex = elementData->findAttributeIndexByName(attrNode.qualifiedName());

    if (existingAttributeIndex == ElementData::attributeNotFound) {
        attachAttributeNodeIfNeeded(attrNode);
        setAttributeInternal(elementData->findAttributeIndexByName(attrNode.qualifiedName()), attrNode.qualifiedName(), attrNodeValue, InSynchronizationOfLazyAttribute::No);
    } else {
        const Attribute& attribute = attributeAt(existingAttributeIndex);
        if (oldAttrNode)
            detachAttrNodeFromElementWithValue(oldAttrNode.get(), attribute.value());
        else
            oldAttrNode = Attr::create(protect(document()), attrNode.qualifiedName(), attribute.value());

        attachAttributeNodeIfNeeded(attrNode);

        if (attribute.name().matches(attrNode.qualifiedName()))
            setAttributeInternal(existingAttributeIndex, attrNode.qualifiedName(), attrNodeValue, InSynchronizationOfLazyAttribute::No);
        else {
            removeAttributeInternal(existingAttributeIndex, InSynchronizationOfLazyAttribute::No);
            setAttributeInternal(ensureUniqueElementData().findAttributeIndexByName(attrNode.qualifiedName()), attrNode.qualifiedName(), attrNodeValue, InSynchronizationOfLazyAttribute::No);
        }
    }

    return oldAttrNode;
}

ExceptionOr<RefPtr<Attr>> Element::setAttributeNodeNS(Attr& attrNode)
{
    // Attr::value() will return its 'm_standaloneValue' member any time its Element is set to nullptr. We need to cache this value
    // before making changes to attrNode's Element connections.
    auto attrNodeValue = attrNode.value();

    if (protect(document().contextDocument())->requiresTrustedTypes()) {
        auto& name = attrNode.qualifiedName();
        auto type = trustedTypeForAttribute(nodeName(), name.localName(), this->namespaceURI(), name.namespaceURI());
        auto compliantValue = trustedTypesCompliantAttributeValue(protect(document().contextDocument()), type.attributeType, attrNodeValue, type.sink);

        if (compliantValue.hasException())
            return compliantValue.releaseException();
        attrNodeValue = compliantValue.releaseReturnValue();

        if (!type.attributeType.isNull() && attrNode.ownerElement() && attrNode.ownerElement() != this)
            return Exception { ExceptionCode::InUseAttributeError };
    }

    RefPtr oldAttrNode = attrIfExists(attrNode.qualifiedName());
    if (oldAttrNode == &attrNode)
        return oldAttrNode;

    // InUseAttributeError: Raised if node is an Attr that is already an attribute of another Element object.
    // The DOM user must explicitly clone Attr nodes to re-use them in other elements.
    if (attrNode.ownerElement() && attrNode.ownerElement() != this)
        return Exception { ExceptionCode::InUseAttributeError };

    unsigned index = 0;

    {
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        synchronizeAllAttributes();
        Ref elementData = ensureUniqueElementData();

        index = elementData->findAttributeIndexByName(attrNode.qualifiedName());

        if (index != ElementData::attributeNotFound) {
            if (oldAttrNode)
                detachAttrNodeFromElementWithValue(oldAttrNode.get(), elementData->attributeAt(index).value());
            else
                oldAttrNode = Attr::create(protect(document()), attrNode.qualifiedName(), elementData->attributeAt(index).value());
        }
    }

    attachAttributeNodeIfNeeded(attrNode);
    setAttributeInternal(index, attrNode.qualifiedName(), attrNodeValue, InSynchronizationOfLazyAttribute::No);

    return oldAttrNode;
}

ExceptionOr<Ref<Attr>> Element::removeAttributeNode(Attr& attr)
{
    if (attr.ownerElement() != this)
        return Exception { ExceptionCode::NotFoundError };

    ASSERT(&document() == &attr.document());

    synchronizeAllAttributes();

    if (!m_elementData)
        return Exception { ExceptionCode::NotFoundError };

    auto existingAttributeIndex = m_elementData->findAttributeIndexByName(attr.qualifiedName());
    if (existingAttributeIndex == ElementData::attributeNotFound)
        return Exception { ExceptionCode::NotFoundError };

    Ref oldAttrNode { attr };

    detachAttrNodeFromElementWithValue(oldAttrNode.ptr(), m_elementData->attributeAt(existingAttributeIndex).value());
    removeAttributeInternal(existingAttributeIndex, InSynchronizationOfLazyAttribute::No);

    return oldAttrNode;
}

ExceptionOr<void> Element::setAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, const AtomString& value)
{
    return setAttributeNS(namespaceURI, qualifiedName, TrustedTypeOrString { value });
}

ExceptionOr<void> Element::setAttributeNS(const AtomString& namespaceURI, const AtomString& qualifiedName, const TrustedTypeOrString& value)
{
    auto parseResult = NameValidation::parseQualifiedAttributeName(namespaceURI, qualifiedName);
    if (parseResult.hasException())
        return parseResult.releaseException();
    QualifiedName parsedAttributeName { parseResult.releaseReturnValue() };
    if (!NameValidation::hasValidNamespaceForAttributes(parsedAttributeName))
        return Exception { ExceptionCode::NamespaceError };
    if (!document().settings().trustedTypesEnabled())
        setAttribute(parsedAttributeName, std::get<AtomString>(value));
    else {
        AttributeTypeAndSink type;
        if (protect(document().contextDocument())->requiresTrustedTypes())
            type = trustedTypeForAttribute(nodeName(), parsedAttributeName.localName(), this->namespaceURI(), parsedAttributeName.namespaceURI());
        auto compliantValue = trustedTypesCompliantAttributeValue(protect(document().contextDocument()), type.attributeType, value, type.sink);

        if (compliantValue.hasException())
            return compliantValue.releaseException();

        setAttribute(parsedAttributeName, compliantValue.releaseReturnValue());
    }

    return { };
}

void Element::removeAttributeInternal(unsigned index, InSynchronizationOfLazyAttribute inSynchronizationOfLazyAttribute)
{
    ASSERT_WITH_SECURITY_IMPLICATION(index < attributeCount());

    Ref<UniqueElementData> elementData = ensureUniqueElementData();

    QualifiedName name = elementData->attributeAt(index).name();
    AtomString valueBeingRemoved = elementData->attributeAt(index).value();

    if (RefPtr attrNode = attrIfExists(name))
        detachAttrNodeFromElementWithValue(attrNode.get(), elementData->attributeAt(index).value());

    if (inSynchronizationOfLazyAttribute == InSynchronizationOfLazyAttribute::Yes) {
        elementData->removeAttributeAt(index);
        return;
    }

    ASSERT(!valueBeingRemoved.isNull());
    willModifyAttribute(name, valueBeingRemoved, nullAtom());
    {
        Style::AttributeChangeInvalidation styleInvalidation(*this, name, valueBeingRemoved, nullAtom());
        elementData->removeAttributeAt(index);
    }

    didRemoveAttribute(name, valueBeingRemoved);
}

void Element::addAttributeInternal(const QualifiedName& name, const AtomString& value, InSynchronizationOfLazyAttribute inSynchronizationOfLazyAttribute)
{
    if (inSynchronizationOfLazyAttribute == InSynchronizationOfLazyAttribute::Yes) {
        protect(ensureUniqueElementData())->addAttribute(name, value);
        return;
    }

    willModifyAttribute(name, nullAtom(), value);
    {
        Style::AttributeChangeInvalidation styleInvalidation(*this, name, nullAtom(), value);
        protect(ensureUniqueElementData())->addAttribute(name, value);
    }
    didAddAttribute(name, value);
}

bool Element::removeAttribute(const AtomString& qualifiedName)
{
    if (!elementData())
        return false;

    AtomString caseAdjustedQualifiedName = shouldIgnoreAttributeCase(*this) ? qualifiedName.convertToASCIILowercase() : qualifiedName;
    unsigned index = elementData()->findAttributeIndexByName(caseAdjustedQualifiedName, false);
    if (index == ElementData::attributeNotFound) {
        // FIXME: Should this be a hasTagName(styleAttr) check to also enforce the namespace?
        if (styleAttr->hasLocalName(caseAdjustedQualifiedName)) [[unlikely]] {
            if (elementData()->styleAttributeIsDirty()) {
                if (auto* styledElement = dynamicDowncast<StyledElement>(*this))
                    styledElement->removeAllInlineStyleProperties();
            }
        }
        return false;
    }

    removeAttributeInternal(index, InSynchronizationOfLazyAttribute::No);
    return true;
}

bool Element::removeAttributeNS(const AtomString& namespaceURI, const AtomString& localName)
{
    return removeAttribute(QualifiedName(nullAtom(), localName, namespaceURI));
}

RefPtr<Attr> Element::getAttributeNode(const AtomString& qualifiedName)
{
    if (!elementData())
        return nullptr;
    synchronizeAttribute(qualifiedName);
    const Attribute* attribute = elementData()->findAttributeByName(qualifiedName, shouldIgnoreAttributeCase(*this));
    if (!attribute)
        return nullptr;
    return ensureAttr(attribute->name());
}

RefPtr<Attr> Element::getAttributeNodeNS(const AtomString& namespaceURI, const AtomString& localName)
{
    if (!elementData())
        return nullptr;
    QualifiedName qName(nullAtom(), localName, namespaceURI);
    synchronizeAttribute(qName);
    const Attribute* attribute = elementData()->findAttributeByName(qName);
    if (!attribute)
        return nullptr;
    return ensureAttr(attribute->name());
}

bool Element::hasAttribute(const AtomString& qualifiedName) const
{
    if (!elementData())
        return false;
    synchronizeAttribute(qualifiedName);
    return elementData()->findAttributeByName(qualifiedName, shouldIgnoreAttributeCase(*this));
}

bool Element::hasAttributeNS(const AtomString& namespaceURI, const AtomString& localName) const
{
    if (!elementData())
        return false;
    QualifiedName qName(nullAtom(), localName, namespaceURI);
    synchronizeAttribute(qName);
    return elementData()->findAttributeByName(qName);
}

static RefPtr<ShadowRoot> shadowRootWithDelegatesFocus(const Element& element)
{
    if (auto* root = element.shadowRoot()) {
        if (root->delegatesFocus())
            return root;
    }
    return nullptr;
}

static bool isProgramaticallyFocusable(Element& element)
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (shadowRootWithDelegatesFocus(element))
        return false;

    // If the stylesheets have already been loaded we can reliably check isFocusable.
    // If not, we continue and set the focused node on the focus controller below so that it can be updated soon after attach.
    if (element.document().haveStylesheetsLoaded()) {
        if (!element.isFocusable())
            return false;
    }
    return element.supportsFocus();
}

// https://html.spec.whatwg.org/multipage/interaction.html#autofocus-delegate
static RefPtr<Element> autoFocusDelegate(ContainerNode& target, FocusTrigger trigger)
{
    if (auto* root = target.shadowRoot(); root && !root->delegatesFocus())
        return nullptr;

    for (Ref element : descendantsOfType<Element>(target)) {
        if (!element->hasAttributeWithoutSynchronization(HTMLNames::autofocusAttr))
            continue;
        if (auto root = shadowRootWithDelegatesFocus(element)) {
            if (RefPtr target = Element::findFocusDelegateForTarget(*root, trigger))
                return target;
        }
        switch (trigger) {
        case FocusTrigger::Click:
            if (element->isMouseFocusable())
                return element;
            break;
        case FocusTrigger::Other:
        case FocusTrigger::Bindings:
            if (isProgramaticallyFocusable(element))
                return element;
            break;
        }
    }
    return nullptr;
}

// https://html.spec.whatwg.org/multipage/interaction.html#focus-delegate
RefPtr<Element> Element::findFocusDelegateForTarget(ContainerNode& target, FocusTrigger trigger)
{
    if (auto* root = target.shadowRoot(); root && !root->delegatesFocus())
        return nullptr;
    if (RefPtr element = autoFocusDelegate(target, trigger))
        return element;
    for (Ref element : descendantsOfType<Element>(target)) {
        if (is<HTMLDialogElement>(&target) && element->isKeyboardFocusable({ }))
            return element;

        switch (trigger) {
        case FocusTrigger::Click:
            if (element->isMouseFocusable())
                return element;
            break;
        case FocusTrigger::Other:
        case FocusTrigger::Bindings:
            if (isProgramaticallyFocusable(element))
                return element;
            break;
        }
        if (RefPtr root = shadowRootWithDelegatesFocus(element)) {
            if (RefPtr target = findFocusDelegateForTarget(*root, trigger))
                return target;
        }
    }
    return nullptr;
}

// https://html.spec.whatwg.org/multipage/interaction.html#autofocus-delegate
RefPtr<Element> Element::findAutofocusDelegate(FocusTrigger trigger)
{
    return autoFocusDelegate(*this, trigger);
}

// https://html.spec.whatwg.org/multipage/interaction.html#focus-delegate
RefPtr<Element> Element::findFocusDelegate(FocusTrigger trigger)
{
    return findFocusDelegateForTarget(*this, trigger);
}

void Element::focus(const FocusOptions& options)
{
    if (!isConnected())
        return;

    Ref document { this->document() };
    if (document->focusedElement() == this) {
        if (RefPtr page = document->page())
            page->chrome().client().elementDidRefocus(*this, options);
        return;
    }

    RefPtr newTarget { this };

    // If we don't have renderer yet, isFocusable will compute it without style update.
    // FIXME: Expand it to avoid style update in all cases.
    if (renderer() && document->haveStylesheetsLoaded())
        document->updateStyleIfNeeded();

    if (&newTarget->document() != document.ptr())
        return;

    if (RefPtr root = shadowRootWithDelegatesFocus(*this)) {
        RefPtr currentlyFocusedElement = document->focusedElement();
        if (root->isShadowIncludingInclusiveAncestorOf(currentlyFocusedElement.get())) {
            if (RefPtr page = document->page())
                page->chrome().client().elementDidRefocus(*currentlyFocusedElement, options);
            return;
        }

        newTarget = findFocusDelegateForTarget(*root, options.trigger);
        if (!newTarget)
            return;
    } else if (!isProgramaticallyFocusable(*newTarget)) {
        if (this == document->documentElement())
            document->setFocusedElement(nullptr);
        return;
    }

    if (RefPtr page = document->page()) {
        Ref frame = *document->frame();
        if (!frame->hasHadUserInteraction() && !UserGestureIndicator::processingUserGesture() && !frame->isMainFrame() && !protect(document->topOrigin())->isSameOriginDomain(protect(document->securityOrigin())))
            return;

        FocusOptions optionsWithVisibility = options;
        if (options.focusVisible)
            optionsWithVisibility.visibility = *options.focusVisible ? FocusVisibility::Visible : FocusVisibility::ForceInvisible;
        else if (options.trigger == FocusTrigger::Bindings && document->wasLastFocusByClick())
            optionsWithVisibility.visibility = FocusVisibility::Invisible;
        else if (options.trigger != FocusTrigger::Click)
            optionsWithVisibility.visibility = FocusVisibility::Visible;

        // Focus and change event handlers can cause us to lose our last ref.
        // If a focus event handler changes the focus to a different node it
        // does not make sense to continue and update appearence.
        if (!page->focusController().setFocusedElement(newTarget.get(), frame.ptr(), optionsWithVisibility))
            return;
    }

    newTarget->findTargetAndUpdateFocusAppearance(options.selectionRestorationMode, options.preventScroll ? SelectionRevealMode::DoNotReveal : SelectionRevealMode::Reveal);
}

void Element::focusForBindings(FocusOptions&& options)
{
    options.trigger = FocusTrigger::Bindings;
    focus(WTF::move(options));
}

void Element::findTargetAndUpdateFocusAppearance(SelectionRestorationMode selectionMode, SelectionRevealMode revealMode)
{
#if PLATFORM(IOS_FAMILY)
    // Focusing a form element triggers animation in UIKit to scroll to the right position.
    // Calling updateFocusAppearance() would generate an unnecessary call to ScrollView::setScrollPosition(),
    // which would jump us around during this animation. See <rdar://problem/6699741>.
    if (revealMode == SelectionRevealMode::Reveal && is<HTMLFormControlElement>(*this))
        revealMode = SelectionRevealMode::RevealUpToMainFrame;
#endif

    RefPtr target = focusAppearanceUpdateTarget();
    if (!target)
        return;

    target->updateFocusAppearance(selectionMode, revealMode);
}

// https://html.spec.whatwg.org/#focus-processing-model
RefPtr<Element> Element::focusAppearanceUpdateTarget()
{
    return this;
}

void Element::updateFocusAppearance(SelectionRestorationMode, SelectionRevealMode revealMode)
{
    if (isRootEditableElement()) {
        // Keep frame alive in this method, since setSelection() may release the last reference to |frame|.
        RefPtr frame { document().frame() };
        if (!frame)
            return;

        CheckedRef selection = frame->selection();
        // When focusing an editable element in an iframe, don't reset the selection if it already contains a selection.
        if (this == selection->selection().rootEditableElement()) {
            selection->revealSelection();
            return;
        }

        // FIXME: We should restore the previous selection if there is one.
        VisibleSelection newSelection = VisibleSelection(firstPositionInOrBeforeNode(this));
        
        if (selection->shouldChangeSelection(newSelection)) {
            selection->setSelection(newSelection, FrameSelection::defaultSetSelectionOptions(), Element::defaultFocusTextStateChangeIntent());
            selection->revealSelection({ revealMode });
            return;
        }
    }

    if (RefPtr view = document().view())
        view->scheduleScrollToFocusedElement(revealMode);
}

void Element::blur()
{
    if (treeScope().focusedElementInScope() == this) {
        if (RefPtr frame = document().frame())
            protect(frame->page()->focusController())->setFocusedElement(nullptr, frame.get());
        else
            protect(document())->setFocusedElement(nullptr);
    }
}

void Element::runFocusingStepsForAutofocus()
{
    focus();
}

void Element::dispatchFocusInEventIfNeeded(RefPtr<Element>&& oldFocusedElement)
{
    Ref document = this->document();
    if (!document->hasListenerType(Document::ListenerType::FocusIn))
        return;
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    dispatchScopedEvent(FocusEvent::create(eventNames().focusinEvent, Event::CanBubble::Yes, Event::IsCancelable::No, document->windowProxy(), 0, WTF::move(oldFocusedElement)));
}

void Element::dispatchFocusOutEventIfNeeded(RefPtr<Element>&& newFocusedElement)
{
    Ref document = this->document();
    if (!document->hasListenerType(Document::ListenerType::FocusOut))
        return;
    RELEASE_ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isScriptAllowed());
    dispatchScopedEvent(FocusEvent::create(eventNames().focusoutEvent, Event::CanBubble::Yes, Event::IsCancelable::No, document->windowProxy(), 0, WTF::move(newFocusedElement)));
}

void Element::dispatchFocusEvent(RefPtr<Element>&& oldFocusedElement, const FocusOptions& options)
{
#if PLATFORM(COCOA)
    static bool dispatchEventBeforeNotifyingClient = WTF::linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DispatchFocusEventBeforeNotifyingClient);
#else
    static bool dispatchEventBeforeNotifyingClient = false;
#endif

    auto dispatchEvent = [&](Element& element) {
        Ref beforefocusEvent = Event::create(eventNames().webkitbeforefocusEvent, Event::CanBubble::Yes, Event::IsCancelable::No, Event::IsComposed::Yes);
        beforefocusEvent->setIsAutofillEvent();
        element.dispatchEvent(beforefocusEvent);
        element.dispatchEvent(FocusEvent::create(eventNames().focusEvent, Event::CanBubble::No, Event::IsCancelable::No, document().windowProxy(), 0, WTF::move(oldFocusedElement)));
    };
    if (dispatchEventBeforeNotifyingClient)
        dispatchEvent(*this);

    if (RefPtr page = document().page(); page && document().focusedElement() == this)
        page->chrome().client().elementDidFocus(*this, options);

    if (!dispatchEventBeforeNotifyingClient)
        dispatchEvent(*this);
}

void Element::dispatchBlurEvent(RefPtr<Element>&& newFocusedElement)
{
    Ref beforeblurEvent = Event::create(eventNames().webkitbeforeblurEvent, Event::CanBubble::Yes, Event::IsCancelable::No, Event::IsComposed::Yes);
    beforeblurEvent->setIsAutofillEvent();
    dispatchEvent(beforeblurEvent);

    dispatchEvent(FocusEvent::create(eventNames().blurEvent, Event::CanBubble::No, Event::IsCancelable::No, document().windowProxy(), 0, WTF::move(newFocusedElement)));
    if (RefPtr page = document().page())
        page->chrome().client().elementDidBlur(*this);
}

void Element::enqueueFocusedElementDisconnectedEvent()
{
    queueTaskKeepingNodeAlive(*this, TaskSource::DOMManipulation, [](auto& element) {
        Ref event = FocusEvent::create(eventNames().webkitfocusedelementdisconnectedEvent, Event::CanBubble::No, Event::IsCancelable::No, element.document().windowProxy(), 0, nullptr);
        event->setIsAutofillEvent();
        element.dispatchEvent(event);
    });
}

void Element::dispatchWebKitImageReadyEventForTesting()
{
    if (document().settings().webkitImageReadyEventEnabled())
        dispatchEvent(Event::create("webkitImageFrameReady"_s, Event::CanBubble::Yes, Event::IsCancelable::Yes));
}

bool Element::dispatchMouseForceWillBegin()
{
    if (!document().hasListenerType(Document::ListenerType::ForceWillBegin))
        return false;

    RefPtr frame = document().frame();
    if (!frame)
        return false;

    PlatformMouseEvent platformMouseEvent { frame->eventHandler().lastKnownMousePosition(), frame->eventHandler().lastKnownMouseGlobalPosition(), std::unexpected { MouseButtonState::None }, PlatformEvent::Type::NoType, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default };
    auto mouseForceWillBeginEvent = MouseEvent::create(eventNames().webkitmouseforcewillbeginEvent, document().windowProxy(), platformMouseEvent, { }, { }, 0, nullptr);
    mouseForceWillBeginEvent->setTarget(Ref { *this });
    dispatchEvent(mouseForceWillBeginEvent);

    if (mouseForceWillBeginEvent->defaultHandled() || mouseForceWillBeginEvent->defaultPrevented())
        return true;

    return false;
}

void Element::enqueueSecurityPolicyViolationEvent(SecurityPolicyViolationEventInit&& eventInit)
{
    queueTaskKeepingNodeAlive(*this, TaskSource::DOMManipulation, [event = SecurityPolicyViolationEvent::create(eventNames().securitypolicyviolationEvent, WTF::move(eventInit), Event::IsTrusted::Yes)](auto& element) {
        if (!element.isConnected())
            protect(element.document())->dispatchEvent(event);
        else
            element.dispatchEvent(event);
    });
}

ExceptionOr<void> Element::replaceChildrenWithMarkup(const String& markup, OptionSet<ParserContentPolicy> parserContentPolicy, RefPtr<ParserSanitizerConfiguration>&& sanitizer)
{
    auto policy = OptionSet<ParserContentPolicy> { ParserContentPolicy::AllowScriptingContent } | parserContentPolicy;

    Ref container = [this]() -> Ref<ContainerNode> {
        if (auto* templateElement = dynamicDowncast<HTMLTemplateElement>(*this))
            return templateElement->content();
        return *this;
    }();

    // Parsing empty string creates additional elements only inside <html> container
    // https://html.spec.whatwg.org/multipage/parsing.html#parsing-main-inhtml
    if (markup.isEmpty() && !is<HTMLHtmlElement>(container)) {
        ChildListMutationScope mutation(container);
        container->removeChildren();
        return { };
    }

    auto fragment = createFragmentForInnerOuterHTML(*this, markup, policy, protect(CustomElementRegistry::registryForNodeOrTreeScope(container, container->treeScope())), container->usesNullCustomElementRegistry() ? CustomElementRegistryKind::Null : CustomElementRegistryKind::Window, WTF::move(sanitizer));
    if (fragment.hasException())
        return fragment.releaseException();

    bool usedFastPath = fragment.returnValue()->hasWasParsedWithFastPath();
    auto result = replaceChildrenWithFragment(container, fragment.releaseReturnValue());
    if (!result.hasException() && usedFastPath)
        protect(document())->updateCachedSetInnerHTML(markup, container.get(), *this);
    return result;
}

ExceptionOr<void> Element::setHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), WTF::move(options), "Element setHTMLUnsafe"_s, markup);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    OptionSet<ParserContentPolicy> policy { ParserContentPolicy::AllowDeclarativeShadowRoots, ParserContentPolicy::AlwaysParseAsHTML };
    if (resolvedOptions.runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    return replaceChildrenWithMarkup(markup, policy, WTF::move(resolvedOptions.sanitizer));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#target-for-html-insertion
ContainerNode& Element::targetForHTMLInsertion()
{
    if (auto* templateElement = dynamicDowncast<HTMLTemplateElement>(*this))
        return templateElement->content();
    return *this;
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-appendhtml
ExceptionOr<Ref<WritableStream>> Element::streamHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    Ref target = targetForHTMLInsertion();
    auto stream = createHTMLStream(globalObject, target, WTF::move(options));
    if (!stream.hasException())
        target->replaceAll(nullptr);
    return stream;
}

ExceptionOr<Ref<WritableStream>> Element::streamHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "Element streamHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    Ref target = targetForHTMLInsertion();
    auto stream = createHTMLStream(globalObject, target, compliant.releaseReturnValue());
    if (!stream.hasException())
        target->replaceAll(nullptr);
    return stream;
}

ExceptionOr<Ref<WritableStream>> Element::streamAppendHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    return createHTMLStream(globalObject, target, WTF::move(options));
}

ExceptionOr<Ref<WritableStream>> Element::streamAppendHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "Element streamAppendHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    return createHTMLStream(globalObject, target, compliant.releaseReturnValue());
}

ExceptionOr<Ref<WritableStream>> Element::streamPrependHTML(JSDOMGlobalObject& globalObject, SetHTMLOptions&& options)
{
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    return createHTMLStream(globalObject, target, WTF::move(options), protect(target->firstChild()).get());
}

ExceptionOr<Ref<WritableStream>> Element::streamPrependHTMLUnsafe(JSDOMGlobalObject& globalObject, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto compliant = trustedTypeCompliantParserOptions(protect(document().contextDocument()), WTF::move(options), true, "Element streamPrependHTMLUnsafe"_s);
    if (compliant.hasException())
        return compliant.releaseException();
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    return createHTMLStream(globalObject, target, compliant.releaseReturnValue(), protect(target->firstChild()).get());
}

ExceptionOr<void> Element::appendHTML(String&& html, SetHTMLOptions&& options)
{
    Ref target = targetForHTMLInsertion();
    return filterAndPreInsertHTML(target, nullptr, html, WTF::move(options));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-prependhtml
ExceptionOr<void> Element::prependHTML(String&& html, SetHTMLOptions&& options)
{
    Ref target = targetForHTMLInsertion();
    return filterAndPreInsertHTML(target, protect(target->firstChild()).get(), html, WTF::move(options));
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-appendhtmlunsafe
ExceptionOr<void> Element::appendHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto inputHolder = trustedTypeCompliantInput(protect(document().contextDocument()), WTF::move(html), WTF::move(options), "Element appendHTMLUnsafe"_s);
    if (inputHolder.hasException())
        return inputHolder.releaseException();
    auto compliantInput = inputHolder.releaseReturnValue();
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    auto resolved = resolveUnsafeParserOptions(WTF::move(compliantInput.options), document().settingsValues().sanitizerAPIEnabled);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();
    return filterAndPreInsertHTMLUnsafe(target, nullptr, compliantInput.html, WTF::move(resolvedOptions.sanitizer), resolvedOptions.runScripts);
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-prependhtmlunsafe
ExceptionOr<void> Element::prependHTMLUnsafe(Variant<Ref<TrustedHTML>, String>&& html, Variant<Ref<TrustedHTMLParserOptions>, SetHTMLUnsafeOptions>&& options)
{
    auto inputHolder = trustedTypeCompliantInput(protect(document().contextDocument()), WTF::move(html), WTF::move(options), "Element prependHTMLUnsafe"_s);
    if (inputHolder.hasException())
        return inputHolder.releaseException();
    auto compliantInput = inputHolder.releaseReturnValue();
    Ref target = targetForHTMLInsertion();
    if (is<HTMLHtmlElement>(target))
        return Exception { ExceptionCode::HierarchyRequestError };
    auto resolved = resolveUnsafeParserOptions(WTF::move(compliantInput.options), document().settingsValues().sanitizerAPIEnabled);
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();
    return filterAndPreInsertHTMLUnsafe(target, protect(target->firstChild()).get(), compliantInput.html, WTF::move(resolvedOptions.sanitizer), resolvedOptions.runScripts);
}

// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-sethtml
ExceptionOr<void> Element::setHTML(String&& html, SetHTMLOptions&& options)
{
    // https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#parse-html-for-insertion
    if (isScriptElement(*this))
        return { };

    auto sanitizerOrException = Sanitizer::parserConfigurationFromOptions(WTF::move(options.sanitizer), true);
    if (sanitizerOrException.hasException())
        return sanitizerOrException.releaseException();

    return replaceChildrenWithMarkup(html, { ParserContentPolicy::AllowDeclarativeShadowRoots, ParserContentPolicy::AlwaysParseAsHTML }, sanitizerOrException.releaseReturnValue());
}

String Element::getHTML(GetHTMLOptions&& options) const
{
    return serializeFragment(*this, SerializedNodes::SubtreesOfChildren, nullptr, ResolveURLs::NoExcludingURLsForPrivacy, SerializationSyntax::HTML, options.serializableShadowRoots ? SerializeShadowRoots::Serializable : SerializeShadowRoots::Explicit, WTF::move(options.shadowRoots));
}

ExceptionOr<void> Element::mergeWithNextTextNode(Text& node)
{
    RefPtr textNext = dynamicDowncast<Text>(node.nextSibling());
    if (!textNext)
        return { };
    node.appendData(textNext->data());
    return textNext->remove();
}

String Element::innerHTML() const
{
    return serializeFragment(*this, SerializedNodes::SubtreesOfChildren, nullptr, ResolveURLs::NoExcludingURLsForPrivacy);
}

String Element::outerHTML() const
{
    return serializeFragment(*this, SerializedNodes::SubtreeIncludingNode, nullptr, ResolveURLs::NoExcludingURLsForPrivacy);
}

ExceptionOr<void> Element::setOuterHTML(Variant<Ref<TrustedHTML>, String>&& html)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), SetHTMLUnsafeOptions { }, "Element outerHTML"_s, markup, false, !document().isXMLDocument());
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    // https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-element-outerhtml
    RefPtr parent = parentNode();
    if (!parent)
        return { };
    if (is<Document>(*parent))
        return Exception { ExceptionCode::NoModificationAllowedError, "Cannot set outerHTML on element because its parent is a Document"_s };

    RefPtr contextElement = dynamicDowncast<Element>(parent);
    if (!contextElement)
        contextElement = HTMLBodyElement::create(protect(document()));

    RefPtr previous = previousSibling();
    RefPtr next = nextSibling();

    OptionSet<ParserContentPolicy> policy { ParserContentPolicy::AllowScriptingContent };
    if (resolvedOptions.runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    auto fragment = createFragmentForInnerOuterHTML(*contextElement, markup, policy, protect(CustomElementRegistry::registryForElement(*contextElement)), contextElement->usesNullCustomElementRegistry() ? CustomElementRegistryKind::Null : CustomElementRegistryKind::Window, WTF::move(resolvedOptions.sanitizer));
    if (fragment.hasException())
        return fragment.releaseException();

    auto replaceResult = parent->replaceChild(fragment.releaseReturnValue().get(), *this);
    if (replaceResult.hasException())
        return replaceResult.releaseException();

    // The following is not part of the specification but matches Blink's behavior as of June 2021.
    if (RefPtr nodeText = next ? dynamicDowncast<Text>(next->previousSibling()) : nullptr) {
        auto result = mergeWithNextTextNode(*nodeText);
        if (result.hasException())
            return result.releaseException();
    }
    if (RefPtr previousText = dynamicDowncast<Text>(WTF::move(previous))) {
        auto result = mergeWithNextTextNode(*previousText);
        if (result.hasException())
            return result.releaseException();
    }
    return { };
}

ExceptionOr<void> Element::setInnerHTML(Variant<Ref<TrustedHTML>, String>&& html)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), SetHTMLUnsafeOptions { }, "Element innerHTML"_s, markup, false, !document().isXMLDocument());
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    OptionSet<ParserContentPolicy> policy;
    if (resolvedOptions.runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    return replaceChildrenWithMarkup(markup, policy, WTF::move(resolvedOptions.sanitizer));
}

String Element::innerText()
{
    // We need to update layout, since plainText uses line boxes in the render tree.
    protect(document())->updateLayoutIgnorePendingStylesheets();

    if (!renderer()) {
        if (hasDisplayContents())
            return plainText(makeRangeSelectingNodeContents(*this), { TextIteratorBehavior::EmitsNewlinesPerInnerTextSpec });
        return textContent(true);
    }

    if (CheckedPtr renderer = this->renderer(); renderer->isSkippedContent())
        return String();

    // When innerText is called directly on a <select>, we must collect option
    // text explicitly because the options have no renderers and would be skipped
    // by the TextIterator. When a <select> is encountered as a child of another
    // element, TextIterator::handleReplacedElement() handles this instead.
    if (auto* selectElement = dynamicDowncast<HTMLSelectElement>(this))
        return selectElement->collectOptionInnerText();

    return plainText(makeRangeSelectingNodeContents(*this), { TextIteratorBehavior::EmitsNewlinesPerInnerTextSpec });
}

String Element::outerText()
{
    // Getting outerText is the same as getting innerText, only
    // setting is different. You would think this should get the plain
    // text for the outer range, but this is wrong, <br> for instance
    // would return different values for inner and outer text by such
    // a rule, but it doesn't in WinIE, and we want to match that.
    return innerText();
}

String Element::title() const
{
    return String();
}

const AtomString& Element::userAgentPart() const
{
    ASSERT(isInUserAgentShadowTree());
    return attributeWithoutSynchronization(useragentpartAttr);
}

void Element::setUserAgentPart(const AtomString& value)
{
    // We may set the useragentpart attribute on elements before appending them to the shadow tree.
    ASSERT(!isConnected() || isInUserAgentShadowTree());
    setAttributeWithoutSynchronization(useragentpartAttr, value);
}

void Element::willBecomeFullscreenElement()
{
    for (Ref child : descendantsOfType<Element>(*this))
        child->ancestorWillEnterFullscreen();
}

static void propagateUserActionPseudoClassesToAncestors(Element& element, bool value, bool hover, bool active, bool focusWithin)
{
    for (Ref ancestor : composedTreeAncestors(element)) {
        if (hover)
            ancestor->setHovered(value);
        if (active) {
            ancestor->setActive(value);
            element.document().userActionElements().setInActiveChain(ancestor, value);
        }
        if (focusWithin)
            ancestor->setHasFocusWithin(value);
        if (value && ancestor->isInTopLayer())
            break;
    }
}

void Element::addToTopLayer()
{
    RELEASE_ASSERT(!isInTopLayer());
    RELEASE_ASSERT(isConnected());
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (CheckedPtr renderer = this->renderer())
        renderer->establishesTopLayerWillChange();

    Ref document = this->document();
    document->addTopLayerElement(*this);
    setEventTargetFlag(EventTargetFlag::IsInTopLayer);

    // User-action pseudo-classes should not propagate past top layer boundaries.
    bool clearHover = isComposedTreeInclusiveAncestorOf(document->hoveredElement());
    bool clearActive = isComposedTreeInclusiveAncestorOf(document->activatedElement());
    bool clearFocusWithin = hasFocusWithin();
    if (clearHover || clearActive || clearFocusWithin)
        propagateUserActionPseudoClassesToAncestors(*this, false, clearHover, clearActive, clearFocusWithin);

    document->scheduleContentRelevancyUpdate(ContentRelevancy::IsInTopLayer);

    // Invalidate inert state
    invalidateStyle();
    if (RefPtr documentElement = document->documentElement())
        documentElement->invalidateStyle();

    if (CheckedPtr renderer = this->renderer())
        renderer->establishesTopLayerDidChange();
}

void Element::removeFromTopLayer()
{
    RELEASE_ASSERT(isInTopLayer());
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    if (CheckedPtr renderer = this->renderer())
        renderer->establishesTopLayerWillChange();

    // We need to call Styleable::fromRenderer() while this element is still contained in
    // Document::topLayerElements(), since Styleable::fromRenderer() relies on this to
    // find the backdrop's associated element.
    if (CheckedPtr renderer = this->renderer()) {
        if (CheckedPtr backdrop = renderer->pseudoElementRenderer(PseudoElementType::Backdrop).get()) {
            if (auto styleable = Styleable::fromRenderer(*backdrop))
                styleable->cancelStyleOriginatedAnimations();
        }
    }

    protect(document())->removeTopLayerElement(*this);
    clearEventTargetFlag(EventTargetFlag::IsInTopLayer);

    // User-action pseudo-classes should now propagate past this element since it is
    // no longer a top layer boundary.
    bool setHover = isComposedTreeInclusiveAncestorOf(document().hoveredElement());
    bool setActive = isComposedTreeInclusiveAncestorOf(document().activatedElement());
    bool setFocusWithin = hasFocusWithin();
    if (setHover || setActive || setFocusWithin)
        propagateUserActionPseudoClassesToAncestors(*this, true, setHover, setActive, setFocusWithin);

    protect(document())->scheduleContentRelevancyUpdate(ContentRelevancy::IsInTopLayer);

    // Invalidate inert state
    invalidateStyle();
    if (RefPtr documentElement = document().documentElement())
        documentElement->invalidateStyle();
    if (RefPtr modalElement = document().activeModalDialog())
        modalElement->invalidateStyle();

    if (CheckedPtr renderer = this->renderer())
        renderer->establishesTopLayerDidChange();
}

NODELETE static PseudoElement* beforeOrAfterPseudoElement(const Element& host, PseudoElementType pseudoElementSpecifier)
{
    switch (pseudoElementSpecifier) {
    case PseudoElementType::Before:
        return host.beforePseudoElement();
    case PseudoElementType::After:
        return host.afterPseudoElement();
    default:
        return nullptr;
    }
}

const Style::ComputedStyle* Element::existingComputedStyle() const
{
    if (hasRareData()) {
        if (auto* style = elementRareData()->computedStyle())
            return style;
    }

    if (hasDisplayNone())
        return elementRareData()->displayContentsOrNoneStyle();

    return renderOrDisplayContentsStyle();
}

const Style::ComputedStyle* Element::renderOrDisplayContentsStyle() const
{
    return renderOrDisplayContentsStyle({ });
}

const Style::ComputedStyle* Element::renderOrDisplayContentsStyle(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (pseudoElementIdentifier) {
        if (auto* style = renderOrDisplayContentsStyle()) {
            if (auto* cachedPseudoStyle = style->pseudoElementStyle(*pseudoElementIdentifier))
                return cachedPseudoStyle;
        }

        return nullptr;
    }

    if (hasDisplayContents())
        return elementRareData()->displayContentsOrNoneStyle();

    if (!renderer() && hasRareData()) {
        auto* style = elementRareData()->displayContentsOrNoneStyle();
        if (style && style->display() != Style::DisplayType::None)
            return style;
    }

    return renderStyle();
}

const Style::ComputedStyle* Element::resolveComputedStyle(ResolveComputedStyleMode mode)
{
    ASSERT(isConnected());

    Ref document = this->document();
    document->styleScope().flushPendingUpdate();

    bool isInDisplayNoneTree = false;

    // Traverse the ancestor chain to find the rootmost element that has invalid computed style.
    RefPtr rootmostInvalidElement = [&]() -> RefPtr<const Element> {
        // In ResolveComputedStyleMode::RenderedOnly case we check for display:none ancestors.
        if (mode != ResolveComputedStyleMode::RenderedOnly && !document->hasPendingStyleRecalc() && existingComputedStyle())
            return nullptr;

        if (document->hasPendingFullStyleRebuild())
            return document->documentElement();

        if (!document->documentElement() || document->documentElement()->hasStateFlag(StateFlag::IsComputedStyleInvalidFlag))
            return document->documentElement();

        RefPtr<const Element> rootmost;

        for (Ref element : composedTreeLineage(*this)) {
            if (element->hasStateFlag(StateFlag::IsComputedStyleInvalidFlag)) {
                rootmost = element.ptr();
                continue;
            }
            CheckedPtr existing = element->existingComputedStyle();
            if (!existing) {
                rootmost = element.ptr();
                continue;
            }
            if (mode == ResolveComputedStyleMode::RenderedOnly && existing->display() == Style::DisplayType::None) {
                isInDisplayNoneTree = true;
                // Invalid ancestor style may still affect this display:none style.
                rootmost = nullptr;
            }
        }
        return rootmost;
    }();

    if (!rootmostInvalidElement) {
        if (isInDisplayNoneTree)
            return nullptr;
        return existingComputedStyle();
    }

    RefPtr ancestorWithValidStyle = rootmostInvalidElement->parentElementInComposedTree();

    Vector<RefPtr<Element>, 32> elementsRequiringComputedStyle;
    for (RefPtr toResolve = this; toResolve != ancestorWithValidStyle; toResolve = toResolve->parentElementInComposedTree())
        elementsRequiringComputedStyle.append(toResolve);

    // document->updateStyleIfNeeded() may delete computedStyle, but if it does we return early.
    SUPPRESS_UNCHECKED_LOCAL auto* computedStyle = ancestorWithValidStyle ? ancestorWithValidStyle->existingComputedStyle() : nullptr;

    // On iOS request delegates called during styleForElement may result in re-entering WebKit and killing the style resolver.
    Style::PostResolutionCallbackDisabler disabler(document, Style::PostResolutionCallbackDisabler::DrainCallbacks::No);

    // Resolve and cache styles starting from the most distant ancestor.
    // FIXME: This is not as efficient as it could be. For example if an ancestor has a non-inherited style change but
    // the styles are otherwise clean we would not need to re-resolve descendants.
    for (auto& element : elementsRequiringComputedStyle | std::views::reverse) {
        if (computedStyle && computedStyle->containerType().hasSizeContainment() && mode != ResolveComputedStyleMode::Editability) {
            // If we find a query container we need to bail out and do full style update to resolve it.
            if (document->updateStyleIfNeeded())
                return this->computedStyle();
        };
        auto style = document->styleForElementIgnoringPendingStylesheets(*element, computedStyle);
        computedStyle = style.get();
        ElementRareData& rareData = element->ensureElementRareData();
        if (CheckedPtr existing = rareData.computedStyle()) {
            auto changes = Style::determineChanges(*existing, *style);
            if (changes - Style::Change::NonInherited) {
                for (Ref child : composedTreeChildren(*element)) {
                    if (auto* childElement = dynamicDowncast<Element>(child))
                        childElement->setStateFlag(StateFlag::IsComputedStyleInvalidFlag);
                }
            }
        }
        rareData.setComputedStyle(WTF::move(style));
        element->clearStateFlag(StateFlag::IsComputedStyleInvalidFlag);

        if (mode == ResolveComputedStyleMode::RenderedOnly && computedStyle->display() == Style::DisplayType::None)
            return nullptr;
    }

    return computedStyle;
}

const Style::ComputedStyle& Element::resolvePseudoElementStyle(const Style::PseudoElementIdentifier& pseudoElementIdentifier)
{
    ASSERT(!isPseudoElement());

    CheckedPtr parentStyle = existingComputedStyle();
    ASSERT(parentStyle);
    ASSERT(!parentStyle->pseudoElementStyle(pseudoElementIdentifier));

    Ref document = this->document();
    Style::PostResolutionCallbackDisabler disabler(document, Style::PostResolutionCallbackDisabler::DrainCallbacks::No);

    auto style = document->styleForElementIgnoringPendingStylesheets(*this, parentStyle.get(), pseudoElementIdentifier);
    if (!style) {
        style = Style::ComputedStyle::createPtr();
        style->inheritFrom(*parentStyle);
        style->setPseudoElementIdentifier(pseudoElementIdentifier);
    }

    const_cast<Style::ComputedStyle*>(parentStyle.get())->addPseudoElementStyle(WTF::move(style));
    ASSERT(parentStyle->pseudoElementStyle(pseudoElementIdentifier));
    return *parentStyle->pseudoElementStyle(pseudoElementIdentifier);
}

const Style::ComputedStyle* Element::computedStyle(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    if (!isConnected())
        return nullptr;

    if (pseudoElementIdentifier) {
        if (RefPtr pseudoElement = beforeOrAfterPseudoElement(*this, pseudoElementIdentifier->type))
            return pseudoElement->computedStyle();
    }

    // FIXME: This should call resolveComputedStyle() unconditionally so we check if the style is valid.
    if (!pseudoElementIdentifier) {
        if (auto* style = existingComputedStyle())
            return style;
        return resolveComputedStyle();
    }

    CheckedPtr style = existingComputedStyle();
    if (!style)
        style = resolveComputedStyle();

    if (auto* cachedPseudoStyle = style->pseudoElementStyle(*pseudoElementIdentifier))
        return cachedPseudoStyle;
    return &resolvePseudoElementStyle(*pseudoElementIdentifier);
}

// FIXME: The caller should be able to just use computedStyle().
const Style::ComputedStyle* Element::computedStyleForEditability()
{
    if (!isConnected())
        return nullptr;

    return resolveComputedStyle(ResolveComputedStyleMode::Editability);
}

bool Element::needsStyleInvalidation() const
{
    if (!inRenderedDocument())
        return false;
    // If :has() is present a change in an element may affect elements outside its subtree.
    if (styleValidity() >= Style::Validity::SubtreeInvalid && !Style::Scope::forNode(*this).usesHasPseudoClass())
        return false;
    if (document().documentElement() && document().documentElement()->styleValidity() >= Style::Validity::SubtreeInvalid)
        return false;
    if (document().hasPendingFullStyleRebuild())
        return false;

    return true;
}

void Element::setChildIndex(unsigned index)
{
    ElementRareData& rareData = ensureElementRareData();
    rareData.setChildIndex(index);
}

unsigned Element::rareDataChildIndex() const
{
    ASSERT(hasRareData());
    return elementRareData()->childIndex();
}

const AtomString& Element::effectiveLang() const
{
    if (effectiveLangKnownToMatchDocumentElement() && isConnected())
        return document().effectiveDocumentElementLanguage();

    if (hasRareData()) {
        if (auto& lang = elementRareData()->effectiveLang(); !lang.isNull())
            return lang;
    }

    if (isConnected())
        return document().effectiveDocumentElementLanguage();

    for (SUPPRESS_UNCHECKED_LOCAL auto* ancestor = this; ancestor; ancestor = ancestor->parentOrShadowHostElement()) {
        if (ancestor->hasLanguageAttribute())
            return ancestor->langFromAttribute();
    }
    return nullAtom();
}

const AtomString& Element::langFromAttribute() const
{
    // Spec: xml:lang takes precedence over html:lang -- http://www.w3.org/TR/xhtml1/#C_7
    if (hasXMLLangAttr())
        return getAttribute(XMLNames::langAttr);
    if (hasLangAttr())
        return getAttribute(HTMLNames::langAttr);
    return nullAtom();
}

Locale& Element::locale() const
{
    return protect(document())->getCachedLocale(effectiveLang());
}

void Element::normalizeAttributes()
{
    if (!hasAttributes())
        return;

    auto* attrNodeList = attrNodeListForElement(*this);
    if (!attrNodeList)
        return;

    // Copy the Attr Vector because Node::normalize() can fire synchronous JS
    // events (e.g. DOMSubtreeModified) and a JS listener could add / remove
    // attributes while we are iterating.
    auto copyOfAttrNodeList = *attrNodeList;
    for (auto& attrNode : copyOfAttrNodeList)
        attrNode->normalize();
}

PseudoElement& Element::ensurePseudoElement(PseudoElementType type)
{
    if (type == PseudoElementType::Before) {
        if (!beforePseudoElement())
            ensureElementRareData().setBeforePseudoElement(PseudoElement::create(*this, type));
        return *beforePseudoElement();
    }

    ASSERT(type == PseudoElementType::After);
    if (!afterPseudoElement())
        ensureElementRareData().setAfterPseudoElement(PseudoElement::create(*this, type));
    return *afterPseudoElement();
}

PseudoElement* Element::beforePseudoElement() const
{
    return hasRareData() ? elementRareData()->beforePseudoElement() : nullptr;
}

PseudoElement* Element::afterPseudoElement() const
{
    return hasRareData() ? elementRareData()->afterPseudoElement() : nullptr;
}

RefPtr<PseudoElement> Element::pseudoElementIfExists(Style::PseudoElementIdentifier pseudoElementIdentifier)
{
    if (pseudoElementIdentifier.type == PseudoElementType::Before)
        return beforePseudoElement();
    if (pseudoElementIdentifier.type == PseudoElementType::After)
        return afterPseudoElement();
    return nullptr;
}

RefPtr<const PseudoElement> Element::pseudoElementIfExists(Style::PseudoElementIdentifier pseudoElementIdentifier) const
{
    return const_cast<Element&>(*this).pseudoElementIfExists(pseudoElementIdentifier);
}

static void disconnectPseudoElement(PseudoElement* pseudoElement)
{
    if (!pseudoElement)
        return;
    ASSERT(!pseudoElement->renderer());
    ASSERT(pseudoElement->hostElement());
    pseudoElement->clearHostElement();
}

void Element::clearBeforePseudoElementSlow()
{
    ASSERT(hasRareData());
    disconnectPseudoElement(protect(elementRareData()->beforePseudoElement()));
    elementRareData()->setBeforePseudoElement(nullptr);
}

void Element::clearAfterPseudoElementSlow()
{
    ASSERT(hasRareData());
    disconnectPseudoElement(protect(elementRareData()->afterPseudoElement()));
    elementRareData()->setAfterPseudoElement(nullptr);
}

bool Element::matchesValidPseudoClass() const
{
    return false;
}

bool Element::matchesInvalidPseudoClass() const
{
    return false;
}

bool Element::matchesUserValidPseudoClass() const
{
    return false;
}

bool Element::matchesUserInvalidPseudoClass() const
{
    return false;
}

bool Element::matchesReadWritePseudoClass() const
{
    return false;
}

bool Element::matchesIndeterminatePseudoClass() const
{
    return false;
}

bool Element::matchesDefaultPseudoClass() const
{
    return false;
}

ExceptionOr<bool> Element::matches(const String& selector)
{
    auto query = protect(document())->selectorQueryForString(selector);
    if (query.hasException())
        return query.releaseException();
    return query.releaseReturnValue().matches(*this);
}

ExceptionOr<RefPtr<Element>> Element::closest(const String& selector)
{
    auto query = protect(document())->selectorQueryForString(selector);
    if (query.hasException())
        return query.releaseException();
    return query.releaseReturnValue().closest(*this);
}

bool Element::mayCauseRepaintInsideViewport(const IntRect* visibleRect) const
{
    CheckedPtr renderer = this->renderer();
    return renderer && renderer->mayCauseRepaintInsideViewport(visibleRect);
}

DOMTokenList& Element::classList()
{
    ElementRareData& data = ensureElementRareData();
    if (!data.classList())
        data.setClassList(makeUniqueWithoutRefCountedCheck<DOMTokenList>(*this, HTMLNames::classAttr));
    return *data.classList();
}

SpaceSplitString Element::partNames() const
{
    return hasRareData() ? elementRareData()->partNames() : SpaceSplitString();
}

DOMTokenList& Element::part()
{
    auto& data = ensureElementRareData();
    if (!data.partList())
        data.setPartList(makeUniqueWithoutRefCountedCheck<DOMTokenList>(*this, HTMLNames::partAttr));
    return *data.partList();
}

DatasetDOMStringMap& Element::dataset()
{
    ElementRareData& data = ensureElementRareData();
    if (!data.dataset())
        data.setDataset(makeUniqueWithoutRefCountedCheck<DatasetDOMStringMap>(*this));
    return *data.dataset();
}

URL Element::getURLAttribute(const QualifiedName& name) const
{
#if ASSERT_ENABLED
    if (elementData()) {
        if (const Attribute* attribute = findAttributeByName(name))
            ASSERT(isURLAttribute(*attribute));
    }
#endif
    return protect(document())->encodingParseURL(getAttribute(name));
}

URL Element::getNonEmptyURLAttribute(const QualifiedName& name) const
{
#if ASSERT_ENABLED
    if (elementData()) {
        if (const Attribute* attribute = findAttributeByName(name))
            ASSERT(isURLAttribute(*attribute));
    }
#endif
    auto value = getAttribute(name).string().trim(isASCIIWhitespace);
    if (value.isEmpty())
        return URL();
    return protect(document())->encodingParseURL(value);
}

int Element::integralAttribute(const QualifiedName& attributeName) const
{
    return parseHTMLInteger(attributeWithoutSynchronization(attributeName)).value_or(0);
}

void Element::setIntegralAttribute(const QualifiedName& attributeName, int value)
{
    setAttributeWithoutSynchronization(attributeName, AtomString::number(value));
}

unsigned Element::unsignedIntegralAttribute(const QualifiedName& attributeName) const
{
    return parseHTMLNonNegativeInteger(attributeWithoutSynchronization(attributeName)).value_or(0);
}

void Element::setUnsignedIntegralAttribute(const QualifiedName& attributeName, unsigned value)
{
    setAttributeWithoutSynchronization(attributeName, AtomString::number(limitToOnlyHTMLNonNegative(value)));
}

bool Element::childShouldCreateRenderer(const Node& child) const
{
    // Only create renderers for SVG elements whose parents are SVG elements, or for proper <svg xmlns="svgNS"> subdocuments.
    if (auto* childElement = dynamicDowncast<SVGElement>(child)) {
        ASSERT(!isSVGElement());
        return is<SVGSVGElement>(*childElement) && childElement->isValid();
    }
    return true;
}

#if ENABLE(FULLSCREEN_API)

void Element::webkitRequestFullscreen()
{
    requestFullscreen({ }, nullptr);
}

// FIXME: Only KeyboardLock option is currently considered.
void Element::requestFullscreen(FullscreenOptions&& options, RefPtr<DeferredPromise>&& promise)
{
#if PLATFORM(IOS_FAMILY)
    bool optionsEnabled = document().settings().fullScreenKeyboardLock() && PAL::currentUserInterfaceIdiomIsDesktop();
#else
    bool optionsEnabled = document().settings().fullScreenKeyboardLock();
#endif

    if (optionsEnabled) {
#if PLATFORM(IOS_FAMILY)
        // Registers a callback to exit fullscreen mode
        protect(document().page())->addHardwareKeyboardAttachmentObserver([weakThis = WeakPtr { *this }](bool attached) {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (attached)
                return;

            // Exit the fullscreen API when the hardware keyboard is detached.
            protect(protectedThis->document())->postTask([weakThis](ScriptExecutionContext&) {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                Ref document = protectedThis->document();
                if (protect(document->fullscreen())->fullscreenElement())
                    protect(document->fullscreen())->fullyExitFullscreen();
            });
        });
#endif
        // Set the desired keyboard lock mode while entering fullscreen.
        protect(document())->fullscreen().setKeyboardLockMode(options.keyboardLock);
    }
    else {
        if (options.keyboardLock != FullscreenOptions::KeyboardLock::None) {
            promise->reject(ExceptionCode::NotSupportedError, "options.keyboardLock is unavailable."_s);
            return;
        }
    }

    protect(protect(document())->fullscreen())->requestFullscreen(*this, DocumentFullscreen::FullscreenCheckType::EnforceIFrameAllowFullscreenRequirement, [promise = WTF::move(promise)](auto result) {
        if (!promise)
            return;
        if (result.hasException())
            return promise->reject(result.releaseException());
        return promise->resolve();
    });
}

void Element::setFullscreenFlag(bool flag)
{
    Style::PseudoClassChangeInvalidation styleInvalidation(*this, { { CSSSelector::PseudoClass::Fullscreen, flag }, { CSSSelector::PseudoClass::Modal, flag } });
    if (flag)
        setStateFlag(StateFlag::IsFullscreen);
    else
        clearStateFlag(StateFlag::IsFullscreen);
}

#endif

ExceptionOr<void> Element::setPointerCapture(int32_t pointerId)
{
    if (RefPtr page = document().page())
        return page->pointerCaptureController().setPointerCapture(this, pointerId);
    return { };
}

ExceptionOr<void> Element::releasePointerCapture(int32_t pointerId)
{
    if (RefPtr page = document().page())
        return page->pointerCaptureController().releasePointerCapture(this, pointerId);
    return { };
}

bool Element::hasPointerCapture(int32_t pointerId)
{
    if (RefPtr page = document().page())
        return page->pointerCaptureController().hasPointerCapture(this, pointerId);
    return false;
}

#if ENABLE(POINTER_LOCK)

void Element::requestPointerLock(PointerLockOptions&& options, Ref<DeferredPromise>&& promise)
{
    RefPtr page = document().page();
    if (!page) {
        promise->resolve();
        return;
    }

    page->pointerLockController().requestPointerLock(this, WTF::move(options), WTF::move(promise));
}

#endif

void Element::disconnectFromIntersectionObserversSlow(IntersectionObserverData& observerData)
{
    for (const auto& registration : observerData.registrations) {
        if (registration.observer)
            protect(registration.observer)->targetDestroyed(*this);
    }
    observerData.registrations.clear();

    for (const auto& weakObserver : observerData.observers) {
        if (RefPtr observer = weakObserver)
            observer->rootDestroyed();
    }
    observerData.observers.clear();
}

IntersectionObserverData& Element::ensureIntersectionObserverData()
{
    ASSERT(!is<HTMLImageElement>(*this));
    auto& rareData = ensureElementRareData();
    if (!rareData.intersectionObserverData())
        rareData.initializeIntersectionObserverData(makeUnique<IntersectionObserverData>());
    return *rareData.intersectionObserverData();
}

IntersectionObserverData* Element::intersectionObserverDataIfExists() const
{
    return hasRareData() ? elementRareData()->intersectionObserverData() : nullptr;
}

bool Element::mayHaveKeyframeEffects() const
{
    return hasRareData() && elementRareData()->hasAnimationRareData();
}

ElementAnimationRareData* Element::animationRareData(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    ASSERT(!pseudoElementIdentifier || pseudoElementIdentifier->type != PseudoElementType::UserAgentPartFallback);
    return hasRareData() ? elementRareData()->animationRareData(pseudoElementIdentifier) : nullptr;
}

ElementAnimationRareData& Element::ensureAnimationRareData(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    ASSERT(!pseudoElementIdentifier || pseudoElementIdentifier->type != PseudoElementType::UserAgentPartFallback);
    return ensureElementRareData().ensureAnimationRareData(pseudoElementIdentifier);
}

AtomString Element::viewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    return hasRareData() ? elementRareData()->viewTransitionCapturedName(pseudoElementIdentifier) : nullAtom();
}

void Element::setViewTransitionCapturedName(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, const AtomString& captureName)
{
    return ensureElementRareData().setViewTransitionCapturedName(pseudoElementIdentifier, captureName);
}

KeyframeEffectStack* Element::keyframeEffectStack(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return animationData->keyframeEffectStack();
    return nullptr;
}

KeyframeEffectStack& Element::ensureKeyframeEffectStack(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return ensureAnimationRareData(pseudoElementIdentifier).ensureKeyframeEffectStack();
}

bool Element::hasKeyframeEffects(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier)) {
        if (auto* keyframeEffectStack = animationData->keyframeEffectStack())
            return keyframeEffectStack->hasEffects();
    }
    return false;
}

const AnimationCollection* Element::animations(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return &animationData->animations();
    return nullptr;
}

bool Element::hasCompletedTransitionForProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, const AnimatableCSSProperty& property) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return animationData->completedTransitionsByProperty().contains(property);
    return false;
}

bool Element::hasRunningTransitionForProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, const AnimatableCSSProperty& property) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return animationData->runningTransitionsByProperty().contains(property);
    return false;
}

bool Element::hasRunningTransitions(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return !animationData->runningTransitionsByProperty().isEmpty();
    return false;
}

const AnimatableCSSPropertyToTransitionMap* Element::completedTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return &animationData->completedTransitionsByProperty();
    return nullptr;
}

const AnimatableCSSPropertyToTransitionMap* Element::runningTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return &animationData->runningTransitionsByProperty();
    return nullptr;
}

AnimationCollection& Element::ensureAnimations(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return ensureAnimationRareData(pseudoElementIdentifier).animations();
}

CSSAnimationCollection& Element::animationsCreatedByMarkup(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return ensureAnimationRareData(pseudoElementIdentifier).animationsCreatedByMarkup();
}

void Element::setAnimationsCreatedByMarkup(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, CSSAnimationCollection&& animations)
{
    if (animations.isEmpty() && !animationRareData(pseudoElementIdentifier))
        return;
    ensureAnimationRareData(pseudoElementIdentifier).setAnimationsCreatedByMarkup(WTF::move(animations));
}

AnimatableCSSPropertyToTransitionMap& Element::ensureCompletedTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return ensureAnimationRareData(pseudoElementIdentifier).completedTransitionsByProperty();
}

AnimatableCSSPropertyToTransitionMap& Element::ensureRunningTransitionsByProperty(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    return ensureAnimationRareData(pseudoElementIdentifier).runningTransitionsByProperty();
}

const Style::ComputedStyle* Element::lastStyleChangeEventStyle(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return animationData->lastStyleChangeEventStyle();
    return nullptr;
}

void Element::setLastStyleChangeEventStyle(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, std::unique_ptr<const Style::ComputedStyle>&& style)
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        animationData->setLastStyleChangeEventStyle(WTF::move(style));
    else if (style)
        ensureAnimationRareData(pseudoElementIdentifier).setLastStyleChangeEventStyle(WTF::move(style));
}

bool Element::hasPropertiesOverridenAfterAnimation(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier))
        return animationData->hasPropertiesOverridenAfterAnimation();
    return false;
}

void Element::setHasPropertiesOverridenAfterAnimation(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, bool value)
{
    if (auto* animationData = animationRareData(pseudoElementIdentifier)) {
        animationData->setHasPropertiesOverridenAfterAnimation(value);
        return;
    }
    if (value)
        ensureAnimationRareData(pseudoElementIdentifier).setHasPropertiesOverridenAfterAnimation(true);
}

void Element::cssAnimationsDidUpdate(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    ensureAnimationRareData(pseudoElementIdentifier).cssAnimationsDidUpdate();
}

void Element::keyframesRuleDidChange(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
{
    ensureAnimationRareData(pseudoElementIdentifier).keyframesRuleDidChange();
}

bool Element::hasPendingKeyframesUpdate(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier) const
{
    auto* data = animationRareData(pseudoElementIdentifier);
    return data && data->hasPendingKeyframesUpdate();
}

void Element::disconnectFromResizeObserversSlow()
{
    auto& observerData = *resizeObserverDataIfExists();
    for (RefPtr observer : observerData.observers)
        observer->targetDestroyed(*this);
    observerData.observers.clear();
}

ResizeObserverData& Element::ensureResizeObserverData()
{
    auto& rareData = ensureElementRareData();
    if (!rareData.resizeObserverData())
        rareData.initializeResizeObserverData(makeUnique<ResizeObserverData>());
    return *rareData.resizeObserverData();
}

ResizeObserverData* Element::resizeObserverDataIfExists() const
{
    return hasRareData() ? elementRareData()->resizeObserverData() : nullptr;
}

ElementLargestContentfulPaintData& Element::ensureLargestContentfulPaintData()
{
    auto& rareData = ensureElementRareData();
    if (!rareData.largestContentfulPaintData())
        rareData.initializeLargestContentfulPaintData(makeUnique<ElementLargestContentfulPaintData>());
    return *rareData.largestContentfulPaintData();
}

ElementLargestContentfulPaintData* Element::largestContentfulPaintDataIfExists() const
{
    return hasRareData() ? elementRareData()->largestContentfulPaintData() : nullptr;
}

std::optional<LayoutUnit> Element::lastRememberedLogicalWidth() const
{
    return hasRareData() ? elementRareData()->lastRememberedLogicalWidth() : std::nullopt;
}

std::optional<LayoutUnit> Element::lastRememberedLogicalHeight() const
{
    return hasRareData() ? elementRareData()->lastRememberedLogicalHeight() : std::nullopt;
}

void Element::setLastRememberedLogicalWidth(LayoutUnit width)
{
    ASSERT(width >= 0);
    ensureElementRareData().setLastRememberedLogicalWidth(width);
}

void Element::clearLastRememberedLogicalWidth()
{
    if (!hasRareData())
        return;
    elementRareData()->clearLastRememberedLogicalWidth();
}

void Element::setLastRememberedLogicalHeight(LayoutUnit height)
{
    ASSERT(height >= 0);
    ensureElementRareData().setLastRememberedLogicalHeight(height);
}

void Element::clearLastRememberedLogicalHeight()
{
    if (!hasRareData())
        return;
    elementRareData()->clearLastRememberedLogicalHeight();
}

std::optional<TransformationMatrix> Element::canvasTransform() const
{
    return hasRareData() ? elementRareData()->canvasTransform() : std::nullopt;
}

void Element::setCanvasTransform(const std::optional<TransformationMatrix>& transform)
{
    auto canvasTransform = transform;

    if (canvasTransform && canvasTransform->isIdentity())
        canvasTransform = std::nullopt;

    if (!hasRareData() && !canvasTransform)
        return;

    // FIXME: Should areEssentiallyEqual() be used?
    if (canvasTransform == ensureElementRareData().canvasTransform())
        return;

    ensureElementRareData().setCanvasTransform(canvasTransform);

    // FIXME: invalidate() and setNeedsLayout() are needed only when this is reached from the
    // explicit HTMLCanvasElement::updateElementGeometry() via updateElementCanvasTransform().
    invalidateStyleAndLayerComposition();

    if (CheckedPtr renderer = this->renderer())
        renderer->setNeedsLayout();
}

bool Element::isSpellCheckingEnabled() const
{
    for (SUPPRESS_UNCHECKED_LOCAL auto* ancestor = this; ancestor; ancestor = ancestor->parentOrShadowHostElement()) {
        auto& value = ancestor->attributeWithoutSynchronization(HTMLNames::spellcheckAttr);
        if (value.isNull())
            continue;
        if (value.isEmpty() || equalLettersIgnoringASCIICase(value, "true"_s))
            return true;
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return false;
    }
    return true;
}

bool Element::computedWritingSuggestionsValue() const
{
    for (Ref ancestor : composedTreeLineage(*this)) {
        auto& value = ancestor->attributeWithoutSynchronization(HTMLNames::writingsuggestionsAttr);
        if (value.isNull())
            continue;
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return false;
        return true;
    }
    return true;
}

bool Element::isWritingSuggestionsEnabled() const
{
    // If none of the following conditions are true, then return `false`.

    // `element` is an `input` element whose `type` attribute is in either the
    // `Text`, `Search`, `URL`, `Email` state and is `mutable`.
    auto isEligibleInputElement = [&] {
        auto* input = dynamicDowncast<HTMLInputElement>(*this);
        if (!input)
            return false;

        return !input->isDisabledFormControl() && input->supportsWritingSuggestions();
    };

    // `element` is a `textarea` element that is `mutable`.
    auto isEligibleTextArea = [&] {
        auto* textArea = dynamicDowncast<HTMLTextAreaElement>(*this);
        if (!textArea)
            return false;

        return !textArea->isDisabledFormControl();
    };

    // `element` is an `editing host` or is `editable`.

    if (!isEligibleInputElement() && !isEligibleTextArea() && !hasEditableStyle())
        return false;

    // If `element` has an 'inclusive ancestor' with a `writingsuggestions` content attribute that's
    // not in the `default` state and the nearest such ancestor's `writingsuggestions` content attribute
    // is in the `false` state, then return `false`.

    if (!computedWritingSuggestionsValue())
        return false;

    // This is not yet part of the spec, but it improves web-compatibility; if autocomplete
    // is intentionally off, the site author probably wants writingsuggestions off too.
    auto autocompleteValue = attributeWithoutSynchronization(HTMLNames::autocompleteAttr);
    if (equalLettersIgnoringASCIICase(autocompleteValue, "off"_s))
        return false;

    if (document().quirks().shouldDisableWritingSuggestionsByDefault())
        return false;

    // Otherwise, return `true`.
    return true;
}

#if ASSERT_ENABLED
bool Element::fastAttributeLookupAllowed(const QualifiedName& name) const
{
    if (name == HTMLNames::styleAttr)
        return false;

    if (auto* svgElement = dynamicDowncast<SVGElement>(*this))
        return !svgElement->isAnimatedPropertyAttribute(name);

    return true;
}
#endif

#if DUMP_NODE_STATISTICS
bool Element::hasNamedNodeMap() const
{
    return hasRareData() && elementRareData()->attributeMap();
}
#endif

inline void Element::updateName(const AtomString& oldName, const AtomString& newName)
{
    if (!isInTreeScope())
        return;

    if (oldName == newName)
        return;

    updateNameForTreeScope(protect(treeScope()), oldName, newName);

    if (!isInDocumentTree())
        return;
    if (RefPtr htmlDocument = dynamicDowncast<HTMLDocument>(document()))
        updateNameForDocument(*htmlDocument, oldName, newName);
}

void Element::updateNameForTreeScope(TreeScope& scope, const AtomString& oldName, const AtomString& newName)
{
    ASSERT(oldName != newName);

    if (!oldName.isEmpty())
        scope.removeElementByName(oldName, *this);
    if (!newName.isEmpty())
        scope.addElementByName(newName, *this);
}

void Element::updateNameForDocument(HTMLDocument& document, const AtomString& oldName, const AtomString& newName)
{
    ASSERT(oldName != newName);

    if (WindowNameCollection::elementMatchesIfNameAttributeMatch(*this)) {
        const AtomString& id = WindowNameCollection::elementMatchesIfIdAttributeMatch(*this) ? getIdAttribute() : nullAtom();
        if (!oldName.isEmpty() && oldName != id)
            document.removeWindowNamedItem(oldName, *this);
        if (!newName.isEmpty() && newName != id)
            document.addWindowNamedItem(newName, *this);
    }

    if (DocumentNameCollection::elementMatchesIfNameAttributeMatch(*this)) {
        const AtomString& id = DocumentNameCollection::elementMatchesIfIdAttributeMatch(*this) ? getIdAttribute() : nullAtom();
        if (!oldName.isEmpty() && oldName != id)
            document.removeDocumentNamedItem(oldName, *this);
        if (!newName.isEmpty() && newName != id)
            document.addDocumentNamedItem(newName, *this);
    }
}

inline void Element::updateId(const AtomString& oldId, const AtomString& newId, NotifyObservers notifyObservers)
{
    if (!isInTreeScope())
        return;

    if (oldId == newId)
        return;

    updateIdForTreeScope(protect(treeScope()), oldId, newId, notifyObservers);

    if (!isInDocumentTree())
        return;
    if (RefPtr htmlDocument = dynamicDowncast<HTMLDocument>(document()))
        updateIdForDocument(*htmlDocument, oldId, newId, HTMLDocumentNamedItemMapsUpdatingCondition::UpdateOnlyIfDiffersFromNameAttribute);
}

void Element::updateIdForTreeScope(TreeScope& scope, const AtomString& oldId, const AtomString& newId, NotifyObservers notifyObservers)
{
    ASSERT(oldId != newId);

    if (!oldId.isEmpty())
        scope.removeElementById(oldId, *this, notifyObservers == NotifyObservers::Yes);
    if (!newId.isEmpty())
        scope.addElementById(newId, *this, notifyObservers == NotifyObservers::Yes);
}

void Element::updateIdForDocument(HTMLDocument& document, const AtomString& oldId, const AtomString& newId, HTMLDocumentNamedItemMapsUpdatingCondition condition)
{
    ASSERT(oldId != newId);

    if (WindowNameCollection::elementMatchesIfIdAttributeMatch(*this)) {
        const AtomString& name = condition == HTMLDocumentNamedItemMapsUpdatingCondition::UpdateOnlyIfDiffersFromNameAttribute && WindowNameCollection::elementMatchesIfNameAttributeMatch(*this) ? getNameAttribute() : nullAtom();
        if (!oldId.isEmpty() && oldId != name)
            document.removeWindowNamedItem(oldId, *this);
        if (!newId.isEmpty() && newId != name)
            document.addWindowNamedItem(newId, *this);
    }

    if (DocumentNameCollection::elementMatchesIfIdAttributeMatch(*this)) {
        const AtomString& name = condition == HTMLDocumentNamedItemMapsUpdatingCondition::UpdateOnlyIfDiffersFromNameAttribute && DocumentNameCollection::elementMatchesIfNameAttributeMatch(*this) ? getNameAttribute() : nullAtom();
        if (!oldId.isEmpty() && oldId != name)
            document.removeDocumentNamedItem(oldId, *this);
        if (!newId.isEmpty() && newId != name)
            document.addDocumentNamedItem(newId, *this);
    }
}

inline void Element::addToIdAndNameMaps(TreeScope& treeScope, HTMLDocument* htmlDocument)
{
    if (auto& idValue = getIdAttribute(); !idValue.isEmpty()) {
        treeScope.addElementById(idValue, *this);
        if (htmlDocument)
            updateIdForDocument(*htmlDocument, nullAtom(), idValue, HTMLDocumentNamedItemMapsUpdatingCondition::Always);
    }
    if (auto& nameValue = getNameAttribute(); !nameValue.isEmpty()) {
        treeScope.addElementByName(nameValue, *this);
        if (htmlDocument)
            updateNameForDocument(*htmlDocument, nullAtom(), nameValue);
    }
}

inline void Element::removeFromIdAndNameMaps(TreeScope& treeScope, HTMLDocument* htmlDocument)
{
    if (auto& idValue = getIdAttribute(); !idValue.isEmpty()) {
        treeScope.removeElementById(idValue, *this);
        if (htmlDocument)
            updateIdForDocument(*htmlDocument, idValue, nullAtom(), HTMLDocumentNamedItemMapsUpdatingCondition::Always);
    }
    if (auto& nameValue = getNameAttribute(); !nameValue.isEmpty()) {
        treeScope.removeElementByName(nameValue, *this);
        if (htmlDocument)
            updateNameForDocument(*htmlDocument, nameValue, nullAtom());
    }
}

bool Element::shouldNotifyTextManipulationControllerIfDisplayed() const
{
    return hasStateFlag(StateFlag::ShouldNotifyTextManipulationControllerIfDisplayed);
}

void Element::clearShouldNotifyTextManipulationControllerIfDisplayed()
{
    clearStateFlag(StateFlag::ShouldNotifyTextManipulationControllerIfDisplayed);
}

#if ENABLE(SPATIAL_PORTAL)
SpatialPortalController& Element::ensureSpatialPortalController()
{
    auto& rareData = ensureElementRareData();
    if (!rareData.spatialPortalController())
        rareData.setSpatialPortalController(makeUnique<SpatialPortalController>(*this));
    return *rareData.spatialPortalController();
}

SpatialPortalController* Element::spatialPortalController() const
{
    if (!hasRareData())
        return nullptr;
    return elementRareData()->spatialPortalController();
}

void Element::clearSpatialPortalController()
{
    if (!hasRareData())
        return;

    if (CheckedPtr controller = elementRareData()->spatialPortalController())
        controller->prepareForRemoval();

    elementRareData()->setSpatialPortalController(nullptr);
}

bool Element::establishesSpatialPortal() const
{
    return !!spatialPortalController();
}
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
bool Element::isVolumetricSceneEstablished() const
{
    return hasRareData() && elementRareData()->isVolumetricSceneEstablished();
}

void Element::setVolumetricSceneEstablished(bool established)
{
    if (!established && !hasRareData())
        return;
    ensureElementRareData().setVolumetricSceneEstablished(established);
}
#endif

void Element::willModifyAttribute(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue)
{
    if (name == HTMLNames::idAttr)
        updateId(oldValue, newValue, NotifyObservers::No); // Will notify observers after the attribute is actually changed.
    else if (name == HTMLNames::nameAttr)
        updateName(oldValue, newValue);
    else if (name == HTMLNames::forAttr) {
        if (auto* label = dynamicDowncast<HTMLLabelElement>(*this)) {
            if (treeScope().shouldCacheLabelsByForAttribute())
                label->updateLabel(protect(treeScope()), oldValue, newValue);
        }
    } else if (name == HTMLNames::hiddenAttr)
        setStateFlag(StateFlag::ShouldNotifyTextManipulationControllerIfDisplayed);

    if (auto recipients = MutationObserverInterestGroup::createForAttributesMutation(*this, name))
        recipients->enqueueMutationRecord(MutationRecord::createAttributes(*this, name, oldValue));

    InspectorInstrumentation::willModifyDOMAttr(protect(document()), *this, oldValue, newValue);
}

void Element::didAddAttribute(const QualifiedName& name, const AtomString& value)
{
    notifyAttributeChanged(name, nullAtom(), value);
    InspectorInstrumentation::didModifyDOMAttr(protect(document()), *this, name.toAtomString(), value);
    dispatchSubtreeModifiedEvent();
}

void Element::didModifyAttribute(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue)
{
    notifyAttributeChanged(name, oldValue, newValue);
    InspectorInstrumentation::didModifyDOMAttr(protect(document()), *this, name.toAtomString(), newValue);
    // Do not dispatch a DOMSubtreeModified event here; see bug 81141.
}

void Element::didRemoveAttribute(const QualifiedName& name, const AtomString& oldValue)
{
    notifyAttributeChanged(name, oldValue, nullAtom());
    InspectorInstrumentation::didRemoveDOMAttr(protect(document()), *this, name.toAtomString());
    dispatchSubtreeModifiedEvent();
}

IntPoint Element::savedLayerScrollPosition() const
{
    return hasRareData() ? elementRareData()->savedLayerScrollPosition() : IntPoint();
}

void Element::setSavedLayerScrollPositionSlow(const ScrollPosition& position)
{
    ASSERT(!position.isZero() || hasRareData());
    ensureElementRareData().setSavedLayerScrollPosition(position);
}

RefPtr<Attr> Element::attrIfExists(const QualifiedName& name)
{
    if (auto* attrNodeList = attrNodeListForElement(*this))
        return findAttrNodeInList(*attrNodeList, name);
    return nullptr;
}

Ref<Attr> Element::ensureAttr(const QualifiedName& name)
{
    auto& attrNodeList = ensureAttrNodeListForElement(*this);
    if (auto* attrNode = findAttrNodeInList(attrNodeList, name))
        return *attrNode;

    Ref attrNode = Attr::create(*this, name);
    attrNode->setTreeScopeRecursively(protect(treeScope()));
    attrNodeList.append(attrNode);
    return attrNode;
}

void Element::detachAttrNodeFromElementWithValue(Attr* attrNode, const AtomString& value)
{
    ASSERT(hasSyntheticAttrChildNodes());
    attrNode->detachFromElementWithValue(value);

    auto& attrNodeList = *attrNodeListForElement(*this);
    bool found = attrNodeList.removeFirstMatching([attrNode](auto& attribute) {
        return attribute->qualifiedName() == attrNode->qualifiedName();
    });
    ASSERT_UNUSED(found, found);
    if (attrNodeList.isEmpty())
        removeAttrNodeListForElement(*this);
}

void Element::detachAllAttrNodesFromElement()
{
    auto* attrNodeList = attrNodeListForElement(*this);
    ASSERT(attrNodeList);

    for (auto& attribute : attributes()) {
        if (RefPtr<Attr> attrNode = findAttrNodeInList(*attrNodeList, attribute.name()))
            attrNode->detachFromElementWithValue(attribute.value());
    }

    removeAttrNodeListForElement(*this);
}

void Element::resetComputedStyle()
{
    if (!hasRareData() || !elementRareData()->computedStyle())
        return;

    auto reset = [](Element& element) {
        // FIXME: This fires whenever computed style is cleared, even if the new
        // style ends up identical, so observers may do redundant work.
        if (element.hasCustomStyleResolveCallbacks() && !element.renderer())
            element.willResetComputedStyle();
        element.elementRareData()->setComputedStyle(nullptr);
    };
    reset(*this);
    for (Ref descendant : composedTreeDescendants(*this)) {
        RefPtr child = dynamicDowncast<Element>(descendant.get());
        if (!child)
            continue;
        if (!child->hasRareData() || !child->elementRareData()->computedStyle() || child->hasDisplayContents() || child->hasDisplayNone())
            continue;
        reset(*child);
    }
}

void Element::resetStyleRelations()
{
    if (!hasRareData())
        return;
    elementRareData()->setChildIndex(0);
}

void Element::resetChildStyleRelations()
{
    clearStyleFlags({
        NodeStyleFlag::ChildrenAffectedByFirstChildRules,
        NodeStyleFlag::ChildrenAffectedByLastChildRules,
        NodeStyleFlag::ChildrenAffectedByForwardPositionalRules,
        NodeStyleFlag::ChildrenAffectedByBackwardPositionalRules
    });
}

void Element::resetAllDescendantStyleRelations()
{
    resetChildStyleRelations();

    clearStyleFlags({
        NodeStyleFlag::DescendantsAffectedByForwardPositionalRules,
        NodeStyleFlag::DescendantsAffectedByBackwardPositionalRules
    });
}

void Element::resetHasSiblingFlags()
{
    clearStyleFlags({
        NodeStyleFlag::AffectedByHasWithBackwardSiblingRelationship,
        NodeStyleFlag::AffectedByHasWithForwardSiblingRelationship,
        NodeStyleFlag::AffectedByHasWithAdjacentSiblingRelationship,
    });
}

void Element::clearHoverAndActiveStatusBeforeDetachingRenderer()
{
    if (!isUserActionElement())
        return;
    Ref document = this->document();
    if (hovered())
        document->hoveredElementDidDetach(*this);
    if (isInActiveChain())
        document->elementInActiveChainDidDetach(*this);
    document->userActionElements().clearActiveAndHovered(*this);
}

void Element::willRecalcStyle(OptionSet<Style::Change>)
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::didRecalcStyle(OptionSet<Style::Change>)
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::willResetComputedStyle()
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::willAttachRenderers()
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::didAttachRenderers()
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::willDetachRenderers()
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

void Element::didDetachRenderers()
{
    ASSERT(hasCustomStyleResolveCallbacks());
}

std::optional<Style::UnadjustedStyle> Element::resolveCustomStyle(const Style::ResolutionContext&, const Style::ComputedStyle*)
{
    ASSERT(hasCustomStyleResolveCallbacks());
    return std::nullopt;
}

void Element::cloneAttributesFromElement(const Element& other)
{
    if (hasSyntheticAttrChildNodes())
        detachAllAttrNodesFromElement();

    other.synchronizeAllAttributes();
    if (!other.m_elementData) {
        m_elementData = nullptr;
        if (auto* inputElement = dynamicDowncast<HTMLInputElement>(*this)) {
            DelayedUpdateValidityScope delayedUpdateValidityScope(*inputElement);
            inputElement->initializeInputTypeAfterParsingOrCloning();
        }
        return;
    }

    // We can't update window and document's named item maps since the presence of image and object elements depend on other attributes and children.
    // Fortunately, those named item maps are only updated when this element is in the document, which should never be the case.
    ASSERT(!isConnected());

    const AtomString& oldID = getIdAttribute();
    const AtomString& newID = other.getIdAttribute();

    if (!oldID.isNull() || !newID.isNull())
        updateId(oldID, newID, NotifyObservers::No); // Will notify observers after the attribute is actually changed.

    const AtomString& oldName = getNameAttribute();
    const AtomString& newName = other.getNameAttribute();

    if (!oldName.isNull() || !newName.isNull())
        updateName(oldName, newName);

    // If 'other' has a mutable ElementData, convert it to an immutable one so we can share it between both elements.
    // We can only do this if there is no CSSOM wrapper for other's inline style, and there are no presentation attributes.
    RefPtr uniqueElementData = dynamicDowncast<UniqueElementData>(*other.m_elementData);
    if (uniqueElementData
        && !uniqueElementData->presentationalHintStyle()
        && (!uniqueElementData->inlineStyle() || !uniqueElementData->inlineStyle()->hasCSSOMWrapper()))
        const_cast<Element&>(other).m_elementData = uniqueElementData->makeShareableCopy();

    bool canShareElementData = !other.m_elementData->isUnique()
        && (document().inQuirksMode() == other.document().inQuirksMode()); // Case folding in quirks mode documents can mutate element data.

    if (canShareElementData)
        m_elementData = other.m_elementData;
    else
        m_elementData = protect(other.m_elementData)->makeUniqueCopy();

    if (auto* inputElement = dynamicDowncast<HTMLInputElement>(*this)) {
        DelayedUpdateValidityScope delayedUpdateValidityScope(*inputElement);
        inputElement->initializeInputTypeAfterParsingOrCloning();
    }

    for (auto& attribute : attributes())
        notifyAttributeChanged(attribute.name(), nullAtom(), attribute.value(), AttributeModificationReason::ByCloning);

    setNonce(other.nonce());
}

void Element::cloneDataFromElement(const Element& other)
{
    cloneAttributesFromElement(other);
    copyNonAttributePropertiesFromElement(other);
#if ASSERT_ENABLED
    if (auto* input = dynamicDowncast<HTMLInputElement>(*this))
        ASSERT(!input->userAgentShadowRoot());
#endif
}

void Element::createUniqueElementData()
{
    if (!m_elementData)
        m_elementData = UniqueElementData::create();
    else
        m_elementData = protect(uncheckedDowncast<ShareableElementData>(*m_elementData))->makeUniqueCopy();
}

bool Element::canContainRangeEndPoint() const
{
    return !equalLettersIgnoringASCIICase(attributeWithoutSynchronization(roleAttr), "img"_s);
}

String Element::resolveURLStringIfNeeded(const String& urlString, ResolveURLs resolveURLs, const URL& base) const
{
    if (resolveURLs == ResolveURLs::No)
        return urlString;

    static MainThreadNeverDestroyed<const AtomString> maskedURLStringForBindings(document().maskedURLStringForBindings());
    URL completeURL = base.isNull() ? protect(document())->encodingParseURL(urlString) : URL(base, urlString);

    switch (resolveURLs) {
    case ResolveURLs::Yes:
        return completeURL.string();

    case ResolveURLs::YesExcludingURLsForPrivacy: {
        if (protect(document())->shouldMaskURLForBindings(completeURL))
            return maskedURLStringForBindings.get();
#if PLATFORM(GTK) || PLATFORM(WPE)
        return protect(document())->url().protocolIsFile() ? urlString : completeURL.string();
#else
        return completeURL.string();
#endif
    }

    case ResolveURLs::NoExcludingURLsForPrivacy:
        if (protect(document())->shouldMaskURLForBindings(completeURL))
            return maskedURLStringForBindings.get();
        break;

    case ResolveURLs::No:
        ASSERT_NOT_REACHED();
        break;
    }

    return urlString;
}

String Element::completeURLsInAttributeValue(const URL& base, const Attribute& attribute, ResolveURLs resolveURLs) const
{
    return resolveURLStringIfNeeded(attribute.value(), resolveURLs, base);
}

Attribute Element::replaceURLsInAttributeValue(const Attribute& attribute, const CSS::SerializationContext&) const
{
    return attribute;
}

ExceptionOr<Node*> Element::insertAdjacent(const String& where, Ref<Node>&& newChild)
{
    // In Internet Explorer if the element has no parent and where is "beforeBegin" or "afterEnd",
    // a document fragment is created and the elements appended in the correct order. This document
    // fragment isn't returned anywhere.
    //
    // This is impossible for us to implement as the DOM tree does not allow for such structures,
    // Opera also appears to disallow such usage.

    if (equalLettersIgnoringASCIICase(where, "beforebegin"_s)) {
        RefPtr parent = this->parentNode();
        if (!parent)
            return nullptr;
        auto result = parent->insertBefore(newChild, this);
        if (result.hasException())
            return result.releaseException();
        return newChild.ptr();
    }

    if (equalLettersIgnoringASCIICase(where, "afterbegin"_s)) {
        auto result = insertBefore(newChild, protect(firstChild()));
        if (result.hasException())
            return result.releaseException();
        return newChild.ptr();
    }

    if (equalLettersIgnoringASCIICase(where, "beforeend"_s)) {
        auto result = appendChild(newChild);
        if (result.hasException())
            return result.releaseException();
        return newChild.ptr();
    }

    if (equalLettersIgnoringASCIICase(where, "afterend"_s)) {
        RefPtr parent = this->parentNode();
        if (!parent)
            return nullptr;
        auto result = parent->insertBefore(newChild, protect(nextSibling()));
        if (result.hasException())
            return result.releaseException();
        return newChild.ptr();
    }

    return Exception { ExceptionCode::SyntaxError };
}

ExceptionOr<Element*> Element::insertAdjacentElement(const String& where, Element& newChild)
{
    auto result = insertAdjacent(where, newChild);
    if (result.hasException())
        return result.releaseException();
    return downcast<Element>(result.releaseReturnValue());
}

// Step 1 of https://w3c.github.io/DOM-Parsing/#dom-element-insertadjacenthtml.
static ExceptionOr<ContainerNode&> contextNodeForInsertion(const String& where, Element& element)
{
    if (equalLettersIgnoringASCIICase(where, "beforebegin"_s) || equalLettersIgnoringASCIICase(where, "afterend"_s)) {
        RefPtr parent = element.parentNode();
        if (!parent || is<Document>(*parent))
            return Exception { ExceptionCode::NoModificationAllowedError };
        return *parent;
    }
    if (equalLettersIgnoringASCIICase(where, "afterbegin"_s) || equalLettersIgnoringASCIICase(where, "beforeend"_s))
        return element;
    return Exception { ExceptionCode::SyntaxError };
}

// Step 2 of https://w3c.github.io/DOM-Parsing/#dom-element-insertadjacenthtml.
static ExceptionOr<Ref<Element>> contextElementForInsertion(const String& where, Element& element)
{
    auto contextNodeResult = contextNodeForInsertion(where, element);
    if (contextNodeResult.hasException())
        return contextNodeResult.releaseException();
    CheckedRef contextNode = contextNodeResult.releaseReturnValue();
    RefPtr contextElement = dynamicDowncast<Element>(contextNode.get());
    if (!contextElement || (contextNode->document().isHTMLDocument() && is<HTMLHtmlElement>(contextNode.get()))) {
        Ref bodyElement = HTMLBodyElement::create(protect(contextNode->document()));
        if (contextNode->usesNullCustomElementRegistry() && contextNode->document().customElementRegistry())
            bodyElement->setUsesNullCustomElementRegistry();
        return Ref<Element> { WTF::move(bodyElement) };
    }
    return contextElement.releaseNonNull();
}

// https://w3c.github.io/DOM-Parsing/#dom-element-insertadjacenthtml
ExceptionOr<void> Element::insertAdjacentHTML(const String& where, const String& markup, NodeVector* addedNodes, RefPtr<ParserSanitizerConfiguration>&& sanitizer, bool runScripts)
{
    // Steps 1 and 2.
    auto contextElement = contextElementForInsertion(where, *this);
    if (contextElement.hasException())
        return contextElement.releaseException();
    // Step 3.
    RefPtr registry = CustomElementRegistry::registryForElement(contextElement.returnValue());
    auto registryKind = contextElement.returnValue()->usesNullCustomElementRegistry() ? CustomElementRegistryKind::Null : CustomElementRegistryKind::Window;
    OptionSet<ParserContentPolicy> policy { ParserContentPolicy::AllowScriptingContent };
    if (runScripts)
        policy.add(ParserContentPolicy::DoNotMarkAlreadyStarted);
    auto fragment = createFragmentForInnerOuterHTML(contextElement.releaseReturnValue(), markup, policy, registry.get(), registryKind, WTF::move(sanitizer));
    if (fragment.hasException())
        return fragment.releaseException();

    if (addedNodes) [[unlikely]] {
        // Must be called before insertAdjacent, as otherwise the children of fragment will be moved
        // to their new parent and will be harder to keep track of.
        collectChildNodes(fragment.returnValue(), *addedNodes);
    }

    // Step 4.
    auto result = insertAdjacent(where, fragment.releaseReturnValue());
    if (result.hasException())
        return result.releaseException();
    return { };
}

ExceptionOr<void> Element::insertAdjacentHTML(const String& where, Variant<Ref<TrustedHTML>, String>&& html)
{
    String markup;
    auto resolved = resolveUnsafeHTMLInput(protect(document()), WTF::move(html), SetHTMLUnsafeOptions { }, "Element insertAdjacentHTML"_s, markup, false, !document().isXMLDocument());
    if (resolved.hasException())
        return resolved.releaseException();
    auto resolvedOptions = resolved.releaseReturnValue();

    return insertAdjacentHTML(where, markup, nullptr, WTF::move(resolvedOptions.sanitizer), resolvedOptions.runScripts);
}

ExceptionOr<void> Element::insertAdjacentText(const String& where, String&& text)
{
    auto result = insertAdjacent(where, protect(document())->createTextNode(WTF::move(text)));
    if (result.hasException())
        return result.releaseException();
    return { };
}

RefPtr<Element> Element::findAnchorElementForLink(String& outAnchorName)
{
    if (!isLink())
        return nullptr;

    const AtomString& href = attributeWithoutSynchronization(HTMLNames::hrefAttr);
    if (href.isNull())
        return nullptr;

    Ref document = this->document();
    URL url = document->encodingParseURL(href);
    if (!url.isValid())
        return nullptr;

    if (url.hasFragmentIdentifier() && equalIgnoringFragmentIdentifier(url, document->baseURL())) {
        outAnchorName = url.fragmentIdentifier().toString();
        return document->findAnchor(outAnchorName);
    }

    return nullptr;
}

ExceptionOr<Ref<WebAnimation>> Element::animate(JSC::JSGlobalObject& lexicalGlobalObject, JSC::Strong<JSC::JSObject>&& keyframes, Variant<double, KeyframeAnimationOptions>&& options)
{
    String id = emptyString();
    std::optional<RefPtr<AnimationTimeline>> timeline;
    Variant<FramesPerSecond, AnimationFrameRatePreset> frameRate = AnimationFrameRatePreset::Auto;
    std::optional<TimelineRangeValue> animationRangeStart;
    std::optional<TimelineRangeValue> animationRangeEnd;
    auto keyframeEffectOptions = WTF::switchOn(options,
        [](double value) -> Variant<double, KeyframeEffectOptions> {
            return value;
        },
        [&](const KeyframeAnimationOptions& options) -> Variant<double, KeyframeEffectOptions> {
            id = options.id;
            frameRate = options.frameRate;
            timeline = options.timeline;
            animationRangeStart = options.rangeStart;
            animationRangeEnd = options.rangeEnd;
            return options;
        }
    );

    Ref document = this->document();
    auto keyframeEffectResult = KeyframeEffect::create(lexicalGlobalObject, document, this, WTF::move(keyframes), WTF::move(keyframeEffectOptions));
    if (keyframeEffectResult.hasException())
        return keyframeEffectResult.releaseException();

    Ref animation = WebAnimation::create(document, &keyframeEffectResult.returnValue().get());
    animation->setId(WTF::move(id));
    if (timeline)
        animation->setTimeline(timeline->get());
    animation->setBindingsFrameRate(WTF::move(frameRate));

    if (animationRangeStart) {
        auto bindingsRangeStartResult = animation->setBindingsRangeStart(document, WTF::move(*animationRangeStart));
        if (bindingsRangeStartResult.hasException())
            return bindingsRangeStartResult.releaseException();
    }

    if (animationRangeEnd) {
        auto bindingsRangeEndResult = animation->setBindingsRangeEnd(document, WTF::move(*animationRangeEnd));
        if (bindingsRangeEndResult.hasException())
            return bindingsRangeEndResult.releaseException();
    }

    auto animationPlayResult = animation->play();
    if (animationPlayResult.hasException())
        return animationPlayResult.releaseException();

    return animation;
}

Vector<Ref<WebAnimation>> Element::getAnimations(std::optional<GetAnimationsOptions> options)
{
    // If we are to return animations in the subtree, we can get all of the document's animations and filter
    // animations targeting that are not registered on this element, one of its pseudo elements or a child's
    // pseudo element.
    Ref document = this->document();
    if (options && options->subtree) {
        return document->matchingAnimations([&](Element& target) {
            return contains(&target);
        });
    }

    // For the list of animations to be current, we need to account for any pending CSS changes,
    // such as updates to CSS Animations and CSS Transitions. This requires updating layout as
    // well since resolving layout-dependent media queries could yield animations.
    // FIXME: We might be able to use Style::Extractor which is more optimized.
    if (RefPtr owner = document->ownerElement())
        protect(owner->document())->updateLayout();
    document->updateStyleIfNeeded();

    Vector<Ref<WebAnimation>> animations;
    if (auto* effectStack = keyframeEffectStack({ })) {
        for (auto& effect : effectStack->sortedEffects()) {
            if (effect->animation()->isRelevant())
                animations.append(protect(*effect->animation()));
        }
    }
    return animations;
}

StylePropertyMap* Element::attributeStyleMap()
{
    if (!hasRareData())
        return nullptr;
    return elementRareData()->attributeStyleMap();
}

void Element::initializeAttributeStyleMap(Ref<StylePropertyMap>&& map)
{
    ensureElementRareData().initializeAttributeStyleMap(WTF::move(map));
}

void Element::ensureFormAssociatedCustomElement()
{
    auto& customElement = downcast<HTMLMaybeFormAssociatedCustomElement>(*this);
    auto& data = ensureElementRareData();
    if (!data.formAssociatedCustomElement())
        data.initializeFormAssociatedCustomElement(makeUniqueWithoutRefCountedCheck<FormAssociatedCustomElement>(customElement));
}

FormAssociatedCustomElement& Element::formAssociatedCustomElementUnsafe() const
{
    RELEASE_ASSERT(is<HTMLMaybeFormAssociatedCustomElement>(*this));
    ASSERT(hasRareData());
    auto* customElement = elementRareData()->formAssociatedCustomElement();
    ASSERT(customElement);
    return *customElement;
}

StylePropertyMapReadOnly& Element::computedStyleMap()
{
    auto& rareData = ensureElementRareData();
    if (auto* map = rareData.computedStyleMap())
        return *map;

    auto map = ComputedStylePropertyMapReadOnly::create(*this);
    rareData.initializeComputedStyleMap(WTF::move(map));
    return *rareData.computedStyleMap();
}

bool Element::hasDuplicateAttribute() const
{
    return hasEventTargetFlag(EventTargetFlag::HasDuplicateAttribute);
}

void Element::setHasDuplicateAttribute(bool hasDuplicateAttribute)
{
    setEventTargetFlag(EventTargetFlag::HasDuplicateAttribute, hasDuplicateAttribute);
}

bool Element::isPopoverShowing() const
{
    return popoverData() && popoverData()->visibilityState() == PopoverVisibilityState::Showing;
}

PopoverState Element::popoverState() const
{
    return popoverData() ? popoverData()->popoverState() : PopoverState::None;
}

// https://drafts.csswg.org/css-contain/#relevant-to-the-user
bool Element::isRelevantToUser() const
{
    if (auto relevancy = contentRelevancy())
        return !relevancy->isEmpty();
    return false;
}

std::optional<OptionSet<ContentRelevancy>> Element::contentRelevancy() const
{
    if (!hasRareData())
        return std::nullopt;
    return elementRareData()->contentRelevancy();
}

void Element::setContentRelevancy(OptionSet<ContentRelevancy> contentRelevancy)
{
    ensureElementRareData().setContentRelevancy(contentRelevancy);
}

bool Element::checkVisibility(const CheckVisibilityOptions& options)
{
    protect(document())->updateStyleIfNeeded();

    // List box items are painted by the list box renderer and have no renderer of their own.
    if (!renderer() && !listBoxSelectElement(*this))
        return false;

    CheckedPtr style = computedStyle();

    // Disconnected node, not rendered.
    if (!style)
        return false;

    // See https://github.com/w3c/csswg-drafts/issues/9478.
    if (style->display() == Style::DisplayType::Contents)
        return false;

    if ((options.visibilityProperty || options.checkVisibilityCSS) && style->visibility() != Visibility::Visible)
        return false;

    RefPtr parent = parentElementInComposedTree();
    auto isSkippedContentWithReason = [&](ContentVisibility reason) -> bool {
        ASSERT(!parent || parent->computedStyle());
        if (style->usedContentVisibility() != reason)
            return false;

        // usedContentVisibility() includes the skipped content root, so we query the parent to make sure roots are not considered as skipped.
        if (!parent || parent->computedStyle()->usedContentVisibility() != reason)
            return false;

        return true;
    };

    if (isSkippedContentWithReason(ContentVisibility::Hidden))
        return false;

    if (options.contentVisibilityAuto && isSkippedContentWithReason(ContentVisibility::Auto))
        return false;

    for (Ref ancestor : composedTreeLineage(*this)) {
        CheckedPtr ancestorStyle = ancestor->computedStyle();
        if (ancestorStyle->display() == Style::DisplayType::None)
            return false;

        if ((options.opacityProperty || options.checkOpacity) && ancestorStyle->opacity().isTransparent())
            return false;
    }

    return true;
}

AtomString Element::makeTargetBlankIfHasDanglingMarkup(const AtomString& target)
{
    if ((target.contains('\n') || target.contains('\r') || target.contains('\t')) && target.contains('<'))
        return "_blank"_s;
    return target;
}

bool Element::hasCustomState(const AtomString& state) const
{
    if (hasRareData()) {
        auto* customStates = elementRareData()->customStateSet();
        return customStates && customStates->has(state);
    }

    return false;
}

CustomStateSet& Element::ensureCustomStateSet()
{
    auto& rareData = const_cast<Element*>(this)->ensureElementRareData();
    if (!rareData.customStateSet())
        rareData.initializeCustomStateSet(CustomStateSet::create(*this));
    return *rareData.customStateSet();
}

OptionSet<VisibilityAdjustment> Element::visibilityAdjustment() const
{
    if (!hasRareData())
        return { };
    return elementRareData()->visibilityAdjustment();
}

void Element::setVisibilityAdjustment(OptionSet<VisibilityAdjustment> adjustment)
{
    ensureElementRareData().setVisibilityAdjustment(adjustment);

    if (!adjustment)
        return;

    if (auto* page = document().page())
        page->didSetVisibilityAdjustment();
}

bool Element::isInVisibilityAdjustmentSubtree() const
{
    RefPtr page = document().page();
    if (!page)
        return false;

    if (!page->hasEverSetVisibilityAdjustment())
        return false;

    auto lineageIsInAdjustmentSubtree = [this] {
        for (auto& element : lineageOfType<Element>(*this)) {
            if (element.visibilityAdjustment().contains(VisibilityAdjustment::Subtree))
                return true;
        }
        return false;
    };

    if (RefPtr owner = document().ownerElement()) {
        if (owner->isInVisibilityAdjustmentSubtree())
            return true;

        ASSERT(!lineageIsInAdjustmentSubtree());
        return false;
    }

    return lineageIsInAdjustmentSubtree();
}

TextStream& operator<<(TextStream& ts, ContentRelevancy relevancy)
{
    switch (relevancy) {
    case ContentRelevancy::OnScreen: ts << "OnScreen"_s; break;
    case ContentRelevancy::Focused: ts << "Focused"_s; break;
    case ContentRelevancy::IsInTopLayer: ts << "IsInTopLayer"_s; break;
    case ContentRelevancy::Selected: ts << "Selected"_s; break;
    }
    return ts;
}

// https://html.spec.whatwg.org/#topmost-popover-ancestor
// Consider both DOM ancestors and popovers where the given popover was invoked from as ancestors.
// Use top layer positions to disambiguate the topmost one when both exist.
RefPtr<HTMLElement> Element::topmostPopoverAncestor(TopLayerElementType topLayerType)
{
    // Hint popovers only participate in the popover stack when computing the ancestor for another
    // popover being shown. For dialog/fullscreen top-layer nesting, only auto popovers are
    // considered (matching the behavior before popover=hint).
    bool considerHints = topLayerType == TopLayerElementType::Popover;

    // Store positions to avoid having to do O(n) search for every popover invoker, ordered by
    // position in the top layer.
    HashMap<Ref<const Element>, size_t> topLayerPositions;
    size_t i = 0;
    for (auto& element : document().topLayerElements()) {
        if (RefPtr htmlElement = dynamicDowncast<HTMLElement>(element.get())) {
            if (htmlElement->popoverData() && htmlElement->popoverData()->visibilityState() == PopoverVisibilityState::Showing
                && (htmlElement->popoverState() == PopoverState::Auto || (considerHints && htmlElement->popoverState() == PopoverState::Hint)))
                topLayerPositions.add(element, i++);
        }
    }

    if (topLayerType == TopLayerElementType::Popover)
        topLayerPositions.add(*this, i);

    i++;

    RefPtr<HTMLElement> topmostAncestor;

    auto checkAncestor = [&](Element* candidate) {
        if (!candidate)
            return;

        // https://html.spec.whatwg.org/#nearest-inclusive-open-popover
        auto nearestInclusiveOpenPopover = [&](Element& candidate) -> HTMLElement* {
            for (auto& element : composedTreeLineage(candidate)) {
                if (auto* htmlElement = dynamicDowncast<HTMLElement>(element)) {
                    if ((htmlElement->popoverState() == PopoverState::Auto || (considerHints && htmlElement->popoverState() == PopoverState::Hint))
                        && htmlElement->popoverData()->visibilityState() == PopoverVisibilityState::Showing)
                        return htmlElement;
                }
            }
            return nullptr;
        };

        RefPtr candidateAncestor = nearestInclusiveOpenPopover(*candidate);
        if (!candidateAncestor)
            return;
        if (!topmostAncestor || topLayerPositions.get(*topmostAncestor) < topLayerPositions.get(*candidateAncestor))
            topmostAncestor = WTF::move(candidateAncestor);
    };

    checkAncestor(protect(parentElementInComposedTree()));

    if (topLayerType == TopLayerElementType::Popover)
        checkAncestor(protect(popoverData()->invoker()));

    return topmostAncestor;
}

double Element::lookupCSSRandomBaseValue(const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, const CSSCalc::RandomCachingKey& key) const
{
    return const_cast<Element*>(this)->ensureElementRareData().ensureRandomCachingKeyMap(pseudoElementIdentifier)->lookupCSSRandomBaseValue(key);
}

bool Element::hasRandomCachingKeyMap() const
{
    if (!hasRareData())
        return false;
    return elementRareData()->hasRandomCachingKeyMap();
}

void Element::setNumericAttribute(const QualifiedName& attributeName, double value)
{
    setAttributeWithoutSynchronization(attributeName, AtomString::number(value));
}

const AtomString& Element::ariaAtomic() const
{
    const AtomString& value = getAttribute(aria_atomicAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaAutoComplete() const
{
    const AtomString& value = getAttribute(aria_autocompleteAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> inlineValue("inline"_s);
        static MainThreadNeverDestroyed<const AtomString> listValue("list"_s);
        static MainThreadNeverDestroyed<const AtomString> bothValue("both"_s);
        static MainThreadNeverDestroyed<const AtomString> noneValue("none"_s);

        if (value.isNull())
            return noneValue.get();
        if (equalLettersIgnoringASCIICase(value, "inline"_s))
            return inlineValue.get();
        if (equalLettersIgnoringASCIICase(value, "list"_s))
            return listValue.get();
        if (equalLettersIgnoringASCIICase(value, "both"_s))
            return bothValue.get();
        if (equalLettersIgnoringASCIICase(value, "none"_s))
            return noneValue.get();
        return noneValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaBusy() const
{
    const AtomString& value = getAttribute(aria_busyAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaChecked() const
{
    const AtomString& value = getAttribute(aria_checkedAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);
        static MainThreadNeverDestroyed<const AtomString> mixedValue("mixed"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "mixed"_s))
            return mixedValue.get();
        return nullAtom();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaCurrent() const
{
    const AtomString& value = getAttribute(aria_currentAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> pageValue("page"_s);
        static MainThreadNeverDestroyed<const AtomString> stepValue("step"_s);
        static MainThreadNeverDestroyed<const AtomString> locationValue("location"_s);
        static MainThreadNeverDestroyed<const AtomString> dateValue("date"_s);
        static MainThreadNeverDestroyed<const AtomString> timeValue("time"_s);
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "page"_s))
            return pageValue.get();
        if (equalLettersIgnoringASCIICase(value, "step"_s))
            return stepValue.get();
        if (equalLettersIgnoringASCIICase(value, "location"_s))
            return locationValue.get();
        if (equalLettersIgnoringASCIICase(value, "date"_s))
            return dateValue.get();
        if (equalLettersIgnoringASCIICase(value, "time"_s))
            return timeValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s) || value.isEmpty())
            return falseValue.get();
        return trueValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaDisabled() const
{
    const AtomString& value = getAttribute(aria_disabledAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaExpanded() const
{
    const AtomString& value = getAttribute(aria_expandedAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return nullAtom();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaHasPopup() const
{
    const AtomString& value = getAttribute(aria_haspopupAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);
        static MainThreadNeverDestroyed<const AtomString> menuValue("menu"_s);
        static MainThreadNeverDestroyed<const AtomString> dialogValue("dialog"_s);
        static MainThreadNeverDestroyed<const AtomString> listboxValue("listbox"_s);
        static MainThreadNeverDestroyed<const AtomString> treeValue("tree"_s);
        static MainThreadNeverDestroyed<const AtomString> gridValue("grid"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "menu"_s))
            return menuValue.get();
        if (equalLettersIgnoringASCIICase(value, "dialog"_s))
            return dialogValue.get();
        if (equalLettersIgnoringASCIICase(value, "listbox"_s))
            return listboxValue.get();
        if (equalLettersIgnoringASCIICase(value, "tree"_s))
            return treeValue.get();
        if (equalLettersIgnoringASCIICase(value, "grid"_s))
            return gridValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaHidden() const
{
    const AtomString& value = getAttribute(aria_hiddenAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaInvalid() const
{
    const AtomString& value = getAttribute(aria_invalidAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> grammarValue("grammar"_s);
        static MainThreadNeverDestroyed<const AtomString> spellingValue("spelling"_s);
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "grammar"_s))
            return grammarValue.get();
        if (equalLettersIgnoringASCIICase(value, "spelling"_s))
            return spellingValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s) || value.isEmpty())
            return falseValue.get();
        return trueValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaLive() const
{
    const AtomString& value = getAttribute(aria_liveAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> politeValue("polite"_s);
        static MainThreadNeverDestroyed<const AtomString> assertiveValue("assertive"_s);
        static MainThreadNeverDestroyed<const AtomString> offValue("off"_s);

        if (value.isNull())
            return offValue.get();
        if (equalLettersIgnoringASCIICase(value, "polite"_s))
            return politeValue.get();
        if (equalLettersIgnoringASCIICase(value, "assertive"_s))
            return assertiveValue.get();
        if (equalLettersIgnoringASCIICase(value, "off"_s))
            return offValue.get();
        return offValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaModal() const
{
    const AtomString& value = getAttribute(aria_modalAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaMultiLine() const
{
    const AtomString& value = getAttribute(aria_multilineAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaMultiSelectable() const
{
    const AtomString& value = getAttribute(aria_multiselectableAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaOrientation() const
{
    const AtomString& value = getAttribute(aria_orientationAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> horizontalValue("horizontal"_s);
        static MainThreadNeverDestroyed<const AtomString> verticalValue("vertical"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "horizontal"_s))
            return horizontalValue.get();
        if (equalLettersIgnoringASCIICase(value, "vertical"_s))
            return verticalValue.get();
        return nullAtom();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaPressed() const
{
    const AtomString& value = getAttribute(aria_pressedAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);
        static MainThreadNeverDestroyed<const AtomString> mixedValue("mixed"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "mixed"_s))
            return mixedValue.get();
        return nullAtom();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaReadOnly() const
{
    const AtomString& value = getAttribute(aria_readonlyAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaRequired() const
{
    const AtomString& value = getAttribute(aria_requiredAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return falseValue.get();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return falseValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaSelected() const
{
    const AtomString& value = getAttribute(aria_selectedAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> trueValue("true"_s);
        static MainThreadNeverDestroyed<const AtomString> falseValue("false"_s);

        if (value.isNull())
            return nullAtom();
        if (equalLettersIgnoringASCIICase(value, "true"_s))
            return trueValue.get();
        if (equalLettersIgnoringASCIICase(value, "false"_s))
            return falseValue.get();
        return nullAtom();
    }

    return value.isNull() ? nullAtom() : value;
}

const AtomString& Element::ariaSort() const
{
    const AtomString& value = getAttribute(aria_sortAttr);

    if (document().settings().enumeratedARIAAttributeReflectionEnabled()) {
        static MainThreadNeverDestroyed<const AtomString> ascendingValue("ascending"_s);
        static MainThreadNeverDestroyed<const AtomString> descendingValue("descending"_s);
        static MainThreadNeverDestroyed<const AtomString> otherValue("other"_s);
        static MainThreadNeverDestroyed<const AtomString> noneValue("none"_s);

        if (value.isNull())
            return noneValue.get();
        if (equalLettersIgnoringASCIICase(value, "ascending"_s))
            return ascendingValue.get();
        if (equalLettersIgnoringASCIICase(value, "descending"_s))
            return descendingValue.get();
        if (equalLettersIgnoringASCIICase(value, "other"_s))
            return otherValue.get();
        if (equalLettersIgnoringASCIICase(value, "none"_s))
            return noneValue.get();
        return noneValue.get();
    }

    return value.isNull() ? nullAtom() : value;
}

void Element::ariaNotify(const String& announcement)
{
    if (!document().settings().isARIANotifyEnabled())
        return;

    if (CheckedPtr cache = protect(document())->axObjectCache())
        cache->postARIANotifyNotification(*this, announcement, { });
}

void Element::ariaNotify(const String& announcement, const AriaNotifyOptions& options)
{
    if (!document().settings().isARIANotifyEnabled())
        return;

    if (CheckedPtr cache = protect(document())->axObjectCache())
        cache->postARIANotifyNotification(*this, announcement, options);
}

} // namespace WebCore
