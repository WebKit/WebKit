/*
 * Copyright (C) 2024-2025 Apple Inc. All rights reserved.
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
#include "ElementTargetingController.h"

#include "AccessibilityObject.h"
#include "Attr.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ContainerNodeInlines.h"
#include "DOMTokenList.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementChildIteratorInlines.h"
#include "ElementInlines.h"
#include "ElementRareData.h"
#include "ElementTargetingTypes.h"
#include "FloatPoint.h"
#include "FloatRect.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameSnapshotting.h"
#include "GCPersistent.h"
#include "GCRootedContainers.h"
#include "HTMLAnchorElement.h"
#include "HTMLBodyElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLImageElement.h"
#include "HTMLMediaElement.h"
#include "HTMLNames.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "LocalNameWithNamespace.h"
#include "NamedNodeMap.h"
#include "NativeImage.h"
#include "NodeList.h"
#include "NodeRenderStyle.h"
#include "Page.h"
#include "PseudoElement.h"
#include "Region.h"
#include "RemoteFrame.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderView.h"
#include "SelectorQuery.h"
#include "ShadowRoot.h"
#include "SimpleRange.h"
#include "StyleImage.h"
#include "StyleURL.h"
#include "TextExtraction.h"
#include "TextIterator.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "VisibilityAdjustment.h"
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ElementTargetingController);

static constexpr auto maximumNumberOfClasses = 5;
static constexpr auto marginForTrackingAdjustmentRects = 5;
static constexpr auto minimumDistanceToConsiderEdgesEquidistant = 2;
static constexpr auto minimumWidthForNearbyTarget = 2;
static constexpr auto minimumHeightForNearbyTarget = 2;
static constexpr auto minimumLengthForSearchableText = 25;
static constexpr auto maximumLengthForSearchableText = 100;
static constexpr auto selectorBasedVisibilityAdjustmentThrottlingTimeLimit = 10_s;
static constexpr auto selectorBasedVisibilityAdjustmentInterval = 1_s;
static constexpr auto maximumNumberOfAdditionalAdjustments = 20;
static constexpr auto adjustmentClientRectCleanUpDelay = 15_s;
static constexpr auto minimumAreaRatioForElementToCoverViewport = 0.95;
static constexpr auto minimumAreaForInterpolation = 200000;
static constexpr auto maximumAreaForInterpolation = 800000;

NODELETE static float linearlyInterpolatedViewportRatio(float viewportArea, float minimumValue, float maximumValue)
{
    auto areaRatio = (viewportArea - minimumAreaForInterpolation) / (maximumAreaForInterpolation - minimumAreaForInterpolation);
    return clampTo(maximumValue - areaRatio * (maximumValue - minimumValue), minimumValue, maximumValue);
}

NODELETE static float maximumAreaRatioForAbsolutelyPositionedContent(float viewportArea)
{
    return linearlyInterpolatedViewportRatio(viewportArea, 0.75, 1);
}

NODELETE static float maximumAreaRatioForInFlowContent(float viewportArea)
{
    return linearlyInterpolatedViewportRatio(viewportArea, 0.5, 1);
}

NODELETE static float maximumAreaRatioForNearbyTargets(float viewportArea)
{
    return linearlyInterpolatedViewportRatio(viewportArea, 0.25, 0.5);
}

NODELETE static float minimumAreaRatioForInFlowContent(float viewportArea)
{
    return linearlyInterpolatedViewportRatio(viewportArea, 0.005, 0.01);
}

NODELETE static float maximumAreaRatioForTrackingAdjustmentAreas(float viewportArea)
{
    return linearlyInterpolatedViewportRatio(viewportArea, 0.25, 0.3);
}

class ClearVisibilityAdjustmentForScope {
    WTF_MAKE_NONCOPYABLE(ClearVisibilityAdjustmentForScope);
    WTF_MAKE_TZONE_ALLOCATED(ClearVisibilityAdjustmentForScope);
public:
    ClearVisibilityAdjustmentForScope(Element& element)
        : m_element(element)
        , m_adjustmentToRestore(element.visibilityAdjustment())
    {
        if (m_adjustmentToRestore.isEmpty())
            return;

        element.setVisibilityAdjustment({ });
        element.invalidateStyleAndRenderersForSubtree();
    }

    ClearVisibilityAdjustmentForScope(ClearVisibilityAdjustmentForScope&& other)
        : m_element(WTF::move(other.m_element))
        , m_adjustmentToRestore(std::exchange(other.m_adjustmentToRestore, { }))
    {
    }

    ~ClearVisibilityAdjustmentForScope()
    {
        if (m_adjustmentToRestore.isEmpty())
            return;

        m_element->setVisibilityAdjustment(m_adjustmentToRestore);
        m_element->invalidateStyleAndRenderersForSubtree();
    }

private:
    GCPersistent<Element> m_element;
    OptionSet<VisibilityAdjustment> m_adjustmentToRestore;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(ClearVisibilityAdjustmentForScope);

using ElementSelectorCache = GCRootedHashMap<Element*, std::optional<String>>;

ElementTargetingController::ElementTargetingController(Page& page)
    : m_page { page }
    , m_recentAdjustmentClientRectsCleanUpTimer { *this, &ElementTargetingController::cleanUpAdjustmentClientRects, adjustmentClientRectCleanUpDelay }
    , m_selectorBasedVisibilityAdjustmentTimer { *this, &ElementTargetingController::selectorBasedVisibilityAdjustmentTimerFired }
{
}

NODELETE static inline bool elementAndAncestorsAreOnlyRenderedChildren(const Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return false;

    for (auto& ancestor : ancestorsOfType<RenderElement>(*renderer)) {
        if (ancestor.usedStyle().visibility() == UsedVisibility::Hidden)
            continue;

        unsigned numberOfVisibleChildren = 0;
        for (auto& child : childrenOfType<RenderObject>(ancestor)) {
            if (auto* renderElement = dynamicDowncast<RenderElement>(child); renderElement && renderElement->usedStyle().visibility() == UsedVisibility::Hidden)
                continue;

            if (++numberOfVisibleChildren >= 2)
                return false;
        }
    }
    return true;
}

static inline bool querySelectorMatchesOneElement(const Element& element, const String& selector)
{
    auto& container = [&] -> ContainerNode& {
        if (auto* shadowRoot = element.containingShadowRoot())
            return *shadowRoot;
        return element.document();
    }();

    auto query = container.document().selectorQueryForString(selector);
    if (query.hasException())
        return false;
    auto& list = query.releaseReturnValue().queryAll(container);
    return list.length() == 1 && list.item(0) == &element;
}

struct ChildElementPosition {
    size_t index { notFound };
    bool firstOfType { false };
    bool lastOfType { false };
};

static inline ChildElementPosition findChild(const Element& element, const Element& parent)
{
    auto elementTagName = element.tagName();
    const Element* firstOfType = nullptr;
    const Element* lastOfType = nullptr;
    size_t index = notFound;
    size_t currentChildIndex = 0;
    for (auto& child : childrenOfType<Element>(parent)) {
        if (&child == &element)
            index = currentChildIndex;

        if (child.tagName() == elementTagName) {
            if (!firstOfType)
                firstOfType = &child;
            lastOfType = &child;
        }
        currentChildIndex++;
    }
    return { index, &element == firstOfType, &element == lastOfType };
}

static inline String computeIDSelector(const Element& element)
{
    if (element.hasID()) {
        auto elementID = element.getIdAttribute();
        if (auto* matches = element.treeScope().getAllElementsById(elementID); matches && matches->size() == 1)
            return makeString('#', elementID);
    }
    return emptyString();
}

static inline String computeTagAndAttributeSelector(const Element& element, const String& suffix = emptyString())
{
    if (!element.hasAttributes())
        return emptyString();

    static NeverDestroyed<MemoryCompactLookupOnlyRobinHoodHashSet<LocalNameWithNamespace>> attributesToExclude { std::initializer_list<LocalNameWithNamespace> {
        HTMLNames::classAttr,
        HTMLNames::idAttr,
        HTMLNames::styleAttr,
        HTMLNames::widthAttr,
        HTMLNames::heightAttr,
        HTMLNames::forAttr,
        HTMLNames::aria_labeledbyAttr,
        HTMLNames::aria_labelledbyAttr,
        HTMLNames::aria_describedbyAttr
    } };

    static constexpr auto maximumNameLength = 16;
    static constexpr auto maximumValueLength = 150;
    static constexpr auto maximumValueLengthForExactMatch = 60;

    auto* attributes = WTF::getPtr(element.attributesMap());
    Vector<std::pair<String, String>> attributesToCheck(ReserveCapacityTag { }, attributes->length());
    for (unsigned i = 0; i < attributes->length(); ++i) {
        auto* attribute = WTF::getPtr(attributes->item(i));
        auto qualifiedName = attribute->qualifiedName();
        if (attributesToExclude->contains(qualifiedName))
            continue;

        auto name = qualifiedName.toString();
        if (name.length() > maximumNameLength)
            continue;

        if (name.startsWith("on"_s))
            continue;

        auto value = attribute->value();
        if (value.length() > maximumValueLength)
            continue;

        attributesToCheck.append({ WTF::move(name), value.string() });
    }

    if (attributesToCheck.isEmpty())
        return emptyString();

    auto tagName = element.tagName();
    for (auto [name, value] : attributesToCheck) {
        String selector;
        if (value.length() > maximumValueLengthForExactMatch) {
            value = value.left(maximumValueLengthForExactMatch);
            selector = makeString(tagName, '[', name, "^='"_s, value, "']"_s, suffix);
        } else if (value.isEmpty())
            selector = makeString(tagName, '[', name, ']', suffix);
        else
            selector = makeString(tagName, '[', name, "='"_s, value, "']"_s, suffix);

        if (querySelectorMatchesOneElement(element, selector))
            return selector;
    }

    return emptyString();
}

static inline String computeTagAndClassSelector(Element& element)
{
    if (!element.hasClass())
        return emptyString();

    auto* classList = WTF::getPtr(element.classList());
    Vector<String> classes(ReserveCapacityTag { }, classList->length());
    for (unsigned i = 0; i < std::min<unsigned>(maximumNumberOfClasses, classList->length()); ++i)
        classes.append(classList->item(i));

    auto selector = makeString(element.tagName(), '.', makeStringByJoining(borrow(classes)->span(), "."_s));
    if (querySelectorMatchesOneElement(element, selector))
        return selector;

    return emptyString();
}

static String siblingRelativeSelectorRecursive(Element&, ElementSelectorCache&);
static String parentRelativeSelectorRecursive(Element&, ElementSelectorCache&);

static String shortestSelector(const Vector<String>& selectors)
{
    auto minLength = std::numeric_limits<size_t>::max();
    String shortestSelector;
    for (auto& selector : borrow(selectors)) {
        if (selector.length() >= minLength)
            continue;

        minLength = selector.length();
        shortestSelector = selector;
    }
    return shortestSelector;
}

static String selectorForElementRecursive(Element& element, ElementSelectorCache& cache)
{
    if (auto selector = cache.get(&element))
        return *selector;

    Vector<String> selectors(ReserveCapacityTag { }, 5);
    if (auto selector = computeIDSelector(element); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    if (querySelectorMatchesOneElement(element, element.tagName()))
        selectors.append(element.tagName());
    else if (auto selector = computeTagAndClassSelector(element); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    if (auto selector = computeTagAndAttributeSelector(element); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    if (auto selector = shortestSelector(selectors); !selector.isEmpty()) {
        cache.add(&element, selector);
        return selector;
    }

    if (auto selector = parentRelativeSelectorRecursive(element, cache); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    if (auto selector = siblingRelativeSelectorRecursive(element, cache); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    auto selector = shortestSelector(selectors);
    cache.add(&element, selector);
    return selector;
}

static String siblingRelativeSelectorRecursive(Element& element, ElementSelectorCache& cache)
{
    Element* siblingElement = nullptr;
    for (auto* sibling = element.previousSibling(); sibling; sibling = sibling->previousSibling()) {
        siblingElement = dynamicDowncast<Element>(sibling);
        if (siblingElement)
            break;
    }

    if (!siblingElement)
        return emptyString();

    if (auto selector = selectorForElementRecursive(*siblingElement, cache); !selector.isEmpty())
        return makeString(WTF::move(selector), " + "_s, element.tagName());

    return emptyString();
}

static String parentRelativeSelectorRecursive(Element& element, ElementSelectorCache& cache)
{
    auto* parent = element.parentElement();
    if (!parent)
        return emptyString();

    if (auto selector = selectorForElementRecursive(*parent, cache); !selector.isEmpty()) {
        auto selectorPrefix = makeString(WTF::move(selector), " > "_s, element.tagName());
        auto [childIndex, firstOfType, lastOfType] = findChild(element, *parent);
        if (childIndex == notFound)
            return emptyString();

        if (firstOfType && lastOfType)
            return selectorPrefix;

        if (firstOfType)
            return makeString(WTF::move(selectorPrefix), ":first-of-type"_s);

        if (lastOfType)
            return makeString(WTF::move(selectorPrefix), ":last-of-type"_s);

        return makeString(WTF::move(selectorPrefix), ":nth-child("_s, childIndex + 1, ')');
    }

    return emptyString();
}

static String computeHasChildSelector(Element& element)
{
    static NeverDestroyed<MemoryCompactLookupOnlyRobinHoodHashSet<LocalNameWithNamespace>> tagsToCheckForUniqueAttributes { std::initializer_list<LocalNameWithNamespace> {
        HTMLNames::aTag,
        HTMLNames::imgTag,
        HTMLNames::timeTag,
        HTMLNames::pictureTag,
        HTMLNames::videoTag,
        HTMLNames::articleTag,
        HTMLNames::audioTag,
        HTMLNames::iframeTag,
        HTMLNames::embedTag,
        HTMLNames::sourceTag,
        HTMLNames::formTag,
        HTMLNames::inputTag,
        HTMLNames::selectTag,
        HTMLNames::buttonTag
    } };

    String selectorSuffix;
    for (auto& child : descendantsOfType<HTMLElement>(element)) {
        if (!tagsToCheckForUniqueAttributes->contains(child.tagQName()))
            continue;

        auto selector = computeTagAndAttributeSelector(child);
        if (selector.isEmpty())
            continue;

        selectorSuffix = makeString(":has("_s, WTF::move(selector), ')');
        break;
    }

    if (selectorSuffix.isEmpty())
        return emptyString();

    for (auto& ancestor : lineageOfType<HTMLElement>(element)) {
        auto selectorWithTag = makeString(ancestor.tagName(), selectorSuffix);
        if (querySelectorMatchesOneElement(element, selectorWithTag))
            return selectorWithTag;

        if (auto selector = computeTagAndAttributeSelector(ancestor, selectorSuffix); !selector.isEmpty())
            return selector;

        selectorSuffix = makeString(" > "_s, WTF::move(selectorWithTag));
    }

    return emptyString();
}

// Returns multiple CSS selectors that uniquely match the target element.
static Vector<Vector<String>> selectorsForTarget(Element& element, ElementSelectorCache& cache)
{
    if (auto* pseudoElement = dynamicDowncast<PseudoElement>(element)) {
        auto* host = pseudoElement->hostElement();
        if (!host)
            return { };

        auto pseudoSelector = [&]() -> String {
            if (element.isBeforePseudoElement())
                return "::before"_s;

            if (element.isAfterPseudoElement())
                return "::after"_s;

            return { };
        }();

        if (pseudoSelector.isEmpty())
            return { };

        auto selectors = selectorsForTarget(*host, cache);
        if (selectors.isEmpty())
            return { };

        for (auto& selector : borrow(selectors)->last())
            selector = makeString(selector, pseudoSelector);

        return selectors;
    }

    Vector<Vector<String>> selectorsIncludingShadowHost;
    if (auto* shadowHost = element.shadowHost()) {
        selectorsIncludingShadowHost = selectorsForTarget(*shadowHost, cache);
        if (selectorsIncludingShadowHost.isEmpty())
            return { };
    }

    Vector<String> selectors(ReserveCapacityTag { }, 5);

    // First, try to compute a selector using only the target element and its attributes.
    if (auto selector = computeIDSelector(element); !selector.isEmpty())
        selectors.append(WTF::move(selector));

    if (querySelectorMatchesOneElement(element, element.tagName()))
        selectors.append(element.tagName());
    else {
        if (auto selector = computeTagAndClassSelector(element); !selector.isEmpty())
            selectors.append(WTF::move(selector));

        if (auto selector = computeTagAndAttributeSelector(element); !selector.isEmpty())
            selectors.append(WTF::move(selector));
    }

    if (selectors.isEmpty()) {
        // Next, fall back to using :has(), with a child that can be uniquely identified.
        if (auto selector = computeHasChildSelector(element); !selector.isEmpty())
            selectors.append(WTF::move(selector));
    }

    if (selectors.isEmpty()) {
        // Finally, fall back on nth-child or sibling selectors.
        if (auto selector = parentRelativeSelectorRecursive(element, cache); !selector.isEmpty())
            selectors.append(WTF::move(selector));

        if (auto selector = siblingRelativeSelectorRecursive(element, cache); !selector.isEmpty())
            selectors.append(WTF::move(selector));
    }

    std::ranges::sort(selectors, { }, &String::length);

    if (!selectors.isEmpty())
        cache.add(&element, borrow(selectors)->first());

    selectorsIncludingShadowHost.append(WTF::move(selectors));
    return selectorsIncludingShadowHost;
}

Element* ElementTargetingController::elementFromSelectors(Document& document, const TargetedElementSelectors& selectors)
{
    return findElementFromSelectors(document, selectors).element;
}

TargetedElementSelectors ElementTargetingController::selectorsForElement(Element& element)
{
    ElementSelectorCache cache;
    return WTF::map(selectorsForTarget(element, cache), [](auto&& selectors) {
        return HashSet<String> { WTF::move(selectors) };
    });
}

NODELETE static inline RectEdges<bool> computeOffsetEdges(const Style::ComputedStyle& style)
{
    if (!style.insetsAffectPageLayout())
        return { };
    return {
        style.top().isSpecified(),
        style.right().isSpecified(),
        style.bottom().isSpecified(),
        style.left().isSpecified()
    };
}

static inline Vector<FrameIdentifier> collectChildFrameIdentifiers(const Element& element)
{
    Vector<FrameIdentifier> identifiers;
    for (auto& owner : descendantsOfType<HTMLFrameOwnerElement>(element)) {
        if (RefPtr frame = owner.contentFrame())
            identifiers.append(frame->frameID());
    }
    return identifiers;
}

static Vector<FrameIdentifier> collectRemoteFrameIdentifiers(const Element& element)
{
    RefPtr documentFrame = element.document().frame();
    if (!documentFrame || !documentFrame->tree().hasRemoteFrameDescendant())
        return { };

    Vector<FrameIdentifier> identifiers;
    auto collectUnder = [&](Frame& root) {
        for (RefPtr frame = &root; frame;) {
            if (!is<RemoteFrame>(*frame)) {
                frame = frame->tree().traverseNext(&root);
                continue;
            }

            for (RefPtr descendant = frame; descendant; descendant = descendant->tree().traverseNext(frame.get()))
                identifiers.append(descendant->frameID());
            frame = frame->tree().traverseNextSkippingChildren(&root);
        }
    };

    if (auto* owner = dynamicDowncast<HTMLFrameOwnerElement>(element)) {
        if (RefPtr contentFrame = owner->contentFrame())
            collectUnder(*contentFrame);
    }

    for (auto& owner : descendantsOfType<HTMLFrameOwnerElement>(element)) {
        if (RefPtr contentFrame = owner.contentFrame())
            collectUnder(*contentFrame);
    }

    return identifiers;
}

static FloatRect computeClientRect(const RenderElement& renderer)
{
    auto rect = FloatRect { renderer.absoluteBoundingBoxRect() };
    renderer.document().convertAbsoluteToClientRect(rect, protect(renderer.style()));
    return rect;
}

static GCRootedVector<Element*> collectDocumentElementsFromChildFrames(const ContainerNode& container)
{
    GCRootedVector<Element*> documentElements;
    auto appendElement = [&](const HTMLFrameOwnerElement& owner) {
        if (auto* contentDocument = WTF::getPtr(owner.contentDocument())) {
            if (auto* documentElement = WTF::getPtr(contentDocument->documentElement()))
                documentElements.append(documentElement);
        }
    };

    if (auto* containerAsFrameOwner = dynamicDowncast<HTMLFrameOwnerElement>(container))
        appendElement(*containerAsFrameOwner);

    for (auto& descendant : descendantsOfType<HTMLFrameOwnerElement>(container))
        appendElement(descendant);

    return documentElements;
}

static String searchableTextForTarget(Element& target)
{
    auto longestText = emptyString();
    size_t longestLength = 0;
    TextIterator iterator { makeRangeSelectingNodeContents(target), { TextIteratorBehavior::EmitsTextsWithoutTranscoding } };
    for (; !iterator.atEnd(); iterator.advance()) {
        auto text = iterator.copyableText().text().trim(isASCIIWhitespace);
        if (text.length() <= longestLength)
            continue;

        longestLength = text.length();
        longestText = text.toString();
    }

    auto documentElements = collectDocumentElementsFromChildFrames(target);
    for (auto* documentElement : documentElements) {
        if (auto text = searchableTextForTarget(*documentElement); text.length() > longestLength) {
            longestLength = text.length();
            longestText = WTF::move(text);
        }
    }

    if (longestLength >= minimumLengthForSearchableText)
        return longestText.left(maximumLengthForSearchableText);

    return emptyString();
}

static bool hasAudibleMedia(const Element& element)
{
#if ENABLE(VIDEO)
    if (auto* media = dynamicDowncast<HTMLMediaElement>(element))
        return media->isAudible();

    for (auto& media : descendantsOfType<HTMLMediaElement>(element)) {
        if (media.isAudible())
            return true;
    }

    for (auto* documentElement : collectDocumentElementsFromChildFrames(element)) {
        if (hasAudibleMedia(*documentElement))
            return true;
    }
#else
    UNUSED_PARAM(element);
#endif

    return false;
}

static URL urlForElement(const Element& element)
{
    if (auto* anchor = dynamicDowncast<HTMLAnchorElement>(element))
        return anchor->href();

    if (auto* image = dynamicDowncast<HTMLImageElement>(element))
        return image->currentURL();

#if ENABLE(VIDEO)
    if (auto* media = dynamicDowncast<HTMLMediaElement>(element))
        return media->currentSrc();
#endif

    if (CheckedPtr renderer = element.renderer()) {
        if (auto& backgroundLayers = renderer->style().backgroundLayers(); Style::hasImageInAnyLayer(backgroundLayers)) {
            if (RefPtr image = backgroundLayers.usedFirst().image().tryStyleImage())
                return image->url().resolved;
        }
    }

    return { };
}

static void collectMediaAndLinkURLsRecursive(const Element& element, HashSet<URL>& urls)
{
    auto collectForElement = [&urls](const Element& element) {
        if (auto url = urlForElement(element); !url.isEmpty() && !url.protocolIsData() && !url.protocolIsBlob())
            urls.add(WTF::move(url));

        auto* frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(element);
        if (!frameOwner)
            return;

        auto* contentDocument = WTF::getPtr(frameOwner->contentDocument());
        if (!contentDocument)
            return;

        if (auto* documentElement = WTF::getPtr(contentDocument->documentElement()))
            collectMediaAndLinkURLsRecursive(*documentElement, urls);
    };

    collectForElement(element);

    for (auto& descendant : descendantsOfType<Element>(element))
        collectForElement(descendant);
}

static HashSet<URL> collectMediaAndLinkURLs(const Element& element)
{
    HashSet<URL> urls;
    collectMediaAndLinkURLsRecursive(element, urls);
    return urls;
}

enum class IsNearbyTarget : bool { No, Yes };
static std::optional<TargetedElementInfo> targetedElementInfo(Element& element, IsNearbyTarget isNearbyTarget, ElementSelectorCache& cache, const GCWeakHashSet<Element, WeakPtrImplWithEventTargetData>& adjustedElements)
{
    element.document().updateLayoutIgnorePendingStylesheets();

    FloatRect boundsInClientCoordinates;
    RectEdges<bool> offsetEdges;
    Style::PositionType positionType = Style::PositionType::Static;
    {
        WeakPtr renderer = element.renderer();
        if (!renderer)
            return { };

        offsetEdges = computeOffsetEdges(renderer->style());
        positionType = renderer->style().position();
        boundsInClientCoordinates = computeClientRect(*protect(renderer));
    }

    bool isInVisibilityAdjustmentSubtree = [&] {
        for (auto* ancestor = &element; ancestor; ancestor = ancestor->parentElementInComposedTree()) {
            if (adjustedElements.contains(*ancestor))
                return true;
        }
        return false;
    }();

    auto [renderedText, screenReaderText, hasLargeReplacedDescendant, sizeInDocument] = TextExtraction::extractRenderedText(element);
    return { {
        .nodeIdentifier = element.nodeIdentifier(),
        .documentIdentifier = element.document().identifier(),
        .offsetEdges = offsetEdges,
        .renderedText = WTF::move(renderedText),
        .searchableText = searchableTextForTarget(element),
        .screenReaderText = WTF::move(screenReaderText),
        .selectors = selectorsForTarget(element, cache),
        .boundsInRootView = element.boundingBoxInRootViewCoordinates(),
        .boundsInClientCoordinates = WTF::move(boundsInClientCoordinates),
        .positionType = positionType,
        .childFrameIdentifiers = collectChildFrameIdentifiers(element),
        .remoteFrameIdentifiers = collectRemoteFrameIdentifiers(element),
        .mediaAndLinkURLs = collectMediaAndLinkURLs(element),
        .isNearbyTarget = isNearbyTarget == IsNearbyTarget::Yes,
        .isPseudoElement = element.isPseudoElement(),
        .isInShadowTree = element.isInShadowTree(),
        .isInVisibilityAdjustmentSubtree = isInVisibilityAdjustmentSubtree,
        .hasLargeReplacedDescendant = hasLargeReplacedDescendant,
        .sizeInDocument = sizeInDocument,
        .hasAudibleMedia = hasAudibleMedia(element),
    } };
}

static const HTMLElement* findOnlyMainElement(const HTMLBodyElement& bodyElement)
{
    const HTMLElement* onlyMainElement = nullptr;
    for (auto& descendant : descendantsOfType<HTMLElement>(bodyElement)) {
        if (!descendant.hasTagName(HTMLNames::mainTag))
            continue;

        if (onlyMainElement) {
            onlyMainElement = nullptr;
            break;
        }

        onlyMainElement = &descendant;
    }
    return onlyMainElement;
}

static bool isNavigationalElement(const Element& element)
{
    if (element.hasTagName(HTMLNames::navTag))
        return true;

    auto roleValue = element.attributeWithoutSynchronization(HTMLNames::roleAttr);
    return AccessibilityObject::ariaRoleToWebCoreRole(roleValue) == AccessibilityRole::LandmarkNavigation;
}

static bool containsNavigationalElement(const Element& element)
{
    if (isNavigationalElement(element))
        return true;

    for (auto& descendant : descendantsOfType<HTMLElement>(element)) {
        if (isNavigationalElement(descendant))
            return true;
    }

    return false;
}

static bool isTargetCandidate(Element& element, const HTMLElement* onlyMainElement, const Element* hitTestedElement = nullptr)
{
    if (!element.renderer())
        return false;

    if (element.isBeforePseudoElement() || element.isAfterPseudoElement()) {
        // We don't need to worry about affecting main content if we're only adjusting pseudo elements.
        return true;
    }

    if (&element == element.document().body())
        return false;

    if (&element == element.document().documentElement())
        return false;

    if (onlyMainElement && (onlyMainElement == &element || element.contains(*onlyMainElement)))
        return false;

    if (elementAndAncestorsAreOnlyRenderedChildren(element))
        return false;

    if (is<HTMLFrameOwnerElement>(hitTestedElement) && containsNavigationalElement(element))
        return false;

    return true;
}

static inline std::optional<IntRect> inflatedClientRectForAdjustmentRegionTracking(Element& element, float viewportArea)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return { };

    if (!renderer->isOutOfFlowPositioned())
        return { };

    auto clientRect = computeClientRect(*renderer);
    if (clientRect.isEmpty())
        return { };

    if (clientRect.area() / viewportArea >= maximumAreaRatioForTrackingAdjustmentAreas(viewportArea))
        return { };

    // Keep track of the client rects of elements we're targeting, until the client
    // triggers visibility adjustment for these elements.
    auto inflatedClientRect = enclosingIntRect(clientRect);
    inflatedClientRect.inflate(marginForTrackingAdjustmentRects);
    return { inflatedClientRect };
}

NODELETE static bool shouldIgnoreExistingVisibilityAdjustments(const TargetedElementRequest& request)
{
    return std::holds_alternative<String>(request.data) || std::holds_alternative<TargetedElementSelectors>(request.data);
}

static Vector<ClearVisibilityAdjustmentForScope> clearVisibilityAdjustmentsIfNeeded(const TargetedElementRequest& request, GCWeakHashSet<Element, WeakPtrImplWithEventTargetData>& adjustedElements, Document* mainDocument)
{
    Vector<ClearVisibilityAdjustmentForScope> clearVisibilityAdjustmentScopes;
    if (!shouldIgnoreExistingVisibilityAdjustments(request))
        return clearVisibilityAdjustmentScopes;

    for (auto& weakElement : adjustedElements) {
        if (auto* element = weakElement.get())
            clearVisibilityAdjustmentScopes.append({ *element });
    }

    if (mainDocument && !clearVisibilityAdjustmentScopes.isEmpty())
        mainDocument->updateLayoutIgnorePendingStylesheets();

    return clearVisibilityAdjustmentScopes;
}

Vector<TargetedElementInfo> ElementTargetingController::findTargets(TargetedElementRequest&& request)
{
    auto clearVisibilityAdjustmentScopes = clearVisibilityAdjustmentsIfNeeded(request, m_adjustedElements, mainDocument());

    auto checkViewportAreaRatio = CheckViewportAreaRatio::Yes;
    auto [nodes, innerElement] = switchOn(request.data, [this](const String& searchText) {
        return findNodes(searchText);
    }, [this, &request](const FloatPoint& point) {
        return findNodes(point, request.shouldIgnorePointerEventsNone);
    }, [this, &checkViewportAreaRatio](const TargetedElementSelectors& selectors) {
        checkViewportAreaRatio = CheckViewportAreaRatio::No;
        return findNodes(selectors);
    });

    if (nodes.isEmpty())
        return { };

    auto includeNearbyElements = request.canIncludeNearbyElements ? IncludeNearbyElements::Yes : IncludeNearbyElements::No;
    return extractTargets(WTF::move(nodes), innerElement, checkViewportAreaRatio, includeNearbyElements);
}

void ElementTargetingController::topologicallySortElementsHelper(NodeIdentifier currentElementID, Vector<NodeIdentifier>& depthSortedIDs, HashSet<NodeIdentifier>& processingIDs, HashSet<NodeIdentifier>& unprocessedIDs, const HashMap<NodeIdentifier, HashSet<NodeIdentifier>>& nodeIDToOccludedElementIDs)
{
    if (processingIDs.contains(currentElementID)) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (!unprocessedIDs.contains(currentElementID))
        return;

    unprocessedIDs.remove(currentElementID);
    processingIDs.add(currentElementID);

    for (auto& occludedElementID : nodeIDToOccludedElementIDs.get(currentElementID))
        topologicallySortElementsHelper(occludedElementID, depthSortedIDs, processingIDs, unprocessedIDs, nodeIDToOccludedElementIDs);

    processingIDs.remove(currentElementID);
    depthSortedIDs.append(currentElementID);
}

Vector<NodeIdentifier> ElementTargetingController::topologicallySortElements(const HashMap<NodeIdentifier, HashSet<NodeIdentifier>>& nodeIDToOccludedElementIDs)
{
    Vector<NodeIdentifier> depthSortedIDs;
    HashSet<NodeIdentifier> processingIDs;
    HashSet<NodeIdentifier> unprocessedIDs;

    unprocessedIDs.addAll(borrow(nodeIDToOccludedElementIDs).keys());

    while (!unprocessedIDs.isEmpty() || !processingIDs.isEmpty()) {
        if (unprocessedIDs.isEmpty()) {
            ASSERT_NOT_REACHED();
            break;
        }

        topologicallySortElementsHelper(*unprocessedIDs.begin(), depthSortedIDs, processingIDs, unprocessedIDs, nodeIDToOccludedElementIDs);
    }

    depthSortedIDs.reverse();
    return depthSortedIDs;
}

Vector<Vector<TargetedElementInfo>> ElementTargetingController::findAllTargets(float hitTestInterval)
{
    RefPtr page = m_page.get();
    if (!page) {
        ASSERT_NOT_REACHED();
        return { };
    }

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame) {
        ASSERT_NOT_REACHED();
        return { };
    }

    RefPtr view = mainFrame->view();
    if (!view) {
        ASSERT_NOT_REACHED();
        return { };
    }

    const auto viewportRect = view->unobscuredContentRect();
    const auto halfHitTestInterval = std::floor(hitTestInterval / 2);

    Vector<Vector<TargetedElementInfo>> targetsList;
    for (auto x = viewportRect.x() + halfHitTestInterval; x < viewportRect.maxX(); x += hitTestInterval) {
        for (auto y = viewportRect.y() + halfHitTestInterval; y < viewportRect.maxY(); y += hitTestInterval) {
            auto [nodes, innerElement] = findNodes({ x, y }, true);
            if (nodes.isEmpty())
                continue;

            targetsList.append(extractTargets(WTF::move(nodes), innerElement, CheckViewportAreaRatio::Yes, IncludeNearbyElements::No));
        }
    }

    HashMap<NodeIdentifier, HashSet<NodeIdentifier>> nodeIDToOccludedElementIDs;
    HashMap<NodeIdentifier, Vector<TargetedElementInfo>> nodeIDToTargets;
    for (auto& targets : borrow(targetsList)) {
        if (targets.isEmpty())
            continue;

        const auto topElementID = targets.first().nodeIdentifier;
        HashSet<NodeIdentifier> occludedElementIDsToInsert;
        for (unsigned index = 1; index < targets.size(); ++index)
            occludedElementIDsToInsert.add(targets[index].nodeIdentifier);

        auto storedTargets = nodeIDToTargets.getOptional(topElementID);
        auto storedIDsSet = nodeIDToOccludedElementIDs.getOptional(topElementID);
        if (storedTargets && storedIDsSet) {
            for (auto& target : borrow(targets)) {
                if (target.nodeIdentifier != topElementID && !storedIDsSet->contains(target.nodeIdentifier))
                    storedTargets->append(target);
            }

            nodeIDToTargets.set(topElementID, *storedTargets);
            nodeIDToOccludedElementIDs.set(topElementID, storedIDsSet->unionWith(occludedElementIDsToInsert));
        } else {
            nodeIDToTargets.set(topElementID, targets);
            nodeIDToOccludedElementIDs.set(topElementID, occludedElementIDsToInsert);
        }
    }

    return topologicallySortElements(nodeIDToOccludedElementIDs).map([& nodeIDToTargets](const auto& nodeID) {
        return nodeIDToTargets.get(nodeID);
    });
}

std::pair<GCRootedVector<Node*>, Element*> ElementTargetingController::findNodes(FloatPoint pointInRootView, bool shouldIgnorePointerEventsNone)
{
    RefPtr page = m_page.get();
    if (!page)
        return { };

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return { };

    auto* document = WTF::getPtr(mainFrame->document());
    if (!document)
        return { };

    RefPtr view = mainFrame->view();
    if (!view)
        return { };

    static constexpr OptionSet defaultHitTestOptions {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::DisallowUserAgentShadowContent,
        HitTestRequest::Type::CollectMultipleElements,
        HitTestRequest::Type::IncludeAllElementsUnderPoint
    };

    auto hitTestOptions = defaultHitTestOptions;
    if (shouldIgnorePointerEventsNone)
        hitTestOptions.add(HitTestRequest::Type::IgnoreCSSPointerEventsProperty);

    HitTestResult result { LayoutPoint { view->rootViewToContents(pointInRootView) } };
    document->hitTest(hitTestOptions, result);

    GCRootedVector<Node*> nodes;
    nodes.reserveInitialCapacity(result.listBasedTestResult().size());
    for (auto it = result.listBasedTestResult().begin(), end = result.listBasedTestResult().end(); it != end; ++it)
        nodes.append(WTF::getPtr(*it));
    return { WTF::move(nodes), WTF::getPtr(result.innerNonSharedElement()) };
}

static Element* searchForElementContainingTextInContainer(ContainerNode& container, const String& searchText)
{
    auto remainingRange = makeRangeSelectingNodeContents(container);
    while (is_lt(treeOrder(remainingRange.start, remainingRange.end))) {
        auto foundRange = findPlainText(remainingRange, searchText, {
            FindOption::DoNotRevealSelection,
            FindOption::DoNotSetSelection,
        });

        if (foundRange.collapsed())
            break;

        auto* target = commonInclusiveAncestor<ComposedTree>(foundRange);
        if (!target) {
            remainingRange.start = foundRange.end;
            continue;
        }

        CheckedPtr renderer = target->renderer();
        if (!renderer || renderer->style().isForceHidden()) {
            remainingRange.start = foundRange.end;
            continue;
        }

        return ancestorsOfType<Element>(*target).first();
    }

    return nullptr;
}

static Element* searchForElementContainingText(ContainerNode& container, const String& searchText)
{
    if (auto* target = searchForElementContainingTextInContainer(container, searchText))
        return target;

    auto documentElements = collectDocumentElementsFromChildFrames(container);
    for (auto* documentElement : documentElements) {
        if (auto* target = searchForElementContainingText(*documentElement, searchText))
            return target;
    }

    return nullptr;
}

static GCRootedVector<Node*> elementLineage(Element& element)
{
    GCRootedVector<Node*> lineage;
    for (auto& ancestor : lineageOfType<Element>(element))
        lineage.append(&ancestor);
    return lineage;
}

std::pair<GCRootedVector<Node*>, Element*> ElementTargetingController::findNodes(const String& searchText)
{
    auto* document = mainDocument();
    if (!document)
        return { };

    auto* documentElement = document->documentElement();
    if (!documentElement)
        return { };

    auto* foundElement = searchForElementContainingText(*documentElement, searchText);
    if (!foundElement)
        return { };

    while (!foundElement->document().isTopDocument())
        foundElement = foundElement->document().ownerElement();

    if (!foundElement) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto nodes = elementLineage(*foundElement);
    return { WTF::move(nodes), foundElement };
}

TargetedTextSearchResult ElementTargetingController::searchTextInLocalFrames(TargetedElementRequest&& request)
{
    RefPtr page = m_page;
    if (!page)
        return { };

    auto clearVisibilityAdjustmentScopes = clearVisibilityAdjustmentsIfNeeded(request, m_adjustedElements, mainDocument());
    auto includeNearbyElements = request.canIncludeNearbyElements ? IncludeNearbyElements::Yes : IncludeNearbyElements::No;
    auto& searchText = std::get<String>(request.data);

    TargetedTextSearchResult result;
    for (RefPtr frame = &page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;

        auto* document = localFrame->document();
        if (!document)
            continue;

        Vector<TargetedTextSearchItem> items;
        if (auto* foundElement = searchForElementContainingTextInContainer(*document, searchText)) {
            TargetedTextMatch match;
            if (localFrame->isMainFrame()) {
                auto nodes = elementLineage(*foundElement);
                match.targets = extractTargets(WTF::move(nodes), foundElement, CheckViewportAreaRatio::Yes, includeNearbyElements);
            }
            items.append(WTF::move(match));
        }

        for (auto& owner : descendantsOfType<HTMLFrameOwnerElement>(*document)) {
            if (RefPtr contentFrame = owner.contentFrame())
                items.append(contentFrame->frameID());
        }

        if (!items.isEmpty())
            result.itemsByFrame.add(localFrame->frameID(), WTF::move(items));
    }

    // Like findNodes(const String&), a match in a subframe targets the main document's element that contains the subframe.
    if (RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame())) {
        for (RefPtr subframe = mainFrame->tree().firstChild(); subframe; subframe = subframe->tree().nextSibling()) {
            auto* ownerElement = WTF::getPtr(subframe->ownerElement());
            if (!ownerElement)
                continue;

            auto nodes = elementLineage(*ownerElement);
            auto targets = extractTargets(WTF::move(nodes), ownerElement, CheckViewportAreaRatio::Yes, includeNearbyElements);
            if (!targets.isEmpty())
                result.targetsBySubframe.add(subframe->frameID(), WTF::move(targets));
        }
    }

    return result;
}

static TargetedFrameContent targetedFrameContent(Document& document)
{
    document.updateLayoutIgnorePendingStylesheets();

    auto* documentElement = document.documentElement();
    auto text = TextExtraction::extractRenderedTextPerFrame(document);
    return {
        .hasAudibleMedia = documentElement && hasAudibleMedia(*documentElement),
        .largestReplacedContentSizes = TextExtraction::extractLargestReplacedContentSizes(document),
        .mediaAndLinkURLs = documentElement ? collectMediaAndLinkURLs(*documentElement) : HashSet<URL> { },
        .renderedText = WTF::move(text.textWithReplacedContent),
        .screenReaderText = WTF::move(text.textWithoutReplacedContent),
    };
}

std::optional<TargetedFrameContent> ElementTargetingController::contentForLocalFrame(LocalFrame& frame)
{
    auto* document = frame.document();
    if (!document)
        return std::nullopt;

    return targetedFrameContent(*document);
}

std::pair<GCRootedVector<Node*>, Element*> ElementTargetingController::findNodes(const TargetedElementSelectors& selectors)
{
    auto [foundElement, selectorIncludingPseudo] = findElementFromSelectors(selectors);
    if (!foundElement)
        return { };

    return { { foundElement }, foundElement };
}

static GCRootedVector<Element*> filterRedundantNearbyTargets(GCRootedHashSet<Element*>&& unfilteredNearbyTargets)
{
    GCRootedHashMap<Element*, bool> shouldKeepCache;
    GCRootedVector<Element*> filteredResults;

    for (auto* originalTarget : unfilteredNearbyTargets) {
        GCRootedVector<Element*> ancestorsOfTarget;
        bool shouldKeep = true;
        for (auto& ancestor : ancestorsOfType<Element>(*originalTarget)) {
            if (unfilteredNearbyTargets.contains(&ancestor)) {
                shouldKeep = false;
                break;
            }

            if (auto entry = shouldKeepCache.find(&ancestor); entry != shouldKeepCache.end()) {
                shouldKeep = entry->value;
                break;
            }

            ancestorsOfTarget.append(&ancestor);
        }

        for (auto* ancestor : ancestorsOfTarget)
            shouldKeepCache.add(ancestor, shouldKeep);

        if (shouldKeep)
            filteredResults.append(originalTarget);
    }

    return filteredResults;
}

static IntRect absoluteBoundsForTargetAreaRatio(const Element& element, GCWeakHashMap<const Element, IntRect, WeakPtrImplWithEventTargetData>& cache)
{
    auto absoluteBoundingBoxRect = [&cache](const Element& element) {
        auto entry = cache.find(element);
        if (entry != cache.end())
            return entry->value;

        CheckedPtr renderer = element.renderer();
        if (!renderer)
            return IntRect { };

        auto bounds = renderer->absoluteBoundingBoxRect();
        cache.set(element, bounds);
        return bounds;
    };

    auto bounds = absoluteBoundingBoxRect(element);
    bool hasVisualOverflowX = false;
    bool hasVisualOverflowY = false;
    if (auto* style = element.renderStyle()) {
        hasVisualOverflowX = style->overflowX() == Overflow::Visible;
        hasVisualOverflowY = style->overflowY() == Overflow::Visible;
    }

    if (!hasVisualOverflowX && !hasVisualOverflowY)
        return bounds;

    IntRect absoluteBoundsOfChildren;
    for (auto& child : childrenOfType<Element>(element))
        absoluteBoundsOfChildren.uniteIfNonZero(absoluteBoundingBoxRect(child));

    if (absoluteBoundsOfChildren.isEmpty())
        return bounds;

    auto boundsIncludingChildren = unionRect(bounds, absoluteBoundsOfChildren);
    if (hasVisualOverflowX) {
        bounds.shiftXEdgeTo(boundsIncludingChildren.x());
        bounds.shiftMaxXEdgeTo(boundsIncludingChildren.maxX());
    }

    if (hasVisualOverflowY) {
        bounds.shiftYEdgeTo(boundsIncludingChildren.y());
        bounds.shiftMaxYEdgeTo(boundsIncludingChildren.maxY());
    }

    return bounds;
}

Vector<TargetedElementInfo> ElementTargetingController::extractTargets(GCRootedVector<Node*>&& nodesMoveIn, Element* innerElement, CheckViewportAreaRatio checkViewportAreaRatio, IncludeNearbyElements includeNearbyElements)
{
    const auto nodes = WTF::move(nodesMoveIn);
    RefPtr page = m_page.get();
    if (!page) {
        ASSERT_NOT_REACHED();
        return { };
    }

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto* document = WTF::getPtr(mainFrame->document());
    if (!document) {
        ASSERT_NOT_REACHED();
        return { };
    }

    RefPtr view = mainFrame->view();
    if (!view) {
        ASSERT_NOT_REACHED();
        return { };
    }

    auto* bodyElement = WTF::getPtr(document->body());
    if (!bodyElement) {
        ASSERT_NOT_REACHED();
        return { };
    }

    FloatSize viewportSize = view->baseLayoutViewportSize();
    auto viewportArea = viewportSize.area();
    if (!viewportArea)
        return { };

    auto* onlyMainElement = findOnlyMainElement(*bodyElement);
    auto candidates = [&] {
        GCRootedVector<Element*> elements(ReserveCapacityTag { }, nodes.size());
        for (auto* node : nodes) {
            if (auto* element = dynamicDowncast<Element>(node); element && isTargetCandidate(*element, onlyMainElement, innerElement))
                elements.append(element);
        }
        return elements;
    }();

    auto nearbyTargetAreaRatio = maximumAreaRatioForNearbyTargets(viewportArea);
    auto addOutOfFlowTargetClientRectIfNeeded = [&](Element& element) {
        if (auto rect = inflatedClientRectForAdjustmentRegionTracking(element, viewportArea))
            m_recentAdjustmentClientRects.set(element.nodeIdentifier(), *rect);
    };

    auto computeViewportAreaRatio = [&](IntRect boundingBox) {
        auto area = boundingBox.area<RecordOverflow>();
        return area.hasOverflowed() ? std::numeric_limits<float>::max() : area.value() / viewportArea;
    };

    GCRootedVector<Element*> targets; // The front-most target is last in this list.
    Region additionalRegionForNearbyElements;
    GCWeakHashMap<const Element, IntRect, WeakPtrImplWithEventTargetData> absoluteBoundsCache;

    // Prioritize parent elements over their children by traversing backwards over the candidates.
    // This allows us to target only the top-most container elements that satisfy the criteria.
    // While adding targets, we also accumulate additional regions, wherein we should report any
    // nearby targets.
    while (!candidates.isEmpty()) {
        auto* target = candidates.takeLast();
        CheckedPtr targetRenderer = target->renderer();
        auto targetBoundingBox = view->contentsToRootView(absoluteBoundsForTargetAreaRatio(*target, absoluteBoundsCache));
        auto targetAreaRatio = computeViewportAreaRatio(targetBoundingBox);

        auto hasOneRenderedChild = [](const Element& target) {
            CheckedPtr renderer = target.renderer();
            if (!renderer)
                return false;

            CheckedPtr firstChild = renderer->firstChild();
            return firstChild && firstChild == renderer->lastChild();
        };

        bool shouldSkipIrrelevantTarget = [&] {
            if (targetAreaRatio < minimumAreaRatioForElementToCoverViewport && !hasOneRenderedChild(*target))
                return false;

            CheckedRef style = targetRenderer->style();
            if (auto specifiedZIndexValue = style->specifiedZIndex().tryValue(); specifiedZIndexValue && *specifiedZIndexValue < 0)
                return true;

            return targetRenderer->isOutOfFlowPositioned()
                && (!style->hasBackground() || style->opacity().isTransparent())
                && targetRenderer->usedPointerEvents() == PointerEvents::None;
        }();

        if (shouldSkipIrrelevantTarget)
            continue;

        bool shouldAddTarget = [&] {
            if (targetAreaRatio <= 0)
                return false;

            if (targetRenderer->isFixedPositioned())
                return true;

            if (targetRenderer->isStickilyPositioned())
                return true;

            if (!target->firstElementChild())
                return true;

            return checkViewportAreaRatio == CheckViewportAreaRatio::No
                || (targetRenderer->isAbsolutelyPositioned() && targetAreaRatio < maximumAreaRatioForAbsolutelyPositionedContent(viewportArea))
                || (minimumAreaRatioForInFlowContent(viewportArea) < targetAreaRatio && targetAreaRatio < maximumAreaRatioForInFlowContent(viewportArea));
        }();

        if (!shouldAddTarget)
            continue;

        bool checkForNearbyTargets = includeNearbyElements == IncludeNearbyElements::Yes
            && targetRenderer->isOutOfFlowPositioned()
            && targetAreaRatio < nearbyTargetAreaRatio;

        if (checkForNearbyTargets && computeViewportAreaRatio(targetBoundingBox) < nearbyTargetAreaRatio)
            additionalRegionForNearbyElements.unite(targetBoundingBox);

        auto targetEncompassesOtherCandidate = [](Element& target, Element& candidate) {
            if (&target == &candidate)
                return true;

            Element* candidateOrHost = nullptr;
            if (auto* pseudo = dynamicDowncast<PseudoElement>(candidate))
                candidateOrHost = pseudo->hostElement();
            else
                candidateOrHost = &candidate;
            return candidateOrHost && target.isShadowIncludingInclusiveAncestorOf(candidateOrHost);
        };

        candidates.removeAllMatching([&](auto* candidate) {
            if (!targetEncompassesOtherCandidate(*target, *candidate))
                return false;

            if (checkForNearbyTargets) {
                auto boundingBox = candidate->boundingBoxInRootViewCoordinates();
                if (computeViewportAreaRatio(boundingBox) < nearbyTargetAreaRatio)
                    additionalRegionForNearbyElements.unite(boundingBox);
            }

            return true;
        });

        targets.append(target);
    }

    if (targets.isEmpty())
        return { };

    m_recentAdjustmentClientRectsCleanUpTimer.restart();

    ElementSelectorCache cache;
    Vector<TargetedElementInfo> results(ReserveCapacityTag { }, targets.size());
    for (auto* target : targets | std::views::reverse) {
        if (auto info = targetedElementInfo(*target, IsNearbyTarget::No, cache, m_adjustedElements)) {
            results.append(WTF::move(*info));
            addOutOfFlowTargetClientRectIfNeeded(*target);
        }
    }

    if (additionalRegionForNearbyElements.isEmpty())
        return results;

    auto nearbyTargets = [&] -> GCRootedVector<Element*> {
        GCRootedHashSet<Element*> results;
        CheckedPtr bodyRenderer = bodyElement->renderer();
        if (!bodyRenderer)
            return { };

        for (CheckedRef renderer : descendantsOfType<RenderElement>(*bodyRenderer)) {
            if (!renderer->isOutOfFlowPositioned())
                continue;

            auto* element = WTF::getPtr(renderer->element());
            if (!element)
                continue;

            bool elementIsAlreadyTargeted = targets.findIf([element](auto* target) {
                return target->isShadowIncludingInclusiveAncestorOf(element);
            }) != notFound;

            if (elementIsAlreadyTargeted)
                continue;

            if (results.contains(element))
                continue;

            if (nodes.contains(element))
                continue;

            if (!isTargetCandidate(*element, onlyMainElement, innerElement))
                continue;

            auto boundingBox = element->boundingBoxInRootViewCoordinates();
            if (boundingBox.width() <= minimumWidthForNearbyTarget)
                continue;

            if (boundingBox.height() <= minimumHeightForNearbyTarget)
                continue;

            if (!additionalRegionForNearbyElements.contains(boundingBox))
                continue;

            if (computeViewportAreaRatio(boundingBox) > nearbyTargetAreaRatio)
                continue;

            results.add(element);
        }

        return filterRedundantNearbyTargets(WTF::move(results));
    }();

    for (auto* element : nearbyTargets) {
        if (auto info = targetedElementInfo(*element, IsNearbyTarget::Yes, cache, m_adjustedElements)) {
            results.append(WTF::move(*info));
            addOutOfFlowTargetClientRectIfNeeded(*element);
        }
    }

    return results;
}

static inline Element& elementToAdjust(Element& element)
{
    if (auto* pseudoElement = dynamicDowncast<PseudoElement>(element)) {
        if (auto* host = pseudoElement->hostElement())
            return *host;
    }
    return element;
}

NODELETE static inline VisibilityAdjustment adjustmentToApply(Element& element)
{
    if (element.isAfterPseudoElement())
        return VisibilityAdjustment::AfterPseudo;

    if (element.isBeforePseudoElement())
        return VisibilityAdjustment::BeforePseudo;

    return VisibilityAdjustment::Subtree;
}

struct VisibilityAdjustmentResult {
    Element* adjustedElement { nullptr };
    bool invalidateSubtree { false };
    WTF_FORBID_HEAP_ALLOCATION;
};

static inline VisibilityAdjustmentResult adjustVisibilityIfNeeded(Element& element)
{
    auto& adjustedElement = elementToAdjust(element);
    auto adjustment = adjustmentToApply(element);
    auto currentAdjustment = adjustedElement.visibilityAdjustment();
    if (currentAdjustment.contains(adjustment))
        return { };

    adjustedElement.setVisibilityAdjustment(currentAdjustment | adjustment);
    return { &adjustedElement, adjustment == VisibilityAdjustment::Subtree };
}

bool ElementTargetingController::adjustVisibility(Vector<TargetedElementAdjustment>&& adjustments)
{
    RefPtr page = m_page.get();
    if (!page)
        return false;

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return false;

    RefPtr frameView = mainFrame->view();
    if (!frameView)
        return false;

    FloatSize viewportSize = frameView->baseLayoutViewportSize();
    auto viewportArea = viewportSize.area();
    if (!viewportArea)
        return false;

    Region newAdjustmentRegion;
    for (auto& [identifiers, selectors] : borrow(adjustments)) {
        auto [nodeID, documentID] = identifiers;
        auto rect = m_recentAdjustmentClientRects.get(nodeID);
        if (rect.isEmpty())
            continue;

        if (auto* target = dynamicDowncast<Element>(Node::fromIdentifier(identifiers.first)); target && target->isInVisibilityAdjustmentSubtree()) {
            // This target's visibility has already been adjusted; avoid treating it as a new region.
            continue;
        }

        newAdjustmentRegion.unite(rect);
    }

    m_repeatedAdjustmentClientRegion.unite(intersect(m_adjustmentClientRegion, newAdjustmentRegion));
    m_adjustmentClientRegion.unite(newAdjustmentRegion);

    GCRootedVector<Element*> elements(ReserveCapacityTag { }, adjustments.size());
    for (auto& [identifiers, selectors] : borrow(adjustments)) {
        auto [nodeID, documentID] = identifiers;
        auto* element = dynamicDowncast<Element>(Node::fromIdentifier(nodeID));
        if (!element)
            continue;

        if (element->document().identifier() != documentID)
            continue;

        elements.append(element);
        if (m_additionalAdjustmentCount < maximumNumberOfAdditionalAdjustments) {
            m_visibilityAdjustmentSelectors.append({ nodeID, WTF::move(selectors) });
            m_additionalAdjustmentCount++;
        }
    }

    bool changed = false;
    for (auto* element : elements) {
        CheckedPtr renderer = element->renderer();
        if (!renderer)
            continue;

        auto [adjustedElement, invalidateSubtree] = adjustVisibilityIfNeeded(*element);
        if (!adjustedElement)
            continue;

        changed = true;

        if (invalidateSubtree)
            adjustedElement->invalidateStyleAndRenderersForSubtree();
        else
            adjustedElement->invalidateStyle();
        m_adjustedElements.add(*element);
        m_documentsAffectedByVisibilityAdjustment.add(element->document());
    }

    if (changed)
        dispatchVisibilityAdjustmentStateDidChange();

    return changed;
}

static void adjustRegionAfterViewportSizeChange(Region& region, FloatSize oldSize, FloatSize newSize)
{
    if (region.isEmpty())
        return;

    bool shouldRebuildRegion = false;
    auto adjustedRects = region.rects().map([&](auto rect) {
        auto distanceToLeftEdge = std::max<float>(0, rect.x());
        auto distanceToTopEdge = std::max<float>(0, rect.y());
        auto distanceToRightEdge = std::max<float>(0, oldSize.width() - rect.maxX());
        auto distanceToBottomEdge = std::max<float>(0, oldSize.height() - rect.maxY());
        float widthDelta = newSize.width() - oldSize.width();
        float heightDelta = newSize.height() - oldSize.height();

        FloatRect adjustedRect = rect;
        if (widthDelta) {
            if (std::abs(distanceToLeftEdge - distanceToRightEdge) < minimumDistanceToConsiderEdgesEquidistant)
                adjustedRect.inflateX(widthDelta / 2);
            else if (distanceToRightEdge < distanceToLeftEdge)
                adjustedRect.move(widthDelta, 0);
        }

        if (heightDelta) {
            if (std::abs(distanceToTopEdge - distanceToBottomEdge) < minimumDistanceToConsiderEdgesEquidistant)
                adjustedRect.inflateY(heightDelta / 2);
            else if (distanceToBottomEdge < distanceToTopEdge)
                adjustedRect.move(0, heightDelta);
        }

        auto enclosingAdjustedRect = enclosingIntRect(adjustedRect);
        if (enclosingAdjustedRect != rect)
            shouldRebuildRegion |= true;

        return enclosingAdjustedRect;
    });

    if (!shouldRebuildRegion)
        return;

    region = { };

    for (auto newRect : adjustedRects)
        region.unite(newRect);
}

void ElementTargetingController::adjustVisibilityInRepeatedlyTargetedRegions(Document& document)
{
    if (auto* frame = document.frame(); !frame || !frame->isMainFrame())
        return;

    RefPtr frameView = document.view();
    if (!frameView)
        return;

    CheckedPtr renderView = document.renderView();
    if (!renderView)
        return;

    auto* bodyElement = document.body();
    if (!bodyElement)
        return;

    auto previousViewportSize = std::exchange(m_viewportSizeForVisibilityAdjustment, frameView->baseLayoutViewportSize());
    if (previousViewportSize != m_viewportSizeForVisibilityAdjustment) {
        adjustRegionAfterViewportSizeChange(m_adjustmentClientRegion, previousViewportSize, m_viewportSizeForVisibilityAdjustment);
        adjustRegionAfterViewportSizeChange(m_repeatedAdjustmentClientRegion, previousViewportSize, m_viewportSizeForVisibilityAdjustment);
    }

    if (RefPtr loader = document.loader(); loader && !m_didCollectInitialAdjustments) {
        m_initialVisibilityAdjustmentSelectors = loader->visibilityAdjustmentSelectors();
        m_visibilityAdjustmentSelectors.appendVector(m_initialVisibilityAdjustmentSelectors.map([](auto& selectors) -> std::pair<Markable<NodeIdentifier>, TargetedElementSelectors> {
            return { std::nullopt, selectors };
        }));
        m_startTimeForSelectorBasedVisibilityAdjustment = ApproximateTime::now();
        m_didCollectInitialAdjustments = true;
    }

    if (!m_visibilityAdjustmentSelectors.isEmpty()) {
        if (ApproximateTime::now() - m_startTimeForSelectorBasedVisibilityAdjustment <= selectorBasedVisibilityAdjustmentThrottlingTimeLimit)
            applyVisibilityAdjustmentFromSelectors();
        else if (!m_selectorBasedVisibilityAdjustmentTimer.isActive())
            m_selectorBasedVisibilityAdjustmentTimer.startOneShot(selectorBasedVisibilityAdjustmentInterval);
    }

    if (m_repeatedAdjustmentClientRegion.isEmpty())
        return;

    auto* onlyMainElement = findOnlyMainElement(*bodyElement);

    auto visibleDocumentRect = frameView->windowToContents(frameView->windowClipRect());
    GCRootedVector<Element*> elementsToAdjust;
    for (CheckedRef renderer : descendantsOfType<RenderElement>(*renderView)) {
        if (!renderer->isOutOfFlowPositioned())
            continue;

        auto* element = WTF::getPtr(renderer->element());
        if (!element)
            continue;

        if (!renderer->isVisibleInDocumentRect(visibleDocumentRect))
            continue;

        if (!m_repeatedAdjustmentClientRegion.contains(enclosingIntRect(computeClientRect(renderer.get()))))
            continue;

        if (!isTargetCandidate(*element, onlyMainElement))
            continue;

        elementsToAdjust.append(element);
    }

    if (elementsToAdjust.isEmpty())
        return;

    for (auto* element : elementsToAdjust) {
        auto [adjustedElement, invalidateSubtree] = adjustVisibilityIfNeeded(*element);
        if (!adjustedElement)
            continue;

        if (invalidateSubtree)
            adjustedElement->invalidateStyleAndRenderersForSubtree();
        else
            adjustedElement->invalidateStyle();
        m_adjustedElements.add(*element);
        m_documentsAffectedByVisibilityAdjustment.add(element->document());
    }

    dispatchVisibilityAdjustmentStateDidChange();
}

static std::pair<String, VisibilityAdjustment> resolveSelectorToQuery(const String& selectorIncludingPseudo)
{
    auto components = selectorIncludingPseudo.splitAllowingEmptyEntries("::"_s);
    if (components.size() == 1)
        return { components.first(), VisibilityAdjustment::Subtree };

    if (components.size() == 2) {
        auto pseudo = components.last();
        if (equalLettersIgnoringASCIICase(pseudo, "after"_s))
            return { components.first(), VisibilityAdjustment::AfterPseudo };

        if (equalLettersIgnoringASCIICase(pseudo, "before"_s))
            return { components.first(), VisibilityAdjustment::BeforePseudo };
    }

    return { { }, VisibilityAdjustment::Subtree };
}

void ElementTargetingController::applyVisibilityAdjustmentFromSelectors()
{
    if (m_visibilityAdjustmentSelectors.isEmpty())
        return;

    RefPtr page = m_page.get();
    if (!page)
        return;

    auto* document = mainDocument();
    if (!document)
        return;

    document->updateLayoutIgnorePendingStylesheets();

    auto viewportArea = m_viewportSizeForVisibilityAdjustment.area();
    Region adjustmentRegion;
    Vector<String> matchingSelectors;
    for (auto& [identifier, selectorsForElementIncludingShadowHosts] : borrow(m_visibilityAdjustmentSelectors)) {
        auto [element, selectorIncludingPseudo] = findElementFromSelectors(selectorsForElementIncludingShadowHosts);
        if (!element)
            continue;

        auto [selector, adjustment] = resolveSelectorToQuery(selectorIncludingPseudo);
        auto currentAdjustment = element->visibilityAdjustment();
        if (currentAdjustment.contains(adjustment))
            continue;

        element->setVisibilityAdjustment(currentAdjustment | adjustment);

        if (adjustment == VisibilityAdjustment::Subtree)
            element->invalidateStyleAndRenderersForSubtree();
        else
            element->invalidateStyle();

        m_adjustedElements.add(*element);
        m_documentsAffectedByVisibilityAdjustment.add(element->document());

        if (auto clientRect = inflatedClientRectForAdjustmentRegionTracking(*element, viewportArea))
            adjustmentRegion.unite(*clientRect);

        matchingSelectors.append(WTF::move(selectorIncludingPseudo));
    }

    if (!adjustmentRegion.isEmpty())
        m_adjustmentClientRegion.unite(adjustmentRegion);

    if (matchingSelectors.isEmpty())
        return;

    dispatchVisibilityAdjustmentStateDidChange();
    page->chrome().client().didAdjustVisibilityWithSelectors(WTF::move(matchingSelectors));
}

ElementTargetingController::FindElementFromSelectorsResult ElementTargetingController::findElementFromSelectors(const TargetedElementSelectors& selectorsForElementIncludingShadowHosts)
{
    if (selectorsForElementIncludingShadowHosts.isEmpty())
        return { };

    auto* document = mainDocument();
    if (!document)
        return { };

    return findElementFromSelectors(*document, selectorsForElementIncludingShadowHosts);
}

ElementTargetingController::FindElementFromSelectorsResult ElementTargetingController::findElementFromSelectors(Document& document, const TargetedElementSelectors& selectorsForElementIncludingShadowHosts)
{
    ContainerNode* containerToQuery = &document;
    size_t indexOfSelectorToQuery = 0;
    for (auto& selectorsToQuery : borrow(selectorsForElementIncludingShadowHosts)) {
        bool isLastTarget = ++indexOfSelectorToQuery == selectorsForElementIncludingShadowHosts.size();
        Element* currentTarget = nullptr;
        for (auto& selectorIncludingPseudo : selectorsToQuery) {
            auto [selector, adjustment] = resolveSelectorToQuery(selectorIncludingPseudo);
            if (selector.isEmpty()) {
                // FIXME: Handle the case where the full selector is `::after|before`.
                continue;
            }

            auto queryResult = containerToQuery->querySelector(selector);
            if (queryResult.hasException())
                continue;

            auto* element = WTF::getPtr(queryResult.releaseReturnValue());
            if (!element)
                continue;

            CheckedPtr renderer = element->renderer();
            if (!renderer)
                continue;

            if (adjustment == VisibilityAdjustment::AfterPseudo && !element->afterPseudoElement())
                continue;

            if (adjustment == VisibilityAdjustment::BeforePseudo && !element->beforePseudoElement())
                continue;

            if (isLastTarget) {
                if (computeClientRect(*renderer).isEmpty())
                    return { };

                return { element, selectorIncludingPseudo };
            }

            currentTarget = element;
            break;
        }

        if (!currentTarget) {
            // We failed to resolve the targeted element, or one of its shadow hosts.
            break;
        }

        if (isLastTarget) {
            // We resolved the final targeted element.
            break;
        }

        auto* nextShadowRoot = currentTarget->shadowRoot();
        if (!nextShadowRoot)
            break;

        // Continue the search underneath the next shadow root.
        containerToQuery = nextShadowRoot;
    }

    return { };
}

void ElementTargetingController::reset()
{
    m_adjustmentClientRegion = { };
    m_repeatedAdjustmentClientRegion = { };
    m_viewportSizeForVisibilityAdjustment = { };
    m_adjustedElements = { };
    m_visibilityAdjustmentSelectors = { };
    m_initialVisibilityAdjustmentSelectors = { };
    m_didCollectInitialAdjustments = false;
    m_additionalAdjustmentCount = 0;
    m_selectorBasedVisibilityAdjustmentTimer.stop();
    m_startTimeForSelectorBasedVisibilityAdjustment = { };
    m_recentAdjustmentClientRectsCleanUpTimer.stop();
    cleanUpAdjustmentClientRects();
}

void ElementTargetingController::didChangeMainDocument(Document* newDocument)
{
    m_shouldRecomputeAdjustedElements = newDocument && m_documentsAffectedByVisibilityAdjustment.contains(*newDocument);
}

bool ElementTargetingController::resetVisibilityAdjustments(const Vector<TargetedElementIdentifiers>& identifiers)
{
    RefPtr page = m_page.get();
    if (!page)
        return false;

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return false;

    RefPtr frameView = mainFrame->view();
    if (!frameView)
        return false;

    auto* document = WTF::getPtr(mainFrame->document());
    if (!document)
        return false;

    document->updateLayoutIgnorePendingStylesheets();

    GCRootedHashSet<Element*> elementsToReset;
    if (identifiers.isEmpty()) {
        elementsToReset.reserveInitialCapacity(m_adjustedElements.computeSize());
        for (auto& weakElement : m_adjustedElements) {
            if (auto* element = weakElement.get())
                elementsToReset.add(element);
        }
        m_adjustedElements.clear();
    } else {
        elementsToReset.reserveInitialCapacity(identifiers.size());
        for (auto [nodeID, documentID] : identifiers) {
            auto* element = dynamicDowncast<Element>(Node::fromIdentifier(nodeID));
            if (!element)
                continue;

            if (element->document().identifier() != documentID)
                continue;

            if (!m_adjustedElements.remove(*element))
                continue;

            elementsToReset.add(element);
        }
    }

    if (RefPtr loader = document->loader(); loader && !identifiers.isEmpty()) {
        m_initialVisibilityAdjustmentSelectors.removeAllMatching([&](auto& selectors) {
            auto* foundElement = findElementFromSelectors(selectors).element;
            return foundElement && elementsToReset.contains(foundElement);
        });
        m_visibilityAdjustmentSelectors = m_initialVisibilityAdjustmentSelectors.map([](auto& selectors) -> std::pair<Markable<NodeIdentifier>, TargetedElementSelectors> {
            return { std::nullopt, selectors };
        });
    } else {
        // There are no initial adjustments after resetting.
        m_visibilityAdjustmentSelectors = { };
        m_initialVisibilityAdjustmentSelectors = { };
    }
    m_additionalAdjustmentCount = 0;
    m_didCollectInitialAdjustments = true;

    if (elementsToReset.isEmpty())
        return false;

    bool changed = false;
    for (auto* element : elementsToReset) {
        auto& adjustedElement = elementToAdjust(*element);
        auto adjustment = adjustmentToApply(*element);
        auto currentAdjustment = adjustedElement.visibilityAdjustment();
        if (!currentAdjustment.contains(adjustment))
            continue;

        adjustedElement.setVisibilityAdjustment(currentAdjustment - adjustment);
        if (adjustment == VisibilityAdjustment::Subtree)
            adjustedElement.invalidateStyleAndRenderersForSubtree();
        else
            adjustedElement.invalidateStyle();
        changed = true;
    }

    m_viewportSizeForVisibilityAdjustment = frameView->baseLayoutViewportSize();
    m_repeatedAdjustmentClientRegion = { };
    m_adjustmentClientRegion = { };

    if (changed && !m_adjustedElements.computeIsEmpty()) {
        document->updateLayoutIgnorePendingStylesheets();
        auto viewportArea = m_viewportSizeForVisibilityAdjustment.area();
        for (auto& weakElement : m_adjustedElements) {
            auto* element = weakElement.get();
            if (!element)
                continue;
            if (auto rect = inflatedClientRectForAdjustmentRegionTracking(*element, viewportArea))
                m_adjustmentClientRegion.unite(*rect);
        }
    }

    if (changed)
        dispatchVisibilityAdjustmentStateDidChange();

    return changed;
}

uint64_t ElementTargetingController::numberOfVisibilityAdjustmentRects()
{
    RefPtr page = m_page.get();
    if (!page)
        return 0;

    if (!page->hasEverSetVisibilityAdjustment() && !m_shouldRecomputeAdjustedElements)
        return 0;

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return 0;

    auto* document = mainFrame->document();
    if (!document)
        return 0;

    document->updateLayoutIgnorePendingStylesheets();

    recomputeAdjustedElementsIfNeeded();

    Vector<FloatRect> clientRects(ReserveCapacityTag { }, m_adjustedElements.computeSize());

    unsigned numberOfParentedEmptyOrNonRenderedElements = 0;
    for (auto& weakElement : m_adjustedElements) {
        auto* element = weakElement.get();
        if (!element || !element->isConnected())
            continue;

        CheckedPtr renderer = element->renderer();
        if (!renderer) {
            numberOfParentedEmptyOrNonRenderedElements++;
            continue;
        }

        auto clientRect = computeClientRect(*renderer);
        if (clientRect.isEmpty()) {
            numberOfParentedEmptyOrNonRenderedElements++;
            continue;
        }

        clientRects.append(clientRect);
    }

    // Sort by area in descending order so that we don't double-count fully overlapped elements.
    std::ranges::sort(clientRects, std::ranges::greater { }, &FloatRect::area);

    Region adjustedRegion;
    uint64_t numberOfRects = 0;

    for (auto rect : clientRects) {
        auto enclosingRect = enclosingIntRect(rect);
        if (adjustedRegion.contains(enclosingRect))
            continue;

        numberOfRects++;
        adjustedRegion.unite(enclosingRect);
    }

    return numberOfParentedEmptyOrNonRenderedElements + numberOfRects;
}

void ElementTargetingController::recomputeAdjustedElementsIfNeeded()
{
    if (!m_shouldRecomputeAdjustedElements)
        return;

    m_shouldRecomputeAdjustedElements = false;

    auto* mainDocument = this->mainDocument();
    if (!mainDocument)
        return;

    auto* documentElement = mainDocument->documentElement();
    if (!documentElement)
        return;

    for (auto& element : descendantsOfType<Element>(*documentElement)) {
        auto adjustment = element.visibilityAdjustment();
        if (adjustment.isEmpty())
            continue;

        if (adjustment.contains(VisibilityAdjustment::Subtree))
            m_adjustedElements.add(element);

        if (adjustment.contains(VisibilityAdjustment::AfterPseudo)) {
            if (auto* afterPseudo = element.afterPseudoElement())
                m_adjustedElements.add(*afterPseudo);
        }

        if (adjustment.contains(VisibilityAdjustment::BeforePseudo)) {
            if (auto* beforePseudo = element.beforePseudoElement())
                m_adjustedElements.add(*beforePseudo);
        }
    }
}

void ElementTargetingController::cleanUpAdjustmentClientRects()
{
    m_recentAdjustmentClientRects = { };
}

void ElementTargetingController::dispatchVisibilityAdjustmentStateDidChange()
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    page->forEachDocument([](auto& document) {
        document.visibilityAdjustmentStateDidChange();
    });
}

Document* ElementTargetingController::mainDocument() const
{
    auto* page = m_page.get();
    if (!page)
        return nullptr;

    auto* mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return nullptr;

    return WTF::getPtr(mainFrame->document());
}

void ElementTargetingController::selectorBasedVisibilityAdjustmentTimerFired()
{
    applyVisibilityAdjustmentFromSelectors();
}

bool ElementTargetingController::paintSnapshotIgnoringVisibilityAdjustment(NodeIdentifier nodeID, ScriptExecutionContextIdentifier documentID, NOESCAPE const Function<void(LocalFrame&, Element&, const IntRect&)>& paintSnapshot)
{
    RefPtr page = m_page;
    if (!page)
        return false;

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(page->mainFrame());
    if (!mainFrame)
        return false;

    auto* element = dynamicDowncast<Element>(Node::fromIdentifier(nodeID));
    if (!element)
        return false;

    RefPtr frameView = mainFrame->view();
    if (!frameView)
        return false;

    if (!element->document().isTopDocument())
        return false;

    if (element->document().identifier() != documentID)
        return false;

    ClearVisibilityAdjustmentForScope clearAdjustmentScope { *element };
    element->document().updateLayoutIgnorePendingStylesheets();

    CheckedPtr renderer = element->renderer();
    if (!renderer)
        return false;

    if (!renderer->isRenderReplaced() && !renderer->firstChild() && !Style::hasImageInAnyLayer(renderer->style().backgroundLayers()))
        return false;

    auto backgroundColor = frameView->baseBackgroundColor();
    frameView->setBaseBackgroundColor(Color::transparentBlack);
    auto resetPaintingState = makeScopeExit([frameView, backgroundColor]() mutable {
        frameView->setBaseBackgroundColor(WTF::move(backgroundColor));
    });

    auto snapshotRect = renderer->absoluteBoundingBoxRect();
    if (snapshotRect.isEmpty())
        return false;

    paintSnapshot(*mainFrame, *element, snapshotRect);
    return true;
}

RefPtr<NativeImage> ElementTargetingController::snapshotIgnoringVisibilityAdjustment(NodeIdentifier nodeID, ScriptExecutionContextIdentifier documentID)
{
    RefPtr<NativeImage> image;
    paintSnapshotIgnoringVisibilityAdjustment(nodeID, documentID, [&](LocalFrame& mainFrame, Element& element, const IntRect& snapshotRect) {
        auto buffer = snapshotFrameRect(mainFrame, snapshotRect, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() }, &element);
        image = ImageBuffer::sinkIntoNativeImage(WTF::move(buffer));
    });
    return image;
}

} // namespace WebCore
