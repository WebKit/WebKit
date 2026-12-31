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
#include "TextExtraction.h"

#include "AXObjectCache.h"
#include "AccessibilityObject.h"
#include "BoundaryPointInlines.h"
#include "CachedImage.h"
#include "ColorBlending.h"
#include "ColorLuminance.h"
#include "CommonVM.h"
#include "ComposedTreeIterator.h"
#include "ContainerNodeInlines.h"
#include "DocumentPage.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "Editing.h"
#include "Editor.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementChildIteratorInlines.h"
#include "ElementInlines.h"
#include "EventHandler.h"
#include "EventListenerMap.h"
#include "EventNames.h"
#include "ExceptionCode.h"
#include "ExceptionOr.h"
#include "FocusController.h"
#include "FrameSelection.h"
#include "GeometryUtilities.h"
#include "HTMLAnchorElement.h"
#include "HTMLBodyElement.h"
#include "HTMLButtonElement.h"
#include "HTMLCanvasElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLHeadingElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLLIElement.h"
#include "HTMLLabelElement.h"
#include "HTMLMediaElement.h"
#include "HTMLNames.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "HTMLTableCaptionElement.h"
#include "HTMLTableCellElement.h"
#include "HTMLTableElement.h"
#include "HTMLTableRowElement.h"
#include "HTMLTableSectionElement.h"
#include "HTMLVideoElement.h"
#include "HandleUserInputEventResult.h"
#include "HighlightRegistry.h"
#include "HitTestResult.h"
#include "ICUSearcher.h"
#include "Image.h"
#include "ImageOverlay.h"
#include "JSNode.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "NodeList.h"
#include "NodeTraversal.h"
#include "Page.h"
#include "PlatformKeyboardEvent.h"
#include "PlatformMouseEvent.h"
#include "PositionInlines.h"
#include "PseudoElement.h"
#include "RenderAncestorIterator.h"
#include "RenderBox.h"
#include "RenderBoxInlines.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderIFrame.h"
#include "RenderLayer.h"
#include "RenderLayerModelObject.h"
#include "RenderLayerScrollableArea.h"
#include "RenderObjectInlines.h"
#include "RenderSVGInlineText.h"
#include "RenderView.h"
#include "SVGElementTypeHelpers.h"
#include "SVGRenderingContext.h"
#include "SVGSVGElement.h"
#include "SVGTitleElement.h"
#include "SVGTransformComputation.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SimpleRange.h"
#include "StaticRange.h"
#include "StringEntropyHelpers.h"
#include "StyleFillLayers.h"
#include "StyleImage.h"
#include "StyleTextDecorationLine.h"
#include "Text.h"
#include "TextIterator.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "UserGestureIndicator.h"
#include "UserTypingGestureIndicator.h"
#include "VisibleSelection.h"
#include "WritingMode.h"
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSCJSValue.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/JSString.h>
#include <JavaScriptCore/RegularExpression.h>
#include <ranges>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <wtf/Borrow.h>
#include <wtf/Box.h>
#include <wtf/RunLoop.h>
#include <wtf/Scope.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/unicode/CharacterNames.h>

#if ENABLE(DATA_DETECTION)
#include "DataDetection.h"
#endif

namespace WebCore::TextExtraction {

using namespace JSC;

static String normalizeText(const String& string, unsigned maxDescriptionLength = 512)
{
    auto result = foldQuoteMarks(string);
    result = makeStringByReplacingAll(result, '"', "'"_s);
    result = makeStringByReplacingAll(result, '\r', ""_s);
    result = makeStringByReplacingAll(result, '\n', " "_s);
    result = result.simplifyWhiteSpace(isASCIIWhitespace);
    if (result.length() <= maxDescriptionLength)
        return result;

    return makeString(result.left(maxDescriptionLength / 2 - 2), "..."_s, result.right(maxDescriptionLength / 2 - 1));
}

static String wrapWithDoubleQuotes(StringView text)
{
    return makeString(u"“", text, u"”");
}

static constexpr auto minimumClassOrIdLength = 6;
static constexpr auto maximumClassOrIdLength = 24;

NODELETE static bool isCandidateClassOrId(StringView text)
{
    if (text.length() < minimumClassOrIdLength)
        return false;

    if (text.length() > maximumClassOrIdLength)
        return false;

    return StringEntropyHelpers::isProbablyHumanReadable(text);
}

static constexpr auto minOpacityToConsiderVisible = 0.05;

enum class IncludeTextInAutoFilledControls : bool { No, Yes };

using TextNodesAndText = Vector<std::pair<Ref<Text>, String>>;
using TextAndSelectedRange = std::pair<String, std::optional<CharacterRange>>;
using TextAndSelectedRangeMap = HashMap<Ref<Text>, TextAndSelectedRange>;

static constexpr OptionSet behaviorsForTextExtraction {
    TextIteratorBehavior::EntersTextControls,
    TextIteratorBehavior::TraversesFlatTree
};

NODELETE static bool hasEnclosingAutoFilledInput(Node& node)
{
    auto* input = dynamicDowncast<HTMLInputElement>(node.shadowHost());
    if (!input)
        return false;

    return input->autofilled() || input->autofilledAndViewable() || input->autofilledAndObscured();
}

static inline TextNodesAndText collectText(const SimpleRange& range, IncludeTextInAutoFilledControls includeTextInAutoFilledControls)
{
    TextNodesAndText nodesAndText;
    RefPtr<Text> lastTextNode;
    StringBuilder textForLastTextNode;

    auto emitTextForLastNode = [&] {
        auto text = makeStringByReplacingAll(textForLastTextNode.toString(), noBreakSpace, ' ');
        if (text.isEmpty())
            return;
        nodesAndText.append({ lastTextNode.releaseNonNull(), WTF::move(text) });
    };

    for (TextIterator iterator { range, behaviorsForTextExtraction }; !iterator.atEnd(); iterator.advance()) {
        if (iterator.text().isEmpty())
            continue;

        RefPtr node = iterator.node();
        if (!node) {
            textForLastTextNode.append(iterator.text());
            continue;
        }

        if (includeTextInAutoFilledControls == IncludeTextInAutoFilledControls::No && hasEnclosingAutoFilledInput(*node))
            continue;

        RefPtr textNode = dynamicDowncast<Text>(*node);
        if (!textNode) {
            textForLastTextNode.append(iterator.text());
            continue;
        }

        if (!lastTextNode)
            lastTextNode = textNode;

        if (lastTextNode == textNode) {
            textForLastTextNode.append(iterator.text());
            continue;
        }

        emitTextForLastNode();
        textForLastTextNode.clear();
        textForLastTextNode.append(iterator.text());
        lastTextNode = textNode;
    }

    if (lastTextNode)
        emitTextForLastNode();

    return nodesAndText;
}

NODELETE static String stringOnlyIfHumanReadable(const String& string)
{
    if (StringEntropyHelpers::isProbablyHumanReadable(string))
        return string;
    return { };
}

String shortenedURLString(const URL& url)
{
    auto shortenedURL = StringEntropyHelpers::removeHighEntropyComponents(url);
    if (shortenedURL.protocolIsFile()) {
        String lastComponent;
        String secondToLastComponent;
        for (auto component : shortenedURL.path().split('/')) {
            std::swap(secondToLastComponent, lastComponent);
            lastComponent = component.toString();
        }

        if (!secondToLastComponent.isEmpty())
            shortenedURL.setPath(makeString(WTF::move(secondToLastComponent), '/', WTF::move(lastComponent)));

        return shortenedURL.path().toString();
    }

    String shortenedString = shortenedURL.string();
    if (!shortenedURL.protocolIsInHTTPFamily())
        return shortenedString;

    if (auto endOfProtocol = shortenedString.find("://"_s); endOfProtocol != notFound)
        shortenedString = shortenedString.substring(endOfProtocol + 3);

    if (shortenedString.endsWith('/'))
        shortenedString = shortenedString.left(shortenedString.length() - 1);

    return shortenedString;
}

static void addBoxShadowIfNeeded(Node& node, const String& colorAsString)
{
    Ref document = node.document();
    if (!document->settings().textExtractionDebugUIEnabled())
        return;

    RefPtr element = lineageOfType<HTMLElement>(node).first();
    if (!element)
        return;

    if (element == document->body())
        return;

    auto styleValue = makeString("0 0 20px "_s, colorAsString, ", inset 0 0 8px "_s, colorAsString);
    element->setInlineStyleProperty(CSSPropertyID::BoxShadow, styleValue, IsImportant::Yes);

    auto relatedElementAttributes = std::array {
        HTMLNames::aria_labeledbyAttr.get(),
        HTMLNames::aria_labelledbyAttr.get(),
        HTMLNames::aria_describedbyAttr.get()
    };

    for (auto& attributeName : relatedElementAttributes) {
        if (RefPtr otherElement = dynamicDowncast<HTMLElement>(element->elementForAttributeInternal(attributeName).get()))
            otherElement->setInlineStyleProperty(CSSPropertyID::BoxShadow, styleValue, IsImportant::Yes);
    }
}

using ClientNodeAttributesMap = WeakHashMap<Node, HashMap<String, String>, WeakPtrImplWithEventTargetData>;

static constexpr unsigned maxExtractionRecursionDepth = 255;

struct TraversalContext {
    const Request originalRequest;
    const ClientNodeAttributesMap clientNodeAttributes;
    const TextAndSelectedRangeMap visibleText;
    const HashSet<Ref<Node>> nodesToSkip;
    const RefPtr<Node> contextMenuTargetNode;
    const std::optional<FloatRect> rectInRootView;
    const FrameIdentifier frameIdentifier;
    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> enclosingBlocks;
    HashMap<Ref<Node>, unsigned> enclosingBlockNumberMap;
    HashSet<Ref<Node>> additionalContainersToCollect;
    HashSet<Ref<Node>> visualProxiesToSkip;
    Vector<Ref<HTMLInputElement>> transparentControlsToExtract;
    unsigned inAdditionalContainerToCollectCount { 0 };
    unsigned inCollectedClickableControlCount { 0 };
    unsigned depth { 0 };
    Vector<bool, 1> hasOverflowItemsStack;
    Vector<unsigned, 2> visualBlockContainerStack { 0 };
    unsigned nextVisualBlockContainerNumber { 1 };
    unsigned onlyCollectTextAndLinksCount { 0 };
    bool mergeParagraphs { false };
    bool skipNearlyTransparentContent { false };
    bool detectTextWithUncertainVisibility { false };
    NodeIdentifierInclusion nodeIdentifierInclusion { NodeIdentifierInclusion::None };
    bool includeAccessibilityAttributes { false };
    unsigned visibleTextLength { 0 };
    HashSet<Ref<ContainerNode>> treeScopeRootsWithIndexedLabels { };
    HashMap<Ref<const HTMLTableElement>, bool> dataTableCache { };
    HashMap<Ref<HTMLElement>, Vector<Ref<HTMLLabelElement>>> labelsByControl { };

    NODELETE inline bool shouldIncludeNodeWithRect(const FloatRect& rect) const
    {
        return !rectInRootView || rectInRootView->intersects(rect);
    }

    NODELETE inline bool isCollectingSubtreeOutsideRect() const
    {
        return inAdditionalContainerToCollectCount || inCollectedClickableControlCount;
    }

    NODELETE unsigned currentVisualBlockContainerNumber() const
    {
        return visualBlockContainerStack.isEmpty() ? 0 : visualBlockContainerStack.last();
    }

    void pushEnclosingBlock(Node& node)
    {
        enclosingBlocks.append(node);
        enclosingBlockNumberMap.add(node, 1 + enclosingBlockNumberMap.size());
    }

    unsigned enclosingBlockNumber() const
    {
        if (enclosingBlocks.isEmpty())
            return 0;

        return enclosingBlockNumberMap.get(*enclosingBlocks.last());
    }

    void popEnclosingBlock()
    {
        enclosingBlocks.removeLast();
    }

    std::span<const Ref<HTMLLabelElement>> labelsForControl(HTMLElement& control)
    {
        Ref treeScopeRoot = control.treeScope().rootNode();
        if (treeScopeRootsWithIndexedLabels.add(treeScopeRoot).isNewEntry) {
            for (Ref label : descendantsOfType<HTMLLabelElement>(treeScopeRoot)) {
                if (RefPtr labeledControl = label->control())
                    labelsByControl.ensure(labeledControl.releaseNonNull(), [] { return Vector<Ref<HTMLLabelElement>> { }; }).iterator->value.append(WTF::move(label));
            }
        }

        Borrow labels { labelsByControl };
        auto iterator = labels->find(control);
        if (iterator == labels->end())
            return { };

        return iterator->value.span();
    }
};

static RefPtr<ShadowRoot> authorShadowRoot(Node& node)
{
    RefPtr element = dynamicDowncast<Element>(node);
    if (!element)
        return nullptr;

    RefPtr shadowRoot = element->shadowRoot();
    if (!shadowRoot || shadowRoot->mode() == ShadowRootMode::UserAgent)
        return nullptr;

    return shadowRoot;
}

static inline TextAndSelectedRangeMap collectText(Node& node, IncludeTextInAutoFilledControls includeTextInAutoFilledControls)
{
    RefPtr shadowRoot = authorShadowRoot(node);
    auto nodeRange = makeRangeSelectingNodeContents(shadowRoot ? *shadowRoot : node);
    auto selection = node.document().selection().selection();
    TextNodesAndText textBeforeRangedSelection;
    TextNodesAndText textInRangedSelection;
    TextNodesAndText textAfterRangedSelection;
    bool populatedRangesAroundSelection = [&] {
        if (shadowRoot || !selection.isRange())
            return false;

        auto selectionStart = makeBoundaryPoint(selection.start());
        auto selectionEnd = makeBoundaryPoint(selection.end());
        if (!selectionStart || !selectionEnd)
            return false;

        if (is_lt(treeOrder(*selectionStart, nodeRange.start)))
            selectionStart = { nodeRange.start };

        if (is_gt(treeOrder(*selectionEnd, nodeRange.end)))
            selectionEnd = { nodeRange.end };

        auto rangeBeforeSelection = makeSimpleRange(nodeRange.start, *selectionStart);
        auto selectionRange = makeSimpleRange(*selectionStart, *selectionEnd);
        auto rangeAfterSelection = makeSimpleRange(*selectionEnd, nodeRange.end);
        textBeforeRangedSelection = collectText(rangeBeforeSelection, includeTextInAutoFilledControls);
        textInRangedSelection = collectText(selectionRange, includeTextInAutoFilledControls);
        textAfterRangedSelection = collectText(rangeAfterSelection, includeTextInAutoFilledControls);
        return true;
    }();

    if (!populatedRangesAroundSelection) {
        // Fall back to collecting the full contents of the node.
        textBeforeRangedSelection = collectText(nodeRange, includeTextInAutoFilledControls);
    }

    TextAndSelectedRangeMap result;
    for (auto& [node, text] : borrow(textBeforeRangedSelection))
        result.add(node, TextAndSelectedRange { text, { } });

    bool isFirstSelectedNode = true;
    for (auto& [node, text] : borrow(textInRangedSelection)) {
        if (std::exchange(isFirstSelectedNode, false)) {
            Borrow borrowedResult { result };
            if (auto entry = borrowedResult->find(node.ptr()); entry != borrowedResult->end() && entry->key.ptr() == node.ptr()) {
                entry->value = std::make_pair(
                    makeString(entry->value.first, text),
                    CharacterRange { entry->value.first.length(), text.length() }
                );
                continue;
            }
        }
        result.add(node, TextAndSelectedRange { text, CharacterRange { 0, text.length() } });
    }

    bool isFirstNodeAfterSelection = true;
    for (auto& [node, text] : borrow(textAfterRangedSelection)) {
        if (std::exchange(isFirstNodeAfterSelection, false)) {
            Borrow borrowedResult { result };
            if (auto entry = borrowedResult->find(node.ptr()); entry != borrowedResult->end() && entry->key.ptr() == node.ptr()) {
                entry->value.first = makeString(entry->value.first, text);
                continue;
            }
        }
        result.add(node, TextAndSelectedRange { text, std::nullopt });
    }

    return result;
}

static inline bool canMerge(const TraversalContext& context, const Item& destinationItem, const Item& sourceItem)
{
    if (!destinationItem.children.isEmpty() || !sourceItem.children.isEmpty())
        return false;

    if (!context.mergeParagraphs && destinationItem.enclosingBlockNumber != sourceItem.enclosingBlockNumber)
        return false;

    if (!std::holds_alternative<TextItemData>(destinationItem.data) || !std::holds_alternative<TextItemData>(sourceItem.data))
        return false;

    if (destinationItem.hasLineThrough != sourceItem.hasLineThrough)
        return false;

    // Don't merge adjacent text runs if they represent two different editable roots.
    auto& destination = std::get<TextItemData>(destinationItem.data);
    auto& source = std::get<TextItemData>(sourceItem.data);
    return !destination.editable && !source.editable;
}

static inline void merge(Item& destinationItem, Item&& sourceItem)
{
    auto& destination = std::get<TextItemData>(destinationItem.data);
    auto& source = std::get<TextItemData>(sourceItem.data);

    destinationItem.rectInRootView.unite(sourceItem.rectInRootView);

    auto originalContentLength = destination.content.length();
    destination.content = makeString(destination.content, WTF::move(source.content));

    if (source.selectedRange) {
        CharacterRange newSelectedRange;
        if (destination.selectedRange)
            newSelectedRange = { destination.selectedRange->location, destination.selectedRange->length + source.selectedRange->length };
        else
            newSelectedRange = { originalContentLength + source.selectedRange->location, source.selectedRange->length };
        destination.selectedRange = WTF::move(newSelectedRange);
    }

    if (!source.links.isEmpty()) {
        for (auto& [url, range] : source.links)
            range.location += originalContentLength;
        destination.links.appendVector(WTF::move(source.links));
    }
}

static inline IntRect absoluteBoundsForNode(const RenderObject& renderer)
{
    IntRect absoluteRect;
    if (CheckedPtr renderElement = dynamicDowncast<RenderElement>(renderer); renderElement && renderElement->firstChild())
        absoluteRect = renderer.pixelSnappedAbsoluteClippedOverflowRect();

    if (absoluteRect.isEmpty())
        absoluteRect = renderer.absoluteBoundingBoxRect();

    return absoluteRect;
}

// In the coordinates of the main frame's view, in which extracted items and interaction results are reported,
// even when the node is in a frame whose local root isn't the main frame.
static inline FloatRect mainFrameViewBounds(const Node& node)
{
    RefPtr view = node.document().view();
    if (!view) [[unlikely]]
        return { };

    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return { };

    return view->contentsToMainFrameView(absoluteBoundsForNode(*renderer));
}

// In the coordinates of the local root frame's view, for hit testing and dispatching events in this process.
static inline FloatRect rootViewBounds(const Node& node)
{
    RefPtr view = node.document().view();
    if (!view) [[unlikely]]
        return { };

    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return { };

    return view->contentsToRootView(absoluteBoundsForNode(*renderer));
}

static Vector<Ref<HTMLLabelElement>> associatedLabels(HTMLElement& element)
{
    RefPtr labels = element.labels();
    if (!labels)
        return { };

    Vector<Ref<HTMLLabelElement>> result;
    for (unsigned index = 0; index < labels->length(); ++index) {
        if (RefPtr label = dynamicDowncast<HTMLLabelElement>(labels->item(index)))
            result.append(label.releaseNonNull());
    }
    return result;
}

static inline String labelText(std::span<const Ref<HTMLLabelElement>> labels)
{
    StringBuilder builder;
    for (Ref label : labels) {
        if (!label->renderer())
            continue;

        auto text = label->textContent().simplifyWhiteSpace(isASCIIWhitespace);
        if (text.isEmpty())
            continue;

        if (!builder.isEmpty())
            builder.append(' ');
        builder.append(WTF::move(text));
    }
    return builder.toString();
}

static RefPtr<HTMLLabelElement> firstVisibleLabel(std::span<const Ref<HTMLLabelElement>> labels, const Element* transparentAncestor = nullptr)
{
    for (Ref label : labels) {
        if (transparentAncestor && label->isDescendantOf(*transparentAncestor))
            continue;

        CheckedPtr renderer = label->renderer();
        if (!renderer)
            continue;

        if (renderer->usedStyle().visibility() == UsedVisibility::Hidden)
            continue;

        if (renderer->style().opacity() < minOpacityToConsiderVisible)
            continue;

        if (!mainFrameViewBounds(label).isEmpty())
            return label.ptr();
    }

    return nullptr;
}

static inline RefPtr<HTMLLabelElement> visibleAssociatedLabel(HTMLElement& element, TraversalContext& context, const Element* transparentAncestor = nullptr)
{
    return firstVisibleLabel(context.labelsForControl(element), transparentAncestor);
}

static bool isHiddenCheckboxOrRadioButton(const HTMLInputElement& input)
{
    if (!input.isCheckbox() && !input.isRadioButton())
        return false;

    CheckedPtr renderer = input.renderer();
    return renderer && renderer->usedStyle().visibility() == UsedVisibility::Hidden;
}

static RefPtr<HTMLLabelElement> visibleLabelStandingInForHiddenControl(Element& element)
{
    RefPtr input = dynamicDowncast<HTMLInputElement>(element);
    if (!input || !isHiddenCheckboxOrRadioButton(*input))
        return nullptr;

    return firstVisibleLabel(associatedLabels(*input).span());
}

static bool hasVisuallyDistinctStyling(const Style::ComputedStyle&);

static inline bool paintsVisibleContent(const RenderObject& renderer)
{
    CheckedRef style = renderer.style();
    if (renderer.usedStyle().visibility() != UsedVisibility::Visible)
        return false;

    // Opacity isn't inherited. Text reads it from its parent.
    if (CheckedPtr text = dynamicDowncast<RenderText>(renderer)) {
        if (text->parent()->style().opacity() < minOpacityToConsiderVisible)
            return false;
        return text->hasRenderedText();
    }

    if (style->opacity() < minOpacityToConsiderVisible)
        return false;

    return renderer.isRenderReplaced() || hasVisuallyDistinctStyling(protect(style));
}

template<typename RectOrSize>
NODELETE static inline bool isNearlyEmpty(const RectOrSize& rectOrSize)
{
    return rectOrSize.width() <= 1 || rectOrSize.height() <= 1;
}

static inline bool isClippedOutOfView(const RenderObject& renderer)
{
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return false;

    if (box->hasClip() && isNearlyEmpty(box->clipRect({ })))
        return true;

    return box->hasNonVisibleOverflow() && isNearlyEmpty(box->borderBoxSize());
}

static inline bool isClippedOutByAncestors(const Node& node, const FloatRect& bounds)
{
    CheckedPtr renderer = node.renderer();
    return renderer && !bounds.isEmpty() && renderer->absoluteClippedOverflowRectForTextRepresentation().isEmpty();
}

static float onScreenFontSize(const RenderText& renderer)
{
    CheckedRef style = renderer.style();
    float fontSize = style->usedFontSize();
    if (!is<RenderSVGInlineText>(renderer))
        return fontSize;

    float scalingFactor = [&] {
        if (renderer.document().settings().layerBasedSVGEngineEnabled()) {
            if (CheckedPtr layerRenderer = selfOrAncestorOfType<RenderLayerModelObject>(renderer))
                return SVGTransformComputation(*layerRenderer).calculateScreenFontSizeScalingFactor();
        }
        return SVGRenderingContext::calculateScreenFontSizeScalingFactor(renderer);
    }();
    if (scalingFactor)
        fontSize *= scalingFactor;
    return fontSize;
}

static bool hasUncertainVisibility(const RenderText& renderer)
{
    CheckedRef style = renderer.style();

    static constexpr auto minimumLegibleFontSize = 4.f;
    if (onScreenFontSize(renderer) < minimumLegibleFontSize)
        return true;

    auto textColor = style->visitedDependentTextFillColorApplyingColorFilter();
    if (!textColor.isVisible())
        return true;

    float opacity = 1;
    Vector<Color, 2> backgroundColors;
    bool foundOpaqueBackground = false;
    for (CheckedPtr ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
        opacity *= ancestor->opacity();
        if (foundOpaqueBackground)
            continue;

        CheckedRef ancestorStyle = ancestor->style();
        if (Style::hasImageInAnyLayer(ancestorStyle->backgroundLayers()))
            return true;

        auto backgroundColor = ancestorStyle->visitedDependentBackgroundColorApplyingColorFilter();
        if (!backgroundColor.isVisible())
            continue;

        backgroundColors.append(backgroundColor);
        foundOpaqueBackground = backgroundColor.isOpaque();
    }

    if (opacity < minOpacityToConsiderVisible)
        return true;

    Color backdrop = Color::white;
    if (!foundOpaqueBackground) {
        if (RefPtr view = renderer.document().view()) {
            if (auto documentBackground = view->documentBackgroundColor(); documentBackground.isValid() && documentBackground.isOpaque())
                backdrop = documentBackground;
        }
    }
    for (size_t index = backgroundColors.size(); index--;)
        backdrop = blendSourceOver(backdrop, borrow(backgroundColors)[index]);

    static constexpr auto minimumContrastRatioToConsiderVisible = 1.5;
    if (contrastRatio(blendSourceOver(backdrop, textColor), backdrop) < minimumContrastRatioToConsiderVisible)
        return true;

    FloatRect boundingBox = renderer.absoluteBoundingBoxRect();
    if (boundingBox.isEmpty() || !boundingBox.intersects(protect(renderer.view())->documentRect()))
        return true;

    static constexpr auto minimumUnclippedAreaRatio = 0.1;
    FloatRect clippedRect = renderer.pixelSnappedAbsoluteClippedOverflowRect();
    return clippedRect.isEmpty() || clippedRect.area() < minimumUnclippedAreaRatio * boundingBox.area();
}

static inline RefPtr<Node> visualProxyForTransparentControl(const HTMLInputElement& input, const Element& transparentRoot)
{
    bool isCheckboxOrRadio = input.isCheckbox() || input.isRadioButton();
    if (!isCheckboxOrRadio && !input.isTextField())
        return { };

    CheckedPtr transparentRenderer = transparentRoot.renderer();
    if (!transparentRenderer || !input.renderer())
        return { };

    static constexpr auto minTransparentControlLength = 8;
    static constexpr auto maxTransparentControlLength = 96;
    auto inputBounds = mainFrameViewBounds(input);
    if (inputBounds.width() < minTransparentControlLength || inputBounds.height() < minTransparentControlLength)
        return { };

    if (inputBounds.height() > maxTransparentControlLength)
        return { };

    if (isCheckboxOrRadio && inputBounds.width() > maxTransparentControlLength)
        return { };

    static constexpr auto maxAncestorHopsToFindVisualProxy = 3;
    static constexpr auto maxProxyContainerAreaRatio = 4;
    static constexpr auto minProxyOverlapRatio = 0.5;
    auto inputArea = inputBounds.area();
    RefPtr ancestor = input.parentElement();
    for (unsigned hop = 0; ancestor && hop < maxAncestorHopsToFindVisualProxy; ++hop, ancestor = ancestor->parentElement()) {
        CheckedPtr ancestorRenderer = ancestor->renderer();
        if (!ancestorRenderer)
            break;

        if (mainFrameViewBounds(*ancestor).area() > maxProxyContainerAreaRatio * inputArea)
            break;

        if (ancestor->isInclusiveDescendantOf(transparentRoot))
            continue;

        for (CheckedRef descendant : descendantsOfType<RenderObject>(*ancestorRenderer)) {
            if (descendant.ptr() == transparentRenderer.get() || descendant->isDescendantOf(transparentRenderer.get()))
                continue;

            if (!paintsVisibleContent(descendant))
                continue;

            RefPtr proxyNode = descendant->node();
            if (!proxyNode)
                continue;

            auto proxyBounds = mainFrameViewBounds(*proxyNode);
            auto proxyArea = proxyBounds.area();
            if (proxyArea <= 0)
                continue;

            if (intersection(proxyBounds, inputBounds).area() < minProxyOverlapRatio * proxyArea)
                continue;

            return proxyNode;
        }
    }

    return { };
}

static bool shouldExtractTransparentControl(HTMLInputElement& input, const Element& transparentRoot, TraversalContext& context)
{
    if (visibleAssociatedLabel(input, context, &transparentRoot))
        return true;

    RefPtr proxy = visualProxyForTransparentControl(input, transparentRoot);
    if (!proxy)
        return false;

    if (!input.isTextField())
        context.visualProxiesToSkip.add(proxy.releaseNonNull());

    return true;
}

static Vector<Ref<HTMLInputElement>> collectTransparentControlsToExtract(Element& transparentContainer, TraversalContext& context)
{
    Vector<Ref<HTMLInputElement>> controls;
    for (Ref input : descendantsOfType<HTMLInputElement>(transparentContainer)) {
        if (input->renderer() && shouldExtractTransparentControl(input, transparentContainer, context))
            controls.append(WTF::move(input));
    }
    return controls;
}

template<typename T>
NODELETE RefPtr<T> shadowHostOrSelfInclusiveParent(Node& node)
{
    if (node.isInUserAgentShadowTree())
        return dynamicDowncast<T>(node.shadowHost());

    if (auto* element = dynamicDowncast<T>(node))
        return element;

    return dynamicDowncast<T>(node.parentElement());
}

static bool canBeEdited(Node& node)
{
    if (RefPtr control = shadowHostOrSelfInclusiveParent<HTMLTextFormControlElement>(node))
        return !control->isReadOnly();

    return node.isContentEditable() || node.isRootEditableElement();
}

static bool isInDisabledFormControl(Node& node)
{
    RefPtr control = shadowHostOrSelfInclusiveParent<HTMLFormControlElement>(node);
    return control && control->isDisabledFormControl();
}

static bool isDisabledControlItem(Node& node, const ItemData& data)
{
    bool isControl = WTF::switchOn(data,
        [](ContainerType type) {
            return type == ContainerType::Button;
        },
        [](const TextFormControlData&) {
            return true;
        },
        [](const SelectData&) {
            return true;
        },
        [](auto&) {
            return false;
        });

    return isControl && isInDisabledFormControl(node);
}

static bool isClickableControlItem(const Item& item)
{
    if (item.hasData<LinkItemData>() || item.dataAs<ContainerType>() == ContainerType::Button)
        return true;

    return equalLettersIgnoringASCIICase(item.accessibilityRole, "button"_s) || equalLettersIgnoringASCIICase(item.accessibilityRole, "link"_s);
}

enum class IncludeAssociatedLabels : bool { No, Yes };

static String normalizedLabelText(Element& element, IncludeAssociatedLabels includeAssociatedLabels = IncludeAssociatedLabels::No)
{
    for (auto attribute : { HTMLNames::aria_labelAttr.get(), HTMLNames::labelAttr.get() }) {
        auto text = normalizeText(element.attributeWithoutSynchronization(attribute));
        if (!text.isEmpty())
            return text;
    }

    if (includeAssociatedLabels == IncludeAssociatedLabels::Yes) {
        if (RefPtr htmlElement = dynamicDowncast<HTMLElement>(element))
            return normalizeText(labelText(associatedLabels(*htmlElement).span()));
    }

    return { };
}

static String svgAltText(SVGSVGElement& svg)
{
    if (auto altText = normalizeText(svg.attributeWithoutSynchronization(HTMLNames::aria_labelAttr)); !altText.isEmpty())
        return altText;

    if (RefPtr title = childrenOfType<SVGTitleElement>(svg).first())
        return normalizeText(title->textContent());

    return { };
}

static constexpr auto minimumDataAttributeHintLength = 6;
static constexpr auto maximumDataAttributeHintLength = 39;
static constexpr auto maximumDataAttributeHintCandidates = 5;

static bool isHintAttributeName(const AtomString& name)
{
    return name.startsWith("data-"_s) || name == "icon"_s || name == "icon-name"_s;
}

static void appendAttributeHintCandidates(const Element& element, Vector<std::pair<String, String>>& candidates)
{
    if (!element.hasAttributes())
        return;

    for (auto& attribute : element.attributes()) {
        if (candidates.size() >= maximumDataAttributeHintCandidates)
            return;

        auto& name = attribute.localName();
        if (!isHintAttributeName(name))
            continue;

        auto value = normalizeText(attribute.value());
        if (value.length() < minimumDataAttributeHintLength || value.length() > maximumDataAttributeHintLength)
            continue;

        if (!StringEntropyHelpers::isProbablyHumanReadable(value))
            continue;

        candidates.append({ name, WTF::move(value) });
    }
}

static Vector<std::pair<String, String>> dataAttributeHintCandidates(const Element& element)
{
    Vector<std::pair<String, String>> candidates;
    appendAttributeHintCandidates(element, candidates);

    if (RefPtr shadowRoot = dynamicDowncast<ShadowRoot>(element.parentNode()); shadowRoot && shadowRoot->mode() != ShadowRootMode::UserAgent) {
        if (RefPtr host = shadowRoot->host())
            appendAttributeHintCandidates(*host, candidates);
    }

    return candidates;
}

enum class SkipExtraction : bool {
    Self,
    SelfAndSubtree
};

NODELETE static bool shouldTreatAsPasswordField(const Element* element)
{
    auto* input = dynamicDowncast<HTMLInputElement>(element);
    return input && input->hasEverBeenPasswordField();
}

enum class FallbackPolicy : bool { Skip, Extract };

static bool looksVisuallyClickable(const RenderObject&);

static bool computeIsDataTable(const HTMLTableElement& table)
{
    auto role = table.attributeWithoutSynchronization(HTMLNames::roleAttr);
    if (equalLettersIgnoringASCIICase(role, "presentation"_s) || equalLettersIgnoringASCIICase(role, "none"_s))
        return false;

    if (equalLettersIgnoringASCIICase(role, "table"_s) || equalLettersIgnoringASCIICase(role, "grid"_s) || equalLettersIgnoringASCIICase(role, "treegrid"_s))
        return true;

    if (table.caption() || table.tHead())
        return true;

    for (Ref cell : descendantsOfType<HTMLTableCellElement>(table)) {
        if (cell->hasTagName(HTMLNames::thTag) && cell->findParentTable() == &table)
            return true;
    }

    return false;
}

static bool isDataTable(const HTMLTableElement& table, TraversalContext& context)
{
    return context.dataTableCache.ensure(Ref { table }, [&] {
        return computeIsDataTable(table);
    }).iterator->value;
}

static std::optional<ItemData> tableItemData(Element& element, TraversalContext& context)
{
    if (RefPtr table = dynamicDowncast<HTMLTableElement>(element)) {
        if (isDataTable(*table, context))
            return { ContainerType::Table };
        return std::nullopt;
    }

    if (RefPtr caption = dynamicDowncast<HTMLTableCaptionElement>(element)) {
        if (RefPtr table = dynamicDowncast<HTMLTableElement>(caption->parentElement()); table && isDataTable(*table, context))
            return { ContainerType::TableCaption };
        return std::nullopt;
    }

    RefPtr tablePart = dynamicDowncast<HTMLTablePartElement>(element);
    if (!tablePart)
        return std::nullopt;

    RefPtr table = tablePart->findParentTable();
    if (!table || !isDataTable(*table, context))
        return std::nullopt;

    if (RefPtr cell = dynamicDowncast<HTMLTableCellElement>(*tablePart)) {
        return { TableCellData {
            .columnSpan = cell->colSpan(),
            .rowSpan = cell->rowSpan(),
            .isHeader = cell->hasTagName(HTMLNames::thTag),
        } };
    }

    if (is<HTMLTableRowElement>(*tablePart))
        return { ContainerType::TableRow };

    return std::nullopt;
}

static inline Variant<SkipExtraction, ItemData, URL, Editable> extractItemData(Node& node, FallbackPolicy policy, TraversalContext& context)
{
    CheckedPtr renderer = node.renderer();

    RefPtr element = dynamicDowncast<Element>(node);
    if (element && element->hasDisplayContents())
        return { SkipExtraction::Self };

    if (!renderer)
        return { SkipExtraction::SelfAndSubtree };

    if (renderer->isRenderOrLegacyRenderSVGHiddenContainer())
        return { SkipExtraction::SelfAndSubtree };

    bool isNearlyTransparent = context.skipNearlyTransparentContent && renderer->style().opacity() < minOpacityToConsiderVisible;
    bool isClipped = !context.originalRequest.includeClippedContent && isClippedOutOfView(*renderer);
    if (isNearlyTransparent || isClipped) {
        RefPtr input = dynamicDowncast<HTMLInputElement>(node);
        if (!input) {
            if (element && isNearlyTransparent && !isClipped)
                context.transparentControlsToExtract = collectTransparentControlsToExtract(*element, context);
            return { SkipExtraction::SelfAndSubtree };
        }

        if (!shouldExtractTransparentControl(*input, *input, context))
            return { SkipExtraction::SelfAndSubtree };
    }

    if (renderer->usedStyle().visibility() == UsedVisibility::Hidden) {
        RefPtr input = dynamicDowncast<HTMLInputElement>(node);
        if (!input || !isHiddenCheckboxOrRadioButton(*input) || !visibleAssociatedLabel(*input, context))
            return { SkipExtraction::Self };
    }

    if (RefPtr textNode = dynamicDowncast<Text>(node)) {
        if (shouldTreatAsPasswordField(textNode->shadowHost()))
            return { SkipExtraction::Self };

        if (auto iterator = context.visibleText.find(*textNode); iterator != context.visibleText.end()) {
            auto& [textContent, selectedRange] = iterator->value;
            context.visibleTextLength += textContent.length();
            TextItemData textData { { }, selectedRange, textContent, { } };
            if (CheckedPtr textRenderer = dynamicDowncast<RenderText>(*renderer); textRenderer && context.detectTextWithUncertainVisibility)
                textData.visibility = hasUncertainVisibility(*textRenderer) ? TextVisibility::Uncertain : TextVisibility::Evident;
            return { WTF::move(textData) };
        }
        return { SkipExtraction::Self };
    }

    if (!element)
        return { SkipExtraction::Self };

    if (element->isInUserAgentShadowTree()) {
        if (RefPtr input = dynamicDowncast<HTMLInputElement>(element->shadowHost())) {
            if (element == input->autoFillButtonElement())
                return { SkipExtraction::SelfAndSubtree };
        }
    }

    if (element->isLink()) {
        if (auto href = element->attributeWithoutSynchronization(HTMLNames::hrefAttr); !href.isEmpty()) {
            if (auto url = protect(element->document())->encodingParseURL(href); !url.isEmpty()) {
                if (context.mergeParagraphs)
                    return { WTF::move(url) };

                auto shortenedString = shortenedURLString(url);
                bool linksToCurrentURL = url.viewWithoutQueryOrFragmentIdentifier() == element->document().url().viewWithoutQueryOrFragmentIdentifier();

                String shortenedSelfLinkURLString;
                if (linksToCurrentURL) {
                    using namespace StringEntropyHelpers;
                    String tail;
                    auto params = queryParameters(url);
                    if (params.size() == 1 && isProbablyHumanReadable(params[0].key) && isProbablyHumanReadable(params[0].value))
                        tail = url.queryWithLeadingQuestionMark().toString();
                    else if (url.hasFragmentIdentifier() && !url.fragmentIdentifier().isEmpty() && isProbablyHumanReadable(url.fragmentIdentifier()))
                        tail = url.fragmentIdentifierWithLeadingNumberSign().toString();

                    if (!tail.isEmpty()) {
                        auto lastPathComponent = url.lastPathComponent();
                        if (isProbablyHumanReadable(lastPathComponent))
                            shortenedSelfLinkURLString = makeString(lastPathComponent, WTF::move(tail));
                        else
                            shortenedSelfLinkURLString = WTF::move(tail);
                    }
                }

                String target;
                if (RefPtr anchor = dynamicDowncast<HTMLAnchorElement>(*element))
                    target = anchor->target();

                return { LinkItemData {
                    WTF::move(target),
                    WTF::move(url),
                    WTF::move(shortenedString),
                    linksToCurrentURL,
                    WTF::move(shortenedSelfLinkURLString),
                } };
            }
        }
    }

    if (context.onlyCollectTextAndLinksCount) {
        // FIXME: This isn't quite right in the case where a richly contenteditable element
        // contains more nested editable containers underneath it (for instance, a textarea
        // element inside of a Mail compose draft).
        return { SkipExtraction::Self };
    }

    bool focused = protect(element->document())->activeElement() == element;

    if (!element->isInUserAgentShadowTree() && element->isRootEditableElement()) {
        if (context.mergeParagraphs) {
            return { Editable {
                .label = normalizedLabelText(*element),
                .placeholder = { },
                .isSecure = false,
                .isFocused = focused,
            } };
        }

        return { ContentEditableData {
            .isPlainTextOnly = !element->hasRichlyEditableStyle(),
            .isFocused = focused,
        } };
    }

    if (RefPtr image = dynamicDowncast<HTMLImageElement>(element)) {
        auto completedSourceURL = image->getURLAttribute(HTMLNames::srcAttr);
        String mimeType;
        if (RefPtr underlyingImage = image->image())
            mimeType = underlyingImage->mimeType();

        if (mimeType.isEmpty())
            mimeType = "image/png"_s;

        return { ImageItemData {
            .completedSource = completedSourceURL,
            .shortenedName = StringEntropyHelpers::lowEntropyLastPathComponent(completedSourceURL, "image"_s, mimeType),
            .altText = image->altText(),
        } };
    }

    if (RefPtr svg = dynamicDowncast<SVGSVGElement>(element)) {
        return { ImageItemData {
            .completedSource = { },
            .shortenedName = { },
            .altText = svgAltText(*svg),
        } };
    }

    if (RefPtr iframe = dynamicDowncast<HTMLIFrameElement>(element)) {
        if (RefPtr contentFrame = iframe->contentFrame()) {
            if (RefPtr frameOrigin = contentFrame->frameDocumentSecurityOrigin()) {
                bool isSameOriginAsParent = frameOrigin->isSameOriginAs(protect(protect(element->document())->securityOrigin()));
                auto originString = frameOrigin->toString();
                String shortenedOrigin;
                if (!isSameOriginAsParent && !originString.isEmpty())
                    shortenedOrigin = shortenedURLString(URL { originString.impl() });
                return { IFrameData {
                    .origin = WTF::move(originString),
                    .shortenedOrigin = WTF::move(shortenedOrigin),
                    .isSameOriginAsParent = isSameOriginAsParent,
                    .identifier = contentFrame->frameID(),
                } };
            }
        }
    }

    if (RefPtr form = dynamicDowncast<HTMLFormElement>(element)) {
        return { FormData {
            .autocomplete = form->autocomplete(),
            .name = stringOnlyIfHumanReadable(form->name()),
        } };
    }

    if (RefPtr control = dynamicDowncast<HTMLTextFormControlElement>(element)) {
        RefPtr input = dynamicDowncast<HTMLInputElement>(control);
        Editable editable {
            labelText(context.labelsForControl(*control)),
            input ? input->placeholder() : nullString(),
            shouldTreatAsPasswordField(element.get()),
            protect(element->document())->activeElement() == control
        };

        if (context.mergeParagraphs && control->isTextField())
            return { WTF::move(editable) };

        if (context.mergeParagraphs && input && input->isCheckbox()) {
            TextFormControlData checkbox;
            checkbox.editable.label = normalizedLabelText(*input, IncludeAssociatedLabels::Yes);
            checkbox.controlType = input->type();
            checkbox.isDisabled = input->isDisabled();
            checkbox.isChecked = input->checked();
            checkbox.isIndeterminate = input->indeterminate();
            checkbox.isSwitch = input->isSwitch();
            return { WTF::move(checkbox) };
        }

        if (!context.mergeParagraphs) {
            auto wholeNumberOrNull = [](int value) -> std::optional<int> {
                if (value == -1)
                    return std::nullopt;
                return value;
            };
            RefPtr input = dynamicDowncast<HTMLInputElement>(*control);
            return { TextFormControlData {
                .editable = WTF::move(editable),
                .controlType = control->type(),
                .autocomplete = control->autocomplete(),
                .pattern = control->attributeWithoutSynchronization(HTMLNames::patternAttr),
                .name = input ? stringOnlyIfHumanReadable(input->name()) : String { },
                .value = input ? String { input->value() } : String { },
                .minLength = input ? wholeNumberOrNull(input->minLength()) : std::optional<int> { },
                .maxLength = input ? wholeNumberOrNull(input->maxLength()) : std::optional<int> { },
                .isRequired = control->isRequired(),
                .isReadonly = input && input->isReadOnly(),
                .isDisabled = control->isDisabled(),
                .isChecked = input && input->checked(),
                .isAutofilled = input && (input->autofilled() || input->autofilledAndViewable() || input->autofilledAndObscured()),
            } };
        }
    }

    if (RefPtr select = dynamicDowncast<HTMLSelectElement>(element)) {
        SelectData selectData;
        bool shouldIdentifyOptions = context.nodeIdentifierInclusion != NodeIdentifierInclusion::None;
        for (WeakPtr weakItem : select->listItems()) {
            RefPtr item = weakItem.get();
            if (!item)
                continue;

            if (RefPtr option = dynamicDowncast<HTMLOptionElement>(*item)) {
                selectData.options.append({
                    .value = option->value(),
                    .label = option->label(),
                    .isSelected = option->selected(),
                    .nodeIdentifier = shouldIdentifyOptions ? std::optional { option->nodeIdentifier() } : std::nullopt,
                });
            }
        }
        selectData.isMultiple = select->multiple();
        if (RefPtr page = select->document().page())
            selectData.isShowingOptions = page->selectElementShowingOptionsForTextExtraction() == select.get();
        return selectData;
    }

    if (RefPtr button = dynamicDowncast<HTMLButtonElement>(element))
        return { ItemData { ContainerType::Button } };

    if (RefPtr anchor = dynamicDowncast<HTMLAnchorElement>(element); anchor && !anchor->isLink() && looksVisuallyClickable(*renderer))
        return { ItemData { LinkItemData { } } };

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->isTextButton())
            return { ItemData { ContainerType::Button } };
    }

    if (is<HTMLCanvasElement>(element))
        return { ItemData { ContainerType::Canvas } };

#if ENABLE(VIDEO)
    if (RefPtr media = dynamicDowncast<HTMLMediaElement>(element)) {
        return { MediaItemData {
            .type = is<HTMLVideoElement>(*media) ? MediaType::Video : MediaType::Audio,
            .hasControls = media->controls(),
        } };
    }
#endif

    if (CheckedPtr box = dynamicDowncast<RenderBox>(node.renderer()); box && box->canBeScrolledAndHasScrollableArea()) {
        if (CheckedPtr layer = box->layer()) {
            if (CheckedPtr scrollableArea = layer->scrollableArea()) {
                return { ScrollableItemData {
                    .contentSize = scrollableArea->totalContentsSize(),
                    .visibleSize = scrollableArea->visibleSize(),
                    .scrollPosition = scrollableArea->scrollPosition(),
                    .scrollOffset = scrollableArea->scrollOffset(),
                    .canScrollHorizontally = box->hasScrollableOverflowX(),
                    .canScrollVertically = box->hasScrollableOverflowY(),
                    .isRoot = false,
                    .hasOverflowItems = false,
                } };
            }
        }
    }

    if (is<HTMLTableSectionElement>(*element)) {
        if (RefPtr table = downcast<HTMLTableSectionElement>(*element).findParentTable(); table && isDataTable(*table, context))
            return { SkipExtraction::Self };
    }

    if (auto tableData = tableItemData(*element, context))
        return { WTF::move(*tableData) };

    if (element->hasTagName(HTMLNames::olTag) || element->hasTagName(HTMLNames::ulTag))
        return { ItemData { ContainerType::List } };

    if (element->hasTagName(HTMLNames::liTag))
        return { ItemData { ContainerType::ListItem } };

    if (element->hasTagName(HTMLNames::blockquoteTag))
        return { ItemData { ContainerType::BlockQuote } };

    if (element->hasTagName(HTMLNames::articleTag))
        return { ItemData { ContainerType::Article } };

    if (element->hasTagName(HTMLNames::sectionTag))
        return { ItemData { ContainerType::Section } };

    if (element->hasTagName(HTMLNames::navTag))
        return { ItemData { ContainerType::Nav } };

    if (element->hasTagName(HTMLNames::supTag))
        return { ItemData { ContainerType::Superscript } };

    if (element->hasTagName(HTMLNames::subTag))
        return { ItemData { ContainerType::Subscript } };

    if (element->hasTagName(HTMLNames::delTag) || element->hasTagName(HTMLNames::sTag) || element->hasTagName(HTMLNames::strikeTag))
        return { ItemData { ContainerType::Strikethrough } };

    if (CheckedPtr renderElement = dynamicDowncast<RenderBox>(*renderer); renderElement && renderElement->style().hasViewportConstrainedPosition())
        return { ItemData { ContainerType::ViewportConstrained } };

    if (policy == FallbackPolicy::Extract) {
        // As a last resort, if the element doesn't fall into any of the other buckets above,
        // we still need to extract it to preserve data about event listeners and accessibility
        // attributes.
        return { ItemData { ContainerType::Generic } };
    }

    return { SkipExtraction::Self };
}

static inline bool shouldIncludeNodeIdentifier(NodeIdentifierInclusion inclusion, OptionSet<EventListenerCategory> eventListeners, AccessibilityRole role, const ItemData& data)
{
    using enum NodeIdentifierInclusion;
    switch (inclusion) {
    case None:
        return false;
    case AllContainers:
        return !std::holds_alternative<TextItemData>(data) && !std::holds_alternative<FormData>(data);
    default:
        break;
    }

    return WTF::switchOn(data,
        [inclusion, eventListeners, role](ContainerType type) {
            if (inclusion != Interactive)
                return false;

            switch (type) {
            case ContainerType::Article:
            case ContainerType::ViewportConstrained:
            case ContainerType::List:
            case ContainerType::ListItem:
            case ContainerType::BlockQuote:
            case ContainerType::Section:
            case ContainerType::Nav:
            case ContainerType::Subscript:
            case ContainerType::Superscript:
            case ContainerType::Strikethrough:
            case ContainerType::Table:
            case ContainerType::TableCaption:
            case ContainerType::TableRow:
            case ContainerType::Generic:
                return eventListeners || AccessibilityObject::isARIAControl(role);
            case ContainerType::Button:
            case ContainerType::Canvas:
                return true;
            }
            ASSERT_NOT_REACHED();
            return false;
        },
        [](const TextItemData&) {
            return false;
        },
        [](const TextFormControlData&) {
            return true;
        },
        [](const ContentEditableData&) {
            return true;
        },
        [](const SelectData&) {
            return true;
        },
        [](const FormData&) {
            return false;
        },
        [inclusion](const ScrollableItemData& scrollableData) {
            if (scrollableData.isRoot)
                return false;
            return inclusion == Interactive;
        },
        [inclusion, eventListeners, role](const TableCellData&) {
            return inclusion == Interactive && (eventListeners || AccessibilityObject::isARIAControl(role));
        },
        [inclusion](auto&) {
            return inclusion == Interactive;
        });
}

static bool areSameOrigin(Document& document, Document& other)
{
    return protect(document.securityOrigin())->isSameOriginAs(protect(other.securityOrigin()));
}

static bool hasVisuallyDistinctStyling(const Style::ComputedStyle& style)
{
    bool hasEnclosingBorder = style.border().hasVisibleBorder() && Style::effectiveBorderWidths(style).top() && Style::effectiveBorderWidths(style).right() && Style::effectiveBorderWidths(style).bottom() && Style::effectiveBorderWidths(style).left();
    return style.hasBackground() || style.hasOutline() || !style.boxShadow().isNone() || style.hasExplicitlySetBorderRadius() || hasEnclosingBorder;
}

static bool isVisuallyDistinctContainer(const Style::ComputedStyle& style, const FloatRect& rect)
{
    if (!hasVisuallyDistinctStyling(protect(style)))
        return false;

    static constexpr auto minimumWidth = 150;
    static constexpr auto minimumHeight = 90;
    return rect.width() >= minimumWidth && rect.height() >= minimumHeight;
}

static bool containsInteractiveDescendant(const Element& element)
{
    for (Ref descendant : descendantsOfType<Element>(element)) {
        if (descendant->isLink())
            return true;

        if (is<HTMLButtonElement>(descendant) || is<HTMLTextFormControlElement>(descendant) || is<HTMLSelectElement>(descendant))
            return true;

        auto role = descendant->attributeWithoutSynchronization(HTMLNames::roleAttr);
        if (equalLettersIgnoringASCIICase(role, "button"_s) || equalLettersIgnoringASCIICase(role, "link"_s))
            return true;
    }
    return false;
}

NODELETE static bool isProbablyNotInteractiveBasedOnTagName(const Element& element)
{
    return is<HTMLHeadingElement>(element)
        || element.hasTagName(HTMLNames::addressTag)
        || element.hasTagName(HTMLNames::blockquoteTag)
        || element.hasTagName(HTMLNames::captionTag)
        || element.hasTagName(HTMLNames::figcaptionTag)
        || element.hasTagName(HTMLNames::legendTag)
        || element.hasTagName(HTMLNames::preTag)
        || element.hasTagName(HTMLNames::sampTag);
}

static bool isProbablyNotInteractiveBasedOnRole(const Element& element)
{
    auto role = element.attributeWithoutSynchronization(HTMLNames::roleAttr);
    if (role.isEmpty())
        return false;

    switch (AccessibilityObject::ariaRoleToWebCoreRole(role)) {
    case AccessibilityRole::ApplicationAlert:
    case AccessibilityRole::ApplicationLog:
    case AccessibilityRole::ApplicationMarquee:
    case AccessibilityRole::ApplicationStatus:
    case AccessibilityRole::ApplicationTimer:
    case AccessibilityRole::Caption:
    case AccessibilityRole::Definition:
    case AccessibilityRole::DocumentNote:
    case AccessibilityRole::Footnote:
    case AccessibilityRole::Heading:
    case AccessibilityRole::Paragraph:
    case AccessibilityRole::Term:
    case AccessibilityRole::UserInterfaceTooltip:
        return true;
    default:
        return false;
    }
}

static bool looksLikeButton(const RenderObject& renderer)
{
    CheckedRef style = renderer.style();
    if (!hasVisuallyDistinctStyling(protect(style)))
        return false;

    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return false;

    static constexpr auto minButtonHeight = 16;
    static constexpr auto maxButtonHeight = 64;
    auto height = box->borderBoxHeight().toFloat();
    if (height < minButtonHeight || height > maxButtonHeight)
        return false;

    RefPtr element = dynamicDowncast<Element>(renderer.node());
    if (!element)
        return false;

    Ref protectedElement = *element;
    if (isProbablyNotInteractiveBasedOnTagName(protectedElement))
        return false;

    if (isProbablyNotInteractiveBasedOnRole(protectedElement))
        return false;

    static constexpr auto maxButtonLabelLength = 64;
    auto text = protectedElement->textContent();
    if (text.isEmpty() || text.length() > maxButtonLabelLength || text.containsOnly<isASCIIWhitespace>())
        return false;

    return !containsInteractiveDescendant(protectedElement);
}

static bool looksVisuallyClickable(const RenderObject& renderer)
{
    CheckedRef style = renderer.style();

    if (style->pointerEvents() == PointerEvents::None)
        return false;

    if (style->cursorType() != CursorType::Pointer)
        return looksLikeButton(renderer);

    if (is<HTMLAnchorElement>(renderer.node()))
        return true;

    if (!hasVisuallyDistinctStyling(protect(style)) && !renderer.isRenderReplaced())
        return false;

    CheckedPtr parent = renderer.parent();
    if (!parent)
        return false;

    CheckedRef parentStyle = parent->style();
    return parentStyle->cursorType() != CursorType::Pointer || parentStyle->pointerEvents() == PointerEvents::None;
}

static void extractPseudoElementBackgroundImage(PseudoElement* pseudoElement, Item& parentItem, TraversalContext& context)
{
    if (!pseudoElement || context.onlyCollectTextAndLinksCount)
        return;

    CheckedPtr renderer = pseudoElement->renderer();
    if (!renderer)
        return;

    CheckedRef style = renderer->style();
    if (renderer->usedStyle().visibility() != UsedVisibility::Visible || style->opacity() < minOpacityToConsiderVisible)
        return;

    RefPtr<Style::Image> image;
    for (auto& layer : style->backgroundLayers().usedValues()) {
        if (RefPtr layerImage = layer.image().tryStyleImage(); layerImage && !layerImage->url().resolved.isEmpty()) {
            image = WTF::move(layerImage);
            break;
        }
    }

    if (!image)
        return;

    auto url = image->url().resolved;
    if (StringEntropyHelpers::humanReadableLastPathComponent(url).isEmpty())
        return;

    auto bounds = mainFrameViewBounds(*pseudoElement);
    if (isNearlyEmpty(bounds))
        return;

    if (!context.originalRequest.includeClippedContent && isClippedOutByAncestors(*pseudoElement, bounds))
        return;

    if (!context.isCollectingSubtreeOutsideRect() && !context.shouldIncludeNodeWithRect(bounds)) {
        if (!context.hasOverflowItemsStack.isEmpty())
            context.hasOverflowItemsStack.last() = true;
        return;
    }

    String mimeType;
    if (RefPtr cachedImage = image->cachedImage()) {
        if (RefPtr underlyingImage = cachedImage->image())
            mimeType = underlyingImage->mimeType();
    }

    if (mimeType.isEmpty())
        mimeType = "image/png"_s;

    auto shortenedName = StringEntropyHelpers::lowEntropyLastPathComponent(url, "image"_s, mimeType);
    Item item {
        ImageItemData {
            .completedSource = WTF::move(url),
            .shortenedName = WTF::move(shortenedName),
            .altText = { },
        },
        WTF::move(bounds),
        { },
        "IMG"_s,
        { },
        { context.frameIdentifier },
        { },
        { },
        { },
        { },
        { },
        { },
        { },
        context.enclosingBlockNumber(),
    };
    item.visualBlockContainerNumber = context.currentVisualBlockContainerNumber();
    parentItem.children.append(WTF::move(item));
}

static inline void extractRecursive(Node& node, Item& parentItem, TraversalContext& context)
{
    if (context.depth >= maxExtractionRecursionDepth)
        return;

    if (context.nodesToSkip.contains(node) || context.visualProxiesToSkip.contains(node))
        return;

    ++context.depth;
    auto depthScope = makeScopeExit([&] {
        --context.depth;
    });

    bool isBlock = WebCore::isBlock(node);
    if (isBlock)
        context.pushEnclosingBlock(node);

    bool isAdditionalContainerToCollect = context.additionalContainersToCollect.contains(node);
    if (isAdditionalContainerToCollect)
        context.inAdditionalContainerToCollectCount++;

    bool pushedVisualBlockContainer = false;
    if (CheckedPtr renderer = node.renderer()) {
        auto nodeBounds = mainFrameViewBounds(node);
        if (isBlock && isVisuallyDistinctContainer(protect(renderer->style()).get(), nodeBounds)) {
            context.visualBlockContainerStack.append(context.nextVisualBlockContainerNumber++);
            pushedVisualBlockContainer = true;
        }
    }

    auto extractionScope = makeScopeExit([&] {
        if (pushedVisualBlockContainer)
            context.visualBlockContainerStack.removeLast();
        if (isAdditionalContainerToCollect)
            context.inAdditionalContainerToCollectCount--;
        if (isBlock)
            context.popEnclosingBlock();
    });

    auto enclosingBlockNumber = context.enclosingBlockNumber();
    std::optional<Item> item;
    std::optional<Editable> editable;
    std::optional<URL> linkURL;
    bool shouldSkipSubtree = false;

    OptionSet<EventListenerCategory> eventListeners;
    if (auto requestedCategories = context.originalRequest.eventListenerCategories) {
        node.enumerateEventListenerTypes([&](auto& type, uint16_t, uint16_t) {
            auto typeInfo = eventNames().typeInfoForEvent(type);
            if (typeInfo.isInCategory(EventCategory::Wheel) && requestedCategories.contains(EventListenerCategory::Wheel))
                eventListeners.add(EventListenerCategory::Wheel);
            else if (typeInfo.isInCategory(EventCategory::MouseClickRelated) && requestedCategories.contains(EventListenerCategory::Click))
                eventListeners.add(EventListenerCategory::Click);
            else if (typeInfo.isInCategory(EventCategory::MouseMoveRelated) && requestedCategories.contains(EventListenerCategory::Hover))
                eventListeners.add(EventListenerCategory::Hover);
            else if (typeInfo.isInCategory(EventCategory::TouchRelated) && requestedCategories.contains(EventListenerCategory::Touch))
                eventListeners.add(EventListenerCategory::Touch);

            switch (typeInfo.type()) {
            case EventType::keydown:
            case EventType::keypress:
            case EventType::keyup:
                if (requestedCategories.contains(EventListenerCategory::Keyboard))
                    eventListeners.add(EventListenerCategory::Keyboard);
                break;

            default:
                break;
            }
        });
    }

    auto clientAttributes = context.clientNodeAttributes.get(node);

    static constexpr auto maximumClassNamesPerItem = 5;
    Vector<String> classNames;
    String idAttribute;
    if (RefPtr element = dynamicDowncast<Element>(node)) {
        if (auto idValue = element->attributeWithoutSynchronization(HTMLNames::idAttr); isCandidateClassOrId(idValue))
            idAttribute = WTF::move(idValue);

        if (auto classValue = element->attributeWithoutSynchronization(HTMLNames::classAttr); !classValue.isEmpty()) {
            auto classValueWithSimplifiedWhitespace = classValue.string().simplifyWhiteSpace(isASCIIWhitespace);
            for (auto className : StringView { classValueWithSimplifiedWhitespace }.split(' ')) {
                if (!isCandidateClassOrId(className))
                    continue;
                classNames.append(className.toString());
                if (classNames.size() >= maximumClassNamesPerItem)
                    break;
            }
        }
    }

    HashMap<String, String> ariaAttributes;
    String role;
    String title;
    if (RefPtr element = dynamicDowncast<Element>(node); element && context.includeAccessibilityAttributes) {
        auto attributesToExtract = std::array {
            HTMLNames::aria_labelAttr.get(),
            HTMLNames::aria_expandedAttr.get(),
            HTMLNames::aria_modalAttr.get(),
            HTMLNames::aria_disabledAttr.get(),
            HTMLNames::aria_checkedAttr.get(),
            HTMLNames::aria_selectedAttr.get(),
            HTMLNames::aria_readonlyAttr.get(),
            HTMLNames::aria_haspopupAttr.get(),
            HTMLNames::aria_descriptionAttr.get(),
            HTMLNames::aria_multilineAttr.get(),
            HTMLNames::aria_valueminAttr.get(),
            HTMLNames::aria_valuemaxAttr.get(),
            HTMLNames::aria_valuenowAttr.get(),
            HTMLNames::aria_valuetextAttr.get(),
        };
        for (auto& attributeName : attributesToExtract) {
            if (auto value = element->attributeWithoutSynchronization(attributeName).string().trim(isASCIIWhitespace); !value.isEmpty())
                ariaAttributes.set(attributeName.toString(), WTF::move(value));
        }
        role = element->attributeWithoutSynchronization(HTMLNames::roleAttr);

        if (!role.isEmpty()) {
            auto shouldSuppressRole = [&] {
                static constexpr auto ignoredRoles = WTF::toArray({
                    "presentation"_s,
                    "none"_s,
                    "generic"_s,
                    "group"_s,
                    "rowgroup"_s,
                    "directory"_s,
                    "complementary"_s,
                    "contentinfo"_s,
                    "tree"_s,
                    "treeitem"_s
                });

                for (auto ignoredRole : ignoredRoles) {
                    if (equalLettersIgnoringASCIICase(role, ignoredRole))
                        return true;
                }

                if (equalLettersIgnoringASCIICase(role, "article"_s) && element->hasTagName(HTMLNames::articleTag))
                    return true;

                if (equalLettersIgnoringASCIICase(role, "navigation"_s) && element->hasTagName(HTMLNames::navTag))
                    return true;

                if (equalLettersIgnoringASCIICase(role, "button"_s) && element->hasTagName(HTMLNames::buttonTag))
                    return true;

                return false;
            }();

            if (shouldSuppressRole)
                role = { };
        }

        title = element->attributeWithoutSynchronization(HTMLNames::titleAttr);

        auto elementAttributesToExtract = std::array { HTMLNames::aria_labeledbyAttr.get(), HTMLNames::aria_labelledbyAttr.get(), HTMLNames::aria_describedbyAttr.get() };
        for (auto& attributeName : elementAttributesToExtract) {
            RefPtr elementForAttribute = element->elementForAttributeInternal(attributeName);
            if (!elementForAttribute)
                continue;

            static constexpr auto maximumLengthForAttributeText = 32;
            auto rawText = plainText(makeRangeSelectingNodeContents(*elementForAttribute)).simplifyWhiteSpace(isASCIIWhitespace);
            auto elementText = normalizeText(WTF::move(rawText), maximumLengthForAttributeText);
            if (elementText.isEmpty())
                continue;

            ariaAttributes.set(attributeName.toString(), WTF::move(elementText));
        }
    }

    bool shouldIdentifyClickableElement = [&] {
        if (context.nodeIdentifierInclusion != NodeIdentifierInclusion::Interactive)
            return false;

        if (CheckedPtr renderer = node.renderer())
            return looksVisuallyClickable(*renderer);

        return false;
    }();

    auto policy = [&] {
        if (eventListeners)
            return FallbackPolicy::Extract;

        if (!ariaAttributes.isEmpty())
            return FallbackPolicy::Extract;

        if (!title.isEmpty())
            return FallbackPolicy::Extract;

        if (!role.isEmpty())
            return FallbackPolicy::Extract;

        if (!clientAttributes.isEmpty())
            return FallbackPolicy::Extract;

        if (shouldIdentifyClickableElement)
            return FallbackPolicy::Extract;

        // With tag names requested, also extract a generic block that renders its own inline content like
        // a paragraph, heading, caption, etc so its tag prefixes that text. Semantic containers are already
        // extracted above; a generic structural wrapper (block-level children) still collapses.
        if (context.originalRequest.includeTagName && isBlock) {
            CheckedPtr renderer = node.renderer();
            if (renderer->childrenInline())
                return FallbackPolicy::Extract;
        }

        return FallbackPolicy::Skip;
    }();

    bool isScrollable = false;

    WTF::switchOn(extractItemData(node, policy, context),
        [&](SkipExtraction skipExtraction) {
            switch (skipExtraction) {
            case SkipExtraction::Self:
                return;
            case SkipExtraction::SelfAndSubtree:
                shouldSkipSubtree = true;
                return;
            }
        },
        [&](URL&& result) {
            ASSERT(context.mergeParagraphs);
            linkURL = WTF::move(result);
        },
        [&](Editable&& result) {
            ASSERT(context.mergeParagraphs);
            editable = WTF::move(result);
        },
        [&](ItemData&& result) {
            Ref nodeForBounds = node;
            if (RefPtr input = dynamicDowncast<HTMLInputElement>(node); input && (isHiddenCheckboxOrRadioButton(*input) || mainFrameViewBounds(*input).isEmpty())) {
                if (RefPtr label = visibleAssociatedLabel(*input, context))
                    nodeForBounds = label.releaseNonNull();
            }
            auto bounds = mainFrameViewBounds(nodeForBounds);

            if (!context.originalRequest.includeClippedContent && isClippedOutByAncestors(nodeForBounds, bounds))
                return;

            if (!context.isCollectingSubtreeOutsideRect() && !context.shouldIncludeNodeWithRect(bounds)) {
                if (context.hasOverflowItemsStack.isEmpty()) {
                    ASSERT_NOT_REACHED();
                    return;
                }

                context.hasOverflowItemsStack.last() = true;
                return;
            }

            isScrollable = std::holds_alternative<ScrollableItemData>(result);

            std::optional<NodeIdentifier> nodeIdentifier;
            if (shouldIdentifyClickableElement || context.contextMenuTargetNode == &node || shouldIncludeNodeIdentifier(context.nodeIdentifierInclusion, eventListeners, AccessibilityObject::ariaRoleToWebCoreRole(role), result))
                nodeIdentifier = node.nodeIdentifier();

            item = { {
                WTF::move(result),
                WTF::move(bounds),
                { },
                node.nodeName(),
                WTF::move(nodeIdentifier),
                { context.frameIdentifier },
                eventListeners,
                WTF::move(ariaAttributes),
                WTF::move(role),
                WTF::move(title),
                WTF::move(clientAttributes),
                WTF::move(classNames),
                WTF::move(idAttribute),
                enclosingBlockNumber,
            } };
        });

    if (shouldSkipSubtree) {
        for (Ref control : std::exchange(context.transparentControlsToExtract, { }))
            extractRecursive(control.get(), parentItem, context);
        return;
    }

    bool onlyCollectTextAndLinks = linkURL || editable;
    if (onlyCollectTextAndLinks) {
        if (auto bounds = mainFrameViewBounds(node); context.shouldIncludeNodeWithRect(bounds) && (context.originalRequest.includeClippedContent || !isClippedOutByAncestors(node, bounds))) {
            item = {
                TextItemData { { }, { }, emptyString(), { } },
                WTF::move(bounds),
                { },
                { },
                { },
                { context.frameIdentifier },
                eventListeners,
                WTF::move(ariaAttributes),
                WTF::move(role),
                WTF::move(title),
                { },
                WTF::move(classNames),
                WTF::move(idAttribute),
                enclosingBlockNumber,
            };
        }
        context.onlyCollectTextAndLinksCount++;
    }

    if (CheckedPtr renderer = node.renderer(); renderer && item) {
        item->hasLineThrough = renderer->style().textDecorationLineInEffect().hasLineThrough();
        item->isVisuallyClickable = looksVisuallyClickable(*renderer);
    }

    if (item) {
        item->visualBlockContainerNumber = context.currentVisualBlockContainerNumber();
        item->isDisabled = isDisabledControlItem(node, item->data);
        if (RefPtr button = dynamicDowncast<HTMLButtonElement>(node))
            item->dataAttributeCandidates = dataAttributeHintCandidates(*button);
    }

    ASSERT_IMPLIES(isScrollable, item);

    if (isScrollable)
        context.hasOverflowItemsStack.append(false);

    bool isCollectedClickableControl = item && context.rectInRootView && (linkURL || isClickableControlItem(*item));
    if (isCollectedClickableControl)
        context.inCollectedClickableControlCount++;

    if (RefPtr container = dynamicDowncast<ContainerNode>(node)) {
        auto& itemForChildren = item ? *item : parentItem;
        RefPtr element = dynamicDowncast<Element>(*container);
        if (element)
            extractPseudoElementBackgroundImage(protect(element->beforePseudoElement()), itemForChildren, context);

        for (Ref child : composedTreeChildren<0>(*container))
            extractRecursive(child.get(), itemForChildren, context);

        if (element)
            extractPseudoElementBackgroundImage(protect(element->afterPseudoElement()), itemForChildren, context);

        if (RefPtr iframe = dynamicDowncast<HTMLIFrameElement>(node); iframe && item && context.originalRequest.includeSameOriginSubframes) {
            if (RefPtr frame = dynamicDowncast<LocalFrame>(iframe->contentFrame())) {
                if (RefPtr document = frame->document(); document && areSameOrigin(*document, protect(node.document()))) {
                    auto [rootItem, textLength] = extractItem([&] {
                        auto request = context.originalRequest;
                        request.targetNodeHandleIdentifier = { };
                        return request;
                    }(), *frame);
                    context.visibleTextLength += textLength;
                    item->children.appendVector(WTF::move(rootItem.children));
                }
            }
        }
    }

    if (isCollectedClickableControl)
        context.inCollectedClickableControlCount--;

    if (isScrollable)
        std::get<ScrollableItemData>(item->data).hasOverflowItems = context.hasOverflowItemsStack.takeLast();

    if (onlyCollectTextAndLinks) {
        if (item) {
            if (linkURL) {
                auto& text = std::get<TextItemData>(item->data);
                text.links.append({ WTF::move(*linkURL), CharacterRange { 0, text.content.length() } });
            }
            if (editable) {
                auto& text = std::get<TextItemData>(item->data);
                text.editable = WTF::move(editable);
            }
        }
        context.onlyCollectTextAndLinksCount--;
    }

    if (!item)
        return;

    if (context.mergeParagraphs && parentItem.children.isEmpty()) {
        if (canMerge(context, parentItem, *item))
            return merge(parentItem, WTF::move(*item));
    }

    if (!parentItem.children.isEmpty()) {
        Borrow children = parentItem.children;
        if (auto& lastChild = children->last(); canMerge(context, lastChild, *item))
            return merge(lastChild, WTF::move(*item));
    }

    parentItem.children.append(WTF::move(*item));
}

static void pruneWhitespaceRecursive(Item& item)
{
    item.children.removeAllMatching([](auto& child) {
        if (!child.children.isEmpty() || !std::holds_alternative<TextItemData>(child.data))
            return false;

        auto& text = std::get<TextItemData>(child.data);
        return !text.editable && text.content.template containsOnly<isASCIIWhitespace>();
    });

    for (auto& child : borrow(item.children))
        pruneWhitespaceRecursive(child);
}

static void pruneEmptyContainersRecursive(Item& item)
{
    for (auto& child : item.children)
        pruneEmptyContainersRecursive(child);

    item.children.removeAllMatching([](auto& child) {
        if (!child.children.isEmpty())
            return false;

        if (!child.eventListeners.isEmpty())
            return false;

        if (!child.ariaAttributes.isEmpty())
            return false;

        if (!child.accessibilityRole.isEmpty())
            return false;

        if (!child.title.isEmpty())
            return false;

        if (!std::holds_alternative<ContainerType>(child.data))
            return false;

        switch (std::get<ContainerType>(child.data)) {
        case ContainerType::Button:
        case ContainerType::Canvas:
            return false;
        default:
            break;
        }
        return true;
    });
}

static bool isRedundantFormWrapper(const Item& item)
{
    if (!std::holds_alternative<FormData>(item.data))
        return false;

    if (!std::get<FormData>(item.data).name.isEmpty())
        return false;

    if (!item.eventListeners.isEmpty() || !item.ariaAttributes.isEmpty() || !item.clientAttributes.isEmpty())
        return false;

    if (!item.accessibilityRole.isEmpty() || !item.title.isEmpty())
        return false;

    if (item.children.size() != 1)
        return false;

    Borrow children = item.children;
    auto& child = children->first();
    if (!std::holds_alternative<ContainerType>(child.data))
        return false;

    return std::get<ContainerType>(child.data) == ContainerType::Button;
}

static void collapseRedundantFormWrappersRecursive(Item& item)
{
    for (auto& child : borrow(item.children)) {
        collapseRedundantFormWrappersRecursive(child);
        if (!isRedundantFormWrapper(child))
            continue;

        auto button = WTF::move(borrow(child.children)->first());
        child = WTF::move(button);
    }
}

static bool isClickableWrapperAroundSingleButtonOrLink(const Item& item)
{
    if (!item.nodeIdentifier || item.children.size() != 1)
        return false;

    if (auto containerType = item.dataAs<ContainerType>(); !containerType || *containerType == ContainerType::Button)
        return false;

    Borrow children = item.children;
    auto& child = children->first();
    if (!child.nodeIdentifier)
        return false;

    return child.hasData<LinkItemData>() || child.dataAs<ContainerType>() == ContainerType::Button;
}

static void elideClickableWrapperIdentifiersRecursive(Item& item, std::optional<NodeIdentifier> contextMenuTargetNodeIdentifier)
{
    for (auto& child : item.children)
        elideClickableWrapperIdentifiersRecursive(child, contextMenuTargetNodeIdentifier);

    if (item.nodeIdentifier != contextMenuTargetNodeIdentifier && isClickableWrapperAroundSingleButtonOrLink(item))
        item.nodeIdentifier = std::nullopt;
}

static bool isIdentifiedLinkOrButton(const Item& item)
{
    if (!item.nodeIdentifier)
        return false;

    if (item.hasData<LinkItemData>() || item.dataAs<ContainerType>() == ContainerType::Button)
        return true;

    return equalLettersIgnoringASCIICase(item.nodeName, "a"_s);
}

static void elideImageIdentifiersInsideLinksOrButtonsRecursive(Item& item, bool closestIdentifiedAncestorIsLinkOrButton, std::optional<NodeIdentifier> contextMenuTargetNodeIdentifier)
{
    if (closestIdentifiedAncestorIsLinkOrButton
        && item.hasData<ImageItemData>()
        && item.nodeIdentifier != contextMenuTargetNodeIdentifier
        && !item.eventListeners.contains(EventListenerCategory::Click))
        item.nodeIdentifier = std::nullopt;

    if (item.nodeIdentifier)
        closestIdentifiedAncestorIsLinkOrButton = isIdentifiedLinkOrButton(item);

    for (auto& child : borrow(item.children))
        elideImageIdentifiersInsideLinksOrButtonsRecursive(child, closestIdentifiedAncestorIsLinkOrButton, contextMenuTargetNodeIdentifier);
}

static Node* nodeFromJSHandle(JSHandleIdentifier identifier)
{
    auto* object = WebKitJSHandle::objectForIdentifier(identifier);
    if (!object)
        return nullptr;

    if (auto* jsNode = dynamicDowncast<JSNode>(object))
        return &jsNode->wrapped();

    return nullptr;
}

static RefPtr<ContainerNode> findLargeContainerAboveNode(Node& node, FloatSize minimumSize, Node* belowRootNode = nullptr)
{
    for (CheckedPtr renderer = node.renderer(); renderer; renderer = renderer->parent()) {
        auto bounds = renderer->absoluteBoundingBoxRect();
        CheckedPtr renderElement = dynamicDowncast<RenderElement>(*renderer);
        bool isFixedOrSticky = renderElement && (renderElement->isFixedPositioned() || renderElement->isStickilyPositioned());
        if ((bounds.width() < minimumSize.width() || bounds.height() < minimumSize.height()) && !isFixedOrSticky)
            continue;

        RefPtr node = renderer->node();
        if (RefPtr containerNode = dynamicDowncast<ContainerNode>(node))
            return containerNode;

        if (belowRootNode && belowRootNode == node)
            break;
    }

    return { };
}

// FIXME: Consider making this size threshold client-configurable in the future.
static constexpr FloatSize minimumSizeForLargeContainer { 280, 300 };

#if ENABLE(DATA_DETECTION)

static RefPtr<ContainerNode> findContainerNodeForDataDetectorResults(Node& rootNode, OptionSet<DataDetectorType> types)
{
    struct RangeAndArea {
        SimpleRange range;
        double area;
    };

    std::optional<RangeAndArea> largestRange;
    for (auto range : DataDetection::detectRanges(makeRangeSelectingNodeContents(rootNode), types)) {
        double areaAboveMaximumYOffset = 0;
        for (auto rect : RenderObject::absoluteTextRects(range)) {
            static constexpr auto maximumYOffset = 3000;
            if (rect.y() < maximumYOffset)
                areaAboveMaximumYOffset += FloatRect { rect }.area();
        }

        if (areaAboveMaximumYOffset <= 0)
            continue;

        if (!largestRange || largestRange->area < areaAboveMaximumYOffset)
            largestRange = { range, areaAboveMaximumYOffset };
    }

    if (!largestRange)
        return { };

    RefPtr commonAncestor = commonInclusiveAncestor<ComposedTree>(largestRange->range);
    if (!commonAncestor)
        return { };

    return findLargeContainerAboveNode(*commonAncestor, minimumSizeForLargeContainer, &rootNode);
}

#endif // ENABLE(DATA_DETECTION)

Result extractItem(Request&& request, LocalFrame& frame)
{
    auto frameID = frame.frameID();
    Item root {
        ScrollableItemData { },
        { } /* rectInRootView */,
        { } /* children */,
        { } /* nodeName */,
        { } /* nodeIdentifier */,
        frameID,
        { } /* eventListeners */,
        { } /* ariaAttributes */,
        { } /* accessibilityRole */,
        { } /* title */,
        { } /* clientAttributes */,
        { } /* classNames */,
        { } /* idAttribute */,
        0 /* enclosingBlockNumber */
    };

    RefPtr document = frame.document();
    if (!document)
        return { root, 0 };

    RefPtr bodyOrDocumentElement = [&] -> RefPtr<Element> {
        if (RefPtr bodyElement = document->body())
            return bodyElement.get();

        return document->documentElement();
    }();

    if (!bodyOrDocumentElement)
        return { root, 0 };

    document->updateLayoutIgnorePendingStylesheets();

    RefPtr extractionRootNode = [&] -> Node* {
        if (!request.targetNodeHandleIdentifier)
            return bodyOrDocumentElement.get();

        return nodeFromJSHandle(*request.targetNodeHandleIdentifier);
    }();

    bool extractingWithDataDetectors = false;
#if ENABLE(DATA_DETECTION)
    if (request.dataDetectorTypes && extractionRootNode) {
        extractionRootNode = findContainerNodeForDataDetectorResults(*extractionRootNode, request.dataDetectorTypes);
        extractingWithDataDetectors = true;
    }
#endif

    if (extractionRootNode)
        addBoxShadowIfNeeded(*extractionRootNode, extractingWithDataDetectors ? "#0088FF"_s : "#ff8d28"_s);

    if (!extractionRootNode)
        return { root, 0 };

    RefPtr view = frame.view();
    if (!view)
        return { root, 0 };

    auto rootContentsSize = view->contentsSize();
    auto rootVisibleSize = view->visibleSize();
    root.data = { ScrollableItemData {
        .contentSize = rootContentsSize,
        .visibleSize = rootVisibleSize,
        .scrollPosition = view->scrollPosition(),
        .scrollOffset = view->scrollOffset(),
        .canScrollHorizontally = rootContentsSize.width() - rootVisibleSize.width() > 1,
        .canScrollVertically = rootContentsSize.height() - rootVisibleSize.height() > 1,
        .isRoot = true,
        .hasOverflowItems = false,
    } };

    root.rectInRootView = view->contentsToMainFrameView(IntRect { IntPoint::zero(), view->contentsSize() });
    if (root.rectInRootView.isEmpty())
        return { root, 0 };

    unsigned visibleTextLength = 0;
    {
        ClientNodeAttributesMap clientNodeAttributes;
        for (auto& [attribute, values] : borrow(request.clientNodeAttributes)) {
            for (auto& [identifier, value] : borrow(values)) {
                RefPtr node = nodeFromJSHandle(identifier);
                if (!node)
                    continue;

                clientNodeAttributes.ensure(*node, [] {
                    return HashMap<String, String> { };
                }).iterator->value.set(attribute, value);
            }
        }

        auto includeTextInAutoFilledControls = request.includeTextInAutoFilledControls ? IncludeTextInAutoFilledControls::Yes : IncludeTextInAutoFilledControls::No;

        HashSet<Ref<Node>> nodesToSkip;
        for (auto identifier : request.handleIdentifiersOfNodesToSkip) {
            if (RefPtr node = nodeFromJSHandle(identifier))
                nodesToSkip.add(node.releaseNonNull());
        }

        RefPtr<Node> contextMenuTargetNode;
        if (request.contextMenuTargetNodeIdentifier)
            contextMenuTargetNode = Node::fromIdentifier(*request.contextMenuTargetNodeIdentifier);

        HashSet<Ref<Node>> additionalContainersToCollect;
        RefPtr extractionRoot = dynamicDowncast<ContainerNode>(*extractionRootNode);
        if (extractionRoot && request.includeOffscreenPasswordFields && request.collectionRectInRootView) {
            OrderedHashSet<Ref<HTMLElement>> targetedElements;
            for (Ref input : descendantsOfType<HTMLInputElement>(*extractionRoot)) {
                if (!input->isPasswordField())
                    continue;

                RefPtr form = input->form();
                if (!form || !input->isShadowIncludingDescendantOf(*form))
                    targetedElements.add(input);

                if (form)
                    targetedElements.add(form.releaseNonNull());
            }

            for (Ref element : targetedElements) {
                static constexpr FloatSize minimumSize { 280, 200 };
                if (RefPtr container = findLargeContainerAboveNode(element, minimumSize)) {
                    addBoxShadowIfNeeded(*container, "#cb30e0"_s);
                    additionalContainersToCollect.add(container.releaseNonNull());
                }
            }
        }

        TraversalContext context {
            .originalRequest = { request },
            .clientNodeAttributes = WTF::move(clientNodeAttributes),
            .visibleText = collectText(*extractionRootNode, includeTextInAutoFilledControls),
            .nodesToSkip = WTF::move(nodesToSkip),
            .contextMenuTargetNode = WTF::move(contextMenuTargetNode),
            .rectInRootView = request.collectionRectInRootView,
            .frameIdentifier = WTF::move(frameID),
            .enclosingBlocks = { },
            .enclosingBlockNumberMap = { },
            .additionalContainersToCollect = WTF::move(additionalContainersToCollect),
            .visualProxiesToSkip = { },
            .transparentControlsToExtract = { },
            .inAdditionalContainerToCollectCount = 0,
            .depth = 0,
            .hasOverflowItemsStack = { false },
            .onlyCollectTextAndLinksCount = 0,
            .mergeParagraphs = request.mergeParagraphs,
            .skipNearlyTransparentContent = request.skipNearlyTransparentContent,
            .detectTextWithUncertainVisibility = request.detectTextWithUncertainVisibility,
            .nodeIdentifierInclusion = request.nodeIdentifierInclusion,
            .includeAccessibilityAttributes = request.includeAccessibilityAttributes,
        };
        extractRecursive(*extractionRootNode, root, context);

        ASSERT(context.hasOverflowItemsStack.size() == 1);
        if (!context.hasOverflowItemsStack.isEmpty())
            std::get<ScrollableItemData>(root.data).hasOverflowItems = context.hasOverflowItemsStack.takeLast();

        visibleTextLength = context.visibleTextLength;
    }

    pruneWhitespaceRecursive(root);
    pruneEmptyContainersRecursive(root);
    collapseRedundantFormWrappersRecursive(root);
    if (request.nodeIdentifierInclusion == NodeIdentifierInclusion::Interactive) {
        elideClickableWrapperIdentifiersRecursive(root, request.contextMenuTargetNodeIdentifier);
        elideImageIdentifiersInsideLinksOrButtonsRecursive(root, false, request.contextMenuTargetNodeIdentifier);
    }

    return { WTF::move(root), visibleTextLength };
}

using Token = Variant<String, IntSize>;
struct TokenAndBlockOffset {
    Vector<Token> tokens;
    int offset { 0 };
};

NODELETE static IntSize reducePrecision(FloatSize size)
{
    static constexpr auto resolution = 10;
    return {
        static_cast<int>(std::round(size.width() / resolution)) * resolution,
        static_cast<int>(std::round(size.height() / resolution)) * resolution
    };
}

enum class TraverseFrameScope : bool { CurrentFrameOnly, IncludeSubframes };

static void extractRenderedTokens(Vector<TokenAndBlockOffset>& tokensAndOffsets, ContainerNode& node, FlowDirection direction, TraverseFrameScope traversalScope)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return;

    auto appendTokens = [&](Vector<Token>&& tokens, IntRect bounds) mutable {
        static constexpr auto minPixelDistanceForNearbyText = 5;
        if (tokens.isEmpty() || bounds.width() <= minPixelDistanceForNearbyText || bounds.height() <= minPixelDistanceForNearbyText)
            return;

        auto offset = [&] {
            switch (direction) {
            case FlowDirection::TopToBottom:
                return bounds.y();
            case FlowDirection::BottomToTop:
                return bounds.maxY();
            case FlowDirection::LeftToRight:
                return bounds.x();
            case FlowDirection::RightToLeft:
                return bounds.maxX();
            }
            ASSERT_NOT_REACHED();
            return 0;
        }();

        auto foundIndex = tokensAndOffsets.reverseFindIf([&](auto& item) {
            return std::abs(offset - item.offset) <= minPixelDistanceForNearbyText;
        });

        if (foundIndex == notFound) {
            tokensAndOffsets.append({ WTF::move(tokens), offset });
            return;
        }

        tokensAndOffsets[foundIndex].tokens.appendVector(WTF::move(tokens));
    };

    if (CheckedPtr frameRenderer = dynamicDowncast<RenderIFrame>(*renderer)) {
        if (RefPtr contentDocument = frameRenderer->iframeElement().contentDocument(); contentDocument && traversalScope == TraverseFrameScope::IncludeSubframes)
            extractRenderedTokens(tokensAndOffsets, *contentDocument, direction, traversalScope);
        return;
    }

    RefPtr frameView = renderer->view().frameView();
    auto appendReplacedContentOrBackgroundImage = [&](auto& renderer) {
        if (!Style::hasImageInAnyLayer(renderer.style().backgroundLayers()) && !is<RenderReplaced>(renderer))
            return;

        auto absoluteRect = renderer.absoluteBoundingBoxRect();
        auto roundedSize = reducePrecision(frameView->absoluteToDocumentRect(absoluteRect).size());
        appendTokens({ { roundedSize } }, frameView->contentsToRootView(absoluteRect));
    };

    appendReplacedContentOrBackgroundImage(*renderer);

    for (CheckedRef descendant : descendantsOfType<RenderObject>(*renderer)) {
        if (descendant->usedStyle().visibility() == UsedVisibility::Hidden)
            continue;

        // Opacity isn't inherited. Text reads it from its parent.
        CheckedRef opacityRenderer = is<RenderText>(descendant) ? *descendant->parent() : descendant.get();
        if (opacityRenderer->style().opacity() < minOpacityToConsiderVisible)
            continue;

        if (RefPtr node = descendant->node(); node && ImageOverlay::isInsideOverlay(*node))
            continue;

        if (CheckedPtr textRenderer = dynamicDowncast<RenderText>(descendant)) {
            if (textRenderer->hasRenderedText()) {
                Vector<Token> tokens;
                for (auto token : textRenderer->text().simplifyWhiteSpace(isASCIIWhitespace).split(' ')) {
                    auto candidate = token.removeCharacters([](char16_t character) {
                        return !u_isalpha(character) && !u_isdigit(character);
                    });
                    if (!candidate.isEmpty())
                        tokens.append({ WTF::move(candidate) });
                }
                appendTokens(WTF::move(tokens), frameView->contentsToRootView(descendant->absoluteBoundingBoxRect()));
            }
            continue;
        }

        if (CheckedPtr frameRenderer = dynamicDowncast<RenderIFrame>(descendant)) {
            if (RefPtr contentDocument = frameRenderer->iframeElement().contentDocument(); contentDocument && traversalScope == TraverseFrameScope::IncludeSubframes)
                extractRenderedTokens(tokensAndOffsets, *contentDocument, direction, traversalScope);
            continue;
        }

        appendReplacedContentOrBackgroundImage(downcast<RenderElement>(descendant));
    }
}

static RenderedText extractRenderedText(ContainerNode& container, FlowDirection direction, FloatSize elementSizeInDocument, TraverseFrameScope traversalScope)
{
    Vector<TokenAndBlockOffset> allTokensAndOffsets;
    extractRenderedTokens(allTokensAndOffsets, container, direction, traversalScope);

    bool ascendingOrder = [&] {
        switch (direction) {
        case FlowDirection::TopToBottom:
        case FlowDirection::LeftToRight:
            return true;
        case FlowDirection::BottomToTop:
        case FlowDirection::RightToLeft:
            return false;
        }
        ASSERT_NOT_REACHED();
        return true;
    }();

    if (ascendingOrder)
        std::ranges::sort(allTokensAndOffsets, std::ranges::less { }, &TokenAndBlockOffset::offset);
    else
        std::ranges::sort(allTokensAndOffsets, std::ranges::greater { }, &TokenAndBlockOffset::offset);

    bool hasLargeReplacedDescendant = false;
    StringBuilder textWithReplacedContent;
    StringBuilder textWithoutReplacedContent;
    auto appendText = [](StringBuilder& builder, const String& string) {
        if (!builder.isEmpty())
            builder.append(' ');
        builder.append(string);
    };

    for (auto& [tokens, offset] : borrow(allTokensAndOffsets)) {
        for (auto& token : borrow(tokens)) {
            switchOn(token, [&](const String& text) {
                appendText(textWithReplacedContent, text);
                appendText(textWithoutReplacedContent, text);
            }, [&](const IntSize& size) {
                if (isLargeReplacedContent(size, elementSizeInDocument))
                    hasLargeReplacedDescendant = true;
                appendText(textWithReplacedContent, makeString('{', size.width(), ',', size.height(), '}'));
            });
        }
    }

    return { textWithReplacedContent.toString(), textWithoutReplacedContent.toString(), hasLargeReplacedDescendant, elementSizeInDocument };
}

RenderedText extractRenderedText(Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return { };

    RefPtr frameView = renderer->view().frameView();
    auto elementSizeInDocument = frameView->absoluteToDocumentRect(renderer->absoluteBoundingBoxRect()).size();
    auto traversalScope = TraverseFrameScope::IncludeSubframes;
    return extractRenderedText(element, renderer->writingMode().blockDirection(), elementSizeInDocument, traversalScope);
}

RenderedText extractRenderedTextPerFrame(Document& frameDocument)
{
    auto traversalScope = TraverseFrameScope::CurrentFrameOnly;
    return extractRenderedText(frameDocument, FlowDirection::TopToBottom, { }, traversalScope);
}

Vector<IntSize> extractLargestReplacedContentSizes(ContainerNode& container)
{
    Vector<TokenAndBlockOffset> tokensAndOffsets;
    auto traversalScope = TraverseFrameScope::IncludeSubframes;
    extractRenderedTokens(tokensAndOffsets, container, FlowDirection::TopToBottom, traversalScope);

    Vector<IntSize> sizes;
    for (auto& [tokens, offset] : borrow(tokensAndOffsets)) {
        for (auto& token : borrow(tokens)) {
            if (auto* size = std::get_if<IntSize>(&token))
                sizes.append(*size);
        }
    }

    // After sorting by descending width, a size is only needed if it's taller than every size before it.
    std::ranges::sort(sizes, [](auto& a, auto& b) {
        return a.width() > b.width() || (a.width() == b.width() && a.height() > b.height());
    });

    Vector<IntSize> largestSizes;
    for (auto& size : borrow(sizes)) {
        if (largestSizes.isEmpty() || size.height() > largestSizes.last().height())
            largestSizes.append(size);
    }
    return largestSizes;
}

bool isLargeReplacedContent(IntSize size, FloatSize elementSizeInDocument)
{
    constexpr auto ratioToConsiderLengthAsLarge = 0.9;
    return size.width() > ratioToConsiderLengthAsLarge * elementSizeInDocument.width() && size.height() > ratioToConsiderLengthAsLarge * elementSizeInDocument.height();
}

static Vector<std::pair<String, MainFrameViewFloatRect>> extractAllTextAndRectsRecursive(Document& document)
{
    RefPtr bodyElement = document.body();
    if (!bodyElement)
        return { };

    RefPtr view = document.view();
    if (!view)
        return { };

    OrderedHashSet<Ref<HTMLFrameOwnerElement>> frameOwners;
    Vector<std::pair<String, MainFrameViewFloatRect>> result;
    auto fullRange = makeRangeSelectingNodeContents(*bodyElement);
    for (TextIterator iterator { fullRange, behaviorsForTextExtraction }; !iterator.atEnd(); iterator.advance()) {
        RefPtr node = iterator.node();
        if (!node)
            continue;

        if (RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(*node))
            frameOwners.add(frameOwner.releaseNonNull());

        auto trimmedText = iterator.text().trim(isASCIIWhitespace<char16_t>);
        if (trimmedText.isEmpty())
            continue;

        CheckedPtr renderer = node->renderer();
        if (!renderer)
            continue;

        FloatRect absoluteBounds;
        auto textRange = iterator.range();
        if (!textRange.collapsed()) {
            absoluteBounds = enclosingIntRect(unionRectIgnoringZeroRects(RenderObject::absoluteBorderAndTextRects(textRange, {
                RenderObject::BoundingRectBehavior::IgnoreTinyRects,
                RenderObject::BoundingRectBehavior::IgnoreEmptyTextSelections,
                RenderObject::BoundingRectBehavior::UseSelectionHeight,
            })));
        }

        if (absoluteBounds.isEmpty())
            absoluteBounds = renderer->absoluteBoundingBoxRect();

        result.append({ trimmedText.toString(), view->contentsToMainFrameView(inContentsSpace(absoluteBounds)) });
    }

    for (auto& frameOwner : frameOwners) {
        RefPtr contentDocument = frameOwner->contentDocument();
        if (!contentDocument)
            continue;

        result.appendVector(extractAllTextAndRectsRecursive(*contentDocument));
    }

    return result;
}

Vector<std::pair<String, MainFrameViewFloatRect>> extractAllTextAndRects(Page& page)
{
    Vector<std::pair<String, MainFrameViewFloatRect>> result;
    for (RefPtr frame = &page.mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame || !localFrame->isRootFrame())
            continue;

        if (RefPtr document = localFrame->document())
            result.appendVector(extractAllTextAndRectsRecursive(*document));
    }
    return result;
}

static std::optional<SimpleRange> searchForClickTarget(Node& container, const String& searchText)
{
    if (searchText.isEmpty())
        return std::nullopt;

    Vector<SimpleRange> candidateRanges;
    auto remainingRange = makeRangeSelectingNodeContents(container);
    while (is_lt(treeOrder(remainingRange.start, remainingRange.end))) {
        auto foundRange = findPlainText(remainingRange, searchText, {
            FindOption::DoNotRevealSelection,
            FindOption::DoNotSetSelection,
            FindOption::CaseInsensitive,
        });

        if (foundRange.collapsed())
            break;

        remainingRange.start = foundRange.end;
        candidateRanges.append(WTF::move(foundRange));

        if (remainingRange.collapsed())
            break;
    }

    if (candidateRanges.isEmpty())
        return std::nullopt;

    if (candidateRanges.size() == 1)
        return candidateRanges.first();

    bool bestRangeIsExactMatch = false;
    bool bestRangeIsClickable = false;
    std::optional<SimpleRange> bestRange;

    for (auto& range : borrow(candidateRanges)) {
        RefPtr ancestor = commonInclusiveAncestor<ComposedTree>(range);
        if (!ancestor)
            continue;

        RefPtr target = lineageOfType<Element>(*ancestor).first();
        if (!target)
            continue;

        bool isClickable = target->willRespondToMouseClickEvents() || target->isLink() || target->isFormListedElement();
        bool isExactMatch = normalizeText(plainText(makeRangeSelectingNodeContents(*ancestor))) == searchText;

        if (!bestRangeIsClickable && isClickable) {
            bestRangeIsClickable = true;
            bestRangeIsExactMatch = isExactMatch;
            bestRange = range;
        } else if (!bestRangeIsExactMatch && isExactMatch) {
            bestRangeIsExactMatch = true;
            bestRangeIsClickable = isClickable;
            bestRange = range;
        }

        if (isExactMatch && isClickable)
            break;
    }

    return bestRange;
}

static std::optional<SimpleRange> searchForText(const SimpleRange& searchRange, const String& searchText)
{
    if (searchText.isEmpty())
        return std::nullopt;

    auto caseSensitiveRange = findPlainText(searchRange, searchText, {
        FindOption::DoNotRevealSelection,
        FindOption::DoNotSetSelection,
    });

    if (!caseSensitiveRange.collapsed())
        return { WTF::move(caseSensitiveRange) };

    auto caseInsensitiveRange = findPlainText(searchRange, searchText, {
        FindOption::DoNotRevealSelection,
        FindOption::DoNotSetSelection,
        FindOption::CaseInsensitive,
    });

    if (!caseInsensitiveRange.collapsed())
        return { WTF::move(caseInsensitiveRange) };

    return { };
}

static std::optional<SimpleRange> searchForText(Node& node, const String& searchText)
{
    return searchForText(makeRangeSelectingNodeContents(node), searchText);
}

static RefPtr<Element> nearestNonInlineAncestor(const Element& element)
{
    static constexpr unsigned maximumAncestorsToTraverse = 4;

    unsigned traversedAncestors = 0;
    for (RefPtr ancestor = element.parentElementInComposedTree(); !!ancestor && traversedAncestors <= maximumAncestorsToTraverse; ancestor = ancestor->parentElementInComposedTree(), ++traversedAncestors) {
        CheckedPtr renderer = ancestor->renderer();
        if (!renderer)
            continue;

        if (!renderer->isInline())
            return ancestor;
    }

    return { };
}

enum class InteractionTextSearchKind : bool { ClickTarget, Text };

static std::optional<SimpleRange> searchForInteractionTargetText(Node& target, const String& searchText, InteractionTextSearchKind kind)
{
    auto search = [kind, searchText](Node& container) {
        if (kind == InteractionTextSearchKind::ClickTarget)
            return searchForClickTarget(container, searchText);
        return searchForText(container, searchText);
    };

    if (auto range = search(target))
        return range;

    RefPtr element = dynamicDowncast<Element>(target);
    if (!element)
        return std::nullopt;

    RefPtr ancestor = nearestNonInlineAncestor(*element);
    if (!ancestor)
        return std::nullopt;

    return search(*ancestor);
}

static String invalidNodeIdentifierDescription(std::optional<NodeIdentifier>&& identifier)
{
    if (!identifier)
        return "Missing nodeIdentifier"_s;

    return makeString("Failed to resolve stale uid="_s, identifier->loggingString());
}

static String searchTextNotFoundDescription(const String& searchText)
{
    return makeString('\'', searchText, "' not found inside the target node"_s);
}

static String alternativeTextForFallbackTextSearch(const Element& element)
{
    if (RefPtr image = dynamicDowncast<HTMLImageElement>(element))
        return image->altText();

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->isImageButton())
            return input->altText();

        if (shouldTreatAsPasswordField(input.get()))
            return { };

        return input->valueWithDefault();
    }

    return { };
}

static bool searchTextMatchesElementLabelOrRenderedText(Element& element, const String& searchText)
{
    auto withoutWhitespace = [](const String& string) {
        return normalizeText(string).removeCharacters([](char16_t character) {
            return isUnicodeWhitespace(character);
        });
    };

    auto strippedSearchText = withoutWhitespace(searchText);
    if (strippedSearchText.isEmpty()) {
        // Err on the side of allowing the interaction.
        return true;
    }

    if (withoutWhitespace(normalizedLabelText(element)).containsIgnoringASCIICase(strippedSearchText))
        return true;

    if (withoutWhitespace(alternativeTextForFallbackTextSearch(element)).containsIgnoringASCIICase(strippedSearchText))
        return true;

    auto range = makeRangeSelectingNodeContents(element);
    if (withoutWhitespace(plainText(range, behaviorsForTextExtraction)).containsIgnoringASCIICase(strippedSearchText))
        return true;

    RefPtr input = dynamicDowncast<HTMLInputElement>(element);
    return input && withoutWhitespace(input->placeholder()).containsIgnoringASCIICase(strippedSearchText);
}

static constexpr auto nullFrameDescription = "Browsing context has been detached"_s;
static constexpr auto interactedWithSelectElementDescription = "Successfully updated option in select element"_s;

static void dispatchSimulatedClick(LocalFrame& frame, IntPoint location, CompletionHandler<void(bool, String&&)>&& completion)
{
    frame.eventHandler().handleMouseMoveEvent({
        location, location, MouseButton::Left, PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    }, nullptr, false, HitTestRequest::Type::IgnoreClipping);

    frame.eventHandler().handleMousePressEvent({
        location, location, MouseButton::Left, PlatformEvent::Type::MousePressed, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    }, HitTestRequest::Type::IgnoreClipping);

    frame.eventHandler().handleMouseReleaseEvent({
        location, location, MouseButton::Left, PlatformEvent::Type::MouseReleased, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    }, HitTestRequest::Type::IgnoreClipping);

    completion(true, { });
}

static void dispatchSimulatedHover(LocalFrame& frame, IntPoint location, CompletionHandler<void(bool, String&&)>&& completion)
{
    frame.eventHandler().handleMouseMoveEvent({
        location, location, std::unexpected { MouseButtonState::None }, PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    });

    completion(true, { });
}

static constexpr auto maximumClickDuration = 60_s;

// Presses at `location` and releases after `duration`, which has already been checked to be a valid, nonzero hold.
static void dispatchSimulatedClickAndHold(LocalFrame& frame, IntPoint location, Seconds duration, CompletionHandler<void(bool, String&&)>&& completion)
{
    ASSERT(duration > 0_s && duration <= maximumClickDuration);

    frame.eventHandler().handleMouseMoveEvent({
        location, location, MouseButton::Left, PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    }, nullptr, false, HitTestRequest::Type::IgnoreClipping);

    frame.eventHandler().handleMousePressEvent({
        location, location, MouseButton::Left, PlatformEvent::Type::MousePressed, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
    }, HitTestRequest::Type::IgnoreClipping);

    // Release on a timer rather than blocking, so that the page keeps running (and can react to the press) while the button is held.
    RunLoop::mainSingleton().dispatchAfter(duration, [frame = Ref { frame }, location, completion = WTF::move(completion)] mutable {
        if (!frame->page() || !frame->view() || !frame->document())
            return completion(false, String { nullFrameDescription });

        frame->eventHandler().handleMouseReleaseEvent({
            location, location, MouseButton::Left, PlatformEvent::Type::MouseReleased, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default
        }, HitTestRequest::Type::IgnoreClipping);

        completion(true, { });
    });
}

static RefPtr<Node> findNodeAtRootViewLocation(const LocalFrameView& view, Document& document, FloatPoint locationInRootView)
{
    static constexpr OptionSet defaultHitTestOptions {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::DisallowUserAgentShadowContent,
        HitTestRequest::Type::IgnoreClipping,
    };

    HitTestResult result { view.rootViewToContents(roundedIntPoint(locationInRootView)) };
    return document.hitTest(defaultHitTestOptions, result) ? result.innerNode() : nullptr;
}

static RefPtr<Element> frontmostHitTestedElementInSubtree(const LocalFrameView& view, Document& document, FloatPoint locationInRootView, const Element& target)
{
    static constexpr OptionSet listBasedHitTestOptions {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::DisallowUserAgentShadowContent,
        HitTestRequest::Type::CollectMultipleElements,
        HitTestRequest::Type::IncludeAllElementsUnderPoint,
    };

    HitTestResult result { view.rootViewToContents(roundedIntPoint(locationInRootView)) };
    document.hitTest(listBasedHitTestOptions, result);

    for (auto& node : result.listBasedTestResult()) {
        RefPtr element = dynamicDowncast<Element>(node.get());
        if (!element)
            element = node->parentElementInComposedTree();

        if (element && (element == &target || element->isShadowIncludingDescendantOf(target)))
            return element;
    }

    return nullptr;
}

static bool isImageCoveredByButtonOrLinkInSameListItem(Node& hitTestedNode, Element& target)
{
    if (!is<SVGSVGElement>(target) && !is<HTMLImageElement>(target))
        return false;

    RefPtr listItem = lineageOfType<HTMLLIElement>(target).first();
    if (!listItem || listItem != lineageOfType<HTMLLIElement>(hitTestedNode).first())
        return false;

    for (Ref ancestor : lineageOfType<Element>(hitTestedNode)) {
        if (ancestor->isLink() || is<HTMLButtonElement>(ancestor))
            return true;
    }

    return false;
}

struct ResolvedMouseTarget {
    Ref<Element> element;
    Ref<LocalFrame> frame;
    Ref<LocalFrameView> view;
    IntPoint centerInRootView;

    // The deepest element containing the matched search text, or `element` when there was no text to match.
    // When the target is the whole page, `element` is the body, so this is what a hit test has to land inside.
    Ref<Element> matchedElement;
};

enum class ScrollTargetIntoView : bool { No, Yes };

static std::expected<ResolvedMouseTarget, String> resolveMouseTarget(Node& targetNode, const String& searchText, ASCIILiteral boxShadowColor, ScrollTargetIntoView scrollTargetIntoView = ScrollTargetIntoView::No)
{
    RefPtr element = dynamicDowncast<Element>(targetNode);
    if (!element)
        element = targetNode.parentElementInComposedTree();

    if (!element || !element->isConnected())
        return makeUnexpected("Target element could not be found; uid may be stale"_s);

    if (element->document().renderTreeState() != Document::RenderTreeState::Built)
        return makeUnexpected("Target belongs to a detached document; uid may be stale"_s);

    if (RefPtr label = visibleLabelStandingInForHiddenControl(*element))
        element = WTF::move(label);

    {
        CheckedPtr renderer = element->renderer();
        if (!renderer)
            return makeUnexpected("Target is not rendered (possibly display: none) or uid may be stale"_s);

        if (renderer->usedStyle().visibility() != UsedVisibility::Visible)
            return makeUnexpected("Target is hidden via CSS visibility"_s);
    }

    Ref document = element->document();
    RefPtr view = document->view();
    if (!view)
        return makeUnexpected("Document is not visible to the user"_s);

    RefPtr frame = document->frame();
    if (!frame)
        return makeUnexpected(String { nullFrameDescription });

    addBoxShadowIfNeeded(targetNode, boxShadowColor);

    std::optional<SimpleRange> foundRange;
    if (!searchText.isEmpty()) {
        foundRange = searchForInteractionTargetText(*element, searchText, InteractionTextSearchKind::ClickTarget);
        if (!foundRange) {
            bool targetIsWholePage = element == document->body() || element.get() == document->documentElement();
            bool matched = targetIsWholePage ? normalizedLabelText(*element).containsIgnoringASCIICase(normalizeText(searchText)) : searchTextMatchesElementLabelOrRenderedText(*element, searchText);
            if (!matched && !element->isLink())
                return makeUnexpected(searchTextNotFoundDescription(searchText));
        }
    }

    RefPtr matchedElement = element;
    if (foundRange) {
        if (RefPtr ancestor = commonInclusiveAncestor<ComposedTree>(*foundRange)) {
            if (RefPtr deeperElement = lineageOfType<Element>(*ancestor).first())
                matchedElement = WTF::move(deeperElement);
        }
    }

    if (scrollTargetIntoView == ScrollTargetIntoView::Yes) {
        matchedElement->scrollIntoViewIfNeeded(false);
        document->updateLayoutIgnorePendingStylesheets();
    }

    std::optional<FloatRect> targetRectInRootView;
    if (foundRange) {
        if (auto absoluteQuads = RenderObject::absoluteTextQuads(*foundRange); !absoluteQuads.isEmpty())
            targetRectInRootView = view->contentsToRootView(absoluteQuads.first().boundingBox());
    }

    if (!targetRectInRootView)
        targetRectInRootView = rootViewBounds(*element);

    return ResolvedMouseTarget { element.releaseNonNull(), frame.releaseNonNull(), view.releaseNonNull(), roundedIntPoint(targetRectInRootView->center()), matchedElement.releaseNonNull() };
}

static void dispatchSimulatedClick(Node& targetNode, const String& searchText, CompletionHandler<void(bool, String&&)>&& completion)
{
    auto resolved = resolveMouseTarget(targetNode, searchText, "#34c759"_s, ScrollTargetIntoView::Yes);
    if (!resolved)
        return completion(false, WTF::move(resolved.error()));

    auto [element, frame, view, centerInRootView, matchedElement] = WTF::move(*resolved);

    if (isInDisabledFormControl(element))
        return completion(false, "Click target is disabled"_s);

    Ref document = element->document();
    if (RefPtr target = findNodeAtRootViewLocation(view, document, centerInRootView); target && (target == element.ptr() || target->isShadowIncludingDescendantOf(element) || isImageCoveredByButtonOrLinkInSameListItem(*target, element))) {
        // Dispatch mouse events over the center of the element, if possible.
        return dispatchSimulatedClick(frame, centerInRootView, WTF::move(completion));
    }

    UserGestureIndicator indicator { IsProcessingUserGesture::Yes, document.ptr() };

    Ref clickTarget = element;
    if (RefPtr descendant = frontmostHitTestedElementInSubtree(view, document, centerInRootView, element))
        clickTarget = descendant.releaseNonNull();

    if (protect(clickTarget)->dispatchSimulatedClick(nullptr, SendMouseUpDownEvents))
        completion(true, { });
    else
        completion(false, "Failed to click (tried falling back to dispatching programmatic click since target could not be hit-tested)"_s);
}

static void dispatchSimulatedClick(NodeIdentifier identifier, const String& searchText, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = Node::fromIdentifier(identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(identifier));

    dispatchSimulatedClick(*foundNode, searchText, WTF::move(completion));
}

static void dispatchSimulatedHover(Node& targetNode, const String& searchText, CompletionHandler<void(bool, String&&)>&& completion)
{
    auto resolved = resolveMouseTarget(targetNode, searchText, "#ff9500"_s);
    if (!resolved)
        return completion(false, WTF::move(resolved.error()));

    return dispatchSimulatedHover(resolved->frame, resolved->centerInRootView, WTF::move(completion));
}

static void dispatchSimulatedHover(NodeIdentifier identifier, const String& searchText, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = Node::fromIdentifier(identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(identifier));

    dispatchSimulatedHover(*foundNode, searchText, WTF::move(completion));
}

static void dispatchSimulatedClickAndHold(Node& targetNode, const String& searchText, Seconds duration, CompletionHandler<void(bool, String&&)>&& completion)
{
    auto resolved = resolveMouseTarget(targetNode, searchText, "#34c759"_s, ScrollTargetIntoView::Yes);
    if (!resolved)
        return completion(false, WTF::move(resolved.error()));

    auto [element, frame, view, centerInRootView, matchedElement] = WTF::move(*resolved);

    if (isInDisabledFormControl(matchedElement))
        return completion(false, "Click target is disabled"_s);

    // Unlike an ordinary click, there is no programmatic fallback that holds a button down, so the target must be the frontmost element at its center.
    // That is checked against the element the text was found in, since `element` is the whole page when the target is only text.
    Ref document = element->document();
    RefPtr target = findNodeAtRootViewLocation(view, document, centerInRootView);
    if (!target || (target != matchedElement.ptr() && !target->isShadowIncludingDescendantOf(matchedElement)))
        return completion(false, "Click target is covered by another element, so it cannot be pressed and held"_s);

    dispatchSimulatedClickAndHold(frame, centerInRootView, duration, WTF::move(completion));
}

static void dispatchSimulatedClickAndHold(NodeIdentifier identifier, const String& searchText, Seconds duration, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = Node::fromIdentifier(identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(identifier));

    dispatchSimulatedClickAndHold(*foundNode, searchText, duration, WTF::move(completion));
}

struct SelectOptionResult {
    bool handled { false };
    String failureReason;
};

static RefPtr<HTMLOptionElement> findOptionMatchingText(const HTMLSelectElement& select, const String& optionText)
{
    Vector<Ref<HTMLOptionElement>> options;
    for (WeakPtr weakItem : select.listItems()) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(weakItem))
            options.append(option.releaseNonNull());
    }

    auto firstOptionWhere = [&](const auto& predicate) -> RefPtr<HTMLOptionElement> {
        for (auto& option : borrow(options)) {
            if (predicate(option))
                return option.ptr();
        }
        return nullptr;
    };

    auto collapseWhitespace = [](const String& text) {
        return text.simplifyWhiteSpace(isASCIIWhitespace);
    };

    auto collapsedText = collapseWhitespace(optionText);
    auto labelOrTextMatchesExactly = [&](HTMLOptionElement& option) {
        return collapseWhitespace(option.label()) == collapsedText
            || collapseWhitespace(option.text()) == collapsedText;
    };

    auto foldedCollapsedText = collapsedText.foldCase();
    auto labelOrTextMatchesIgnoringCase = [&](HTMLOptionElement& option) {
        return collapseWhitespace(option.label()).foldCase() == foldedCollapsedText
            || collapseWhitespace(option.text()).foldCase() == foldedCollapsedText;
    };

    auto valueMatchesExactly = [&](HTMLOptionElement& option) {
        return option.value() == optionText;
    };

    auto foldedText = optionText.foldCase();
    auto valueMatchesIgnoringCase = [&](HTMLOptionElement& option) {
        return option.value().foldCase() == foldedText;
    };

    if (RefPtr option = firstOptionWhere(labelOrTextMatchesExactly))
        return option;

    if (RefPtr option = firstOptionWhere(labelOrTextMatchesIgnoringCase))
        return option;

    if (RefPtr option = firstOptionWhere(valueMatchesExactly))
        return option;

    return firstOptionWhere(valueMatchesIgnoringCase);
}

static SelectOptionResult chooseOption(HTMLSelectElement& select, HTMLOptionElement& option, bool allowMultipleSelection)
{
    if (select.isDisabledFormControl())
        return { true, "Select is disabled"_s };

    if (option.isDisabledFormControl())
        return { true, "Option is disabled"_s };

    addBoxShadowIfNeeded(select, "#34c759"_s);

    UserGestureIndicator indicator { IsProcessingUserGesture::Yes, protect(select.document()).ptr() };
    select.optionSelectedByUser(option.index(), true, allowMultipleSelection);
    return { true, { } };
}

static SelectOptionResult selectOptionMatchingText(NodeIdentifier identifier, const String& optionText)
{
    RefPtr foundNode = Node::fromIdentifier(identifier);
    if (!foundNode)
        return { };

    if (RefPtr select = dynamicDowncast<HTMLSelectElement>(*foundNode)) {
        if (select->isDisabledFormControl())
            return { true, "Select is disabled"_s };

        if (optionText.isEmpty())
            return { };

        RefPtr option = findOptionMatchingText(*select, optionText);
        if (!option)
            return { true, makeString("No option matching "_s, wrapWithDoubleQuotes(normalizeText(optionText)), " in select (selection is unchanged)"_s) };

        return chooseOption(*select, *option, false);
    }

    return { };
}

static SelectOptionResult chooseClickedOption(NodeIdentifier identifier)
{
    RefPtr option = dynamicDowncast<HTMLOptionElement>(Node::fromIdentifier(identifier));
    if (!option)
        return { };

    RefPtr select = option->ownerSelectElement();
    if (!select)
        return { true, "Option does not belong to a select element"_s };

    bool isMultiple = select->multiple();
    auto result = chooseOption(*select, *option, isMultiple);
    if (isMultiple && result.failureReason.isEmpty()) {
        if (RefPtr page = select->document().page())
            page->setSelectElementShowingOptionsForTextExtraction(select.get());
    }
    return result;
}

NODELETE static Element* bodyOrDocumentElement(const LocalFrame& frame)
{
    if (auto* document = frame.document()) {
        if (auto* body = document->body())
            return body;

        return document->documentElement();
    }

    return nullptr;
}

NODELETE static RefPtr<Node> resolveNodeWithBodyOrDocumentElementAsFallback(const LocalFrame& frame, std::optional<NodeIdentifier> identifier)
{
    if (identifier)
        return Node::fromIdentifier(WTF::move(*identifier));

    return bodyOrDocumentElement(frame);
}

static std::optional<SimpleRange> rangeForTextInContainer(const String& searchText, Ref<Node>&& nodeMoveIn)
{
    const Ref node = WTF::move(nodeMoveIn);
    if (searchText.isEmpty() && !is<HTMLBodyElement>(node))
        return makeRangeSelectingNodeContents(node);

    return searchForText(node, searchText);
}

static void selectText(LocalFrame& frame, std::optional<NodeIdentifier>&& identifier, const String& searchText, bool revealText, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(WTF::move(identifier)));

    if (RefPtr control = dynamicDowncast<HTMLTextFormControlElement>(*foundNode)) {
        // FIXME: This should probably honor `searchText`.
        control->select();
        addBoxShadowIfNeeded(*control, "#34c759"_s);
        return completion(true, { });
    }

    auto targetRange = rangeForTextInContainer(searchText, *foundNode);
    if (!targetRange)
        return completion(false, searchTextNotFoundDescription(searchText));

    Ref document = foundNode->document();
    if (!document->selection().setSelectedRange(*targetRange, Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes))
        return completion(false, "Failed to set selected range"_s);

    if (revealText)
        document->selection().revealSelection();

    return completion(true, { });
}

static void highlightText(LocalFrame& frame, std::optional<NodeIdentifier>&& identifier, const String& searchText, bool scrollToVisible, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(WTF::move(identifier)));

    auto range = rangeForTextInContainer(searchText, *foundNode);
    if (!range)
        return completion(false, searchTextNotFoundDescription(searchText));

    Ref document = foundNode->document();
    RefPtr view = document->view();
    if (!view)
        return completion(false, nullFrameDescription);

    protect(document->textExtractionHighlightRegistry())->addAnnotationHighlightWithRange(StaticRange::create(*range));

    if (scrollToVisible)
        view->revealRangeWithTemporarySelection(*range);

    return completion(true, { });
}

static String shortenedHREFAttributeForDescription(const String& hrefAttribute)
{
    static constexpr unsigned maximumLength = 80;

    auto result = hrefAttribute;
    if (auto queryIndex = result.find('?'); queryIndex != notFound)
        result = makeString(StringView(result).left(queryIndex + 1), horizontalEllipsis);

    if (result.length() > maximumLength)
        result = makeString(StringView(result).left(maximumLength - 1), horizontalEllipsis);

    return result;
}

struct ScrollableContainer {
    RefPtr<Element> element;
    WeakPtr<ScrollableArea> scrollableArea;
};

static RefPtr<Element> closestLinkOrButtonAncestor(const Element& element)
{
    for (RefPtr ancestor = element.parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
        if (ancestor->isLink() || is<HTMLButtonElement>(*ancestor))
            return ancestor;

        if (RefPtr input = dynamicDowncast<HTMLInputElement>(*ancestor)) {
            if (input->isSubmitButton() || input->isTextButton())
                return ancestor;
        }
    }

    return nullptr;
}

static bool containsLetterOrDigit(StringView text)
{
    return text.contains([](auto character) {
        return u_isalpha(character) || u_isdigit(character);
    });
}

enum class AdjacentTextSearchDirection : bool { Backward, Forward };

static String adjacentRenderedTextLabel(const Element& element, AdjacentTextSearchDirection direction, const Node* stayWithin)
{
    static constexpr unsigned maximumAdjacentTextNodesToSearch = 16;
    static constexpr unsigned maximumAdjacentTextLength = 40;

    auto advance = [direction, stayWithin](const Node& current) -> Node* {
        if (direction == AdjacentTextSearchDirection::Backward)
            return NodeTraversal::previous(current, stayWithin);
        return NodeTraversal::next(current, stayWithin);
    };

    auto firstNodeToExamine = [&element, direction, stayWithin]() -> Node* {
        if (direction == AdjacentTextSearchDirection::Backward)
            return NodeTraversal::previous(element, stayWithin);
        return NodeTraversal::nextSkippingChildren(element, stayWithin);
    };

    unsigned examinedTextNodes = 0;
    Vector<String> collected;
    for (RefPtr node = firstNodeToExamine(); node; node = advance(*node)) {
        RefPtr text = dynamicDowncast<Text>(*node);
        if (!text || !text->renderer())
            continue;

        if (shouldTreatAsPasswordField(text->shadowHost()))
            continue;

        if (++examinedTextNodes > maximumAdjacentTextNodesToSearch)
            break;

        auto normalized = normalizeText(text->data());
        if (normalized.isEmpty())
            continue;

        collected.append(normalized);
        if (containsLetterOrDigit(normalized))
            break;
    }

    if (direction == AdjacentTextSearchDirection::Backward)
        collected.reverse();

    if (collected.isEmpty())
        return { };

    auto joined = makeStringByJoining(borrow(collected)->span(), " "_s);
    if (!containsLetterOrDigit(joined))
        return { };

    if (joined.length() > maximumAdjacentTextLength)
        joined = makeString(StringView { joined }.left(maximumAdjacentTextLength - 3), "..."_s);

    return joined;
}

static String adjacentRenderedTextLabelDescription(const Element& element, Vector<String>& stringsToValidate)
{
    auto describe = [&](ASCIILiteral prefix, String&& text) {
        stringsToValidate.append(text);
        return makeString(prefix, wrapWithDoubleQuotes(WTF::move(text)));
    };

    if (RefPtr bound = nearestNonInlineAncestor(element)) {
        auto textBefore = adjacentRenderedTextLabel(element, AdjacentTextSearchDirection::Backward, bound.get());
        auto textAfter = adjacentRenderedTextLabel(element, AdjacentTextSearchDirection::Forward, bound.get());

        if (!textBefore.isEmpty() && !textAfter.isEmpty()) {
            stringsToValidate.append(textBefore);
            stringsToValidate.append(textAfter);
            return makeString(" between rendered text "_s, wrapWithDoubleQuotes(WTF::move(textBefore)), " and "_s, wrapWithDoubleQuotes(WTF::move(textAfter)));
        }

        if (!textBefore.isEmpty())
            return describe(" after rendered text "_s, WTF::move(textBefore));

        if (!textAfter.isEmpty())
            return describe(" before rendered text "_s, WTF::move(textAfter));
    }

    if (auto textBefore = adjacentRenderedTextLabel(element, AdjacentTextSearchDirection::Backward, protect(element.document().documentElement()).get()); !textBefore.isEmpty())
        return describe(" after rendered text "_s, WTF::move(textBefore));

    return { };
}

static bool hrefLacksEnoughContext(StringView href)
{
    return href.isEmpty() || href == "#"_s || startsWithLettersIgnoringASCIICase(href, "javascript:"_s);
}

static bool containsMultipleWords(StringView text)
{
    UBreakIterator* iterator = WTF::wordBreakIterator(text);
    if (!iterator)
        return false;

    unsigned wordCount = 0;
    ubrk_first(iterator);
    for (int position = ubrk_next(iterator); position != UBRK_DONE; position = ubrk_next(iterator)) {
        if (!isWordTextBreak(iterator))
            continue;

        if (++wordCount > 1)
            return true;
    }

    return false;
}

static String normalizedAltText(const Element& element)
{
    if (RefPtr image = dynamicDowncast<HTMLImageElement>(element))
        return normalizeText(image->attributeWithoutSynchronization(HTMLNames::altAttr));

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->isImageButton())
            return normalizeText(input->attributeWithoutSynchronization(HTMLNames::altAttr));
    }

    return { };
}

static String labelTextForDescription(Element& element, IncludeAssociatedLabels includeAssociatedLabels = IncludeAssociatedLabels::No)
{
    if (auto text = normalizedLabelText(element, includeAssociatedLabels); !text.isEmpty())
        return text;

    return normalizedAltText(element);
}

static bool hasNoRenderedTextOrLabeledChild(Element& element)
{
    if (containsLetterOrDigit(normalizeText(plainText(makeRangeSelectingNodeContents(element), behaviorsForTextExtraction))))
        return false;

    for (Ref child : descendantsOfType<Element>(element)) {
        if (!labelTextForDescription(child).isEmpty())
            return false;
    }

    return true;
}

static RefPtr<Element> onlyElementChild(Element& element)
{
    RefPtr<Element> onlyChild;
    for (Ref child : childrenOfType<Element>(element)) {
        if (onlyChild)
            return nullptr;
        onlyChild = child.ptr();
    }
    return onlyChild;
}

static bool isUnlabeledIcon(Element& icon)
{
    if (RefPtr image = dynamicDowncast<HTMLImageElement>(icon))
        return normalizeText(image->altText()).isEmpty();

    if (RefPtr svg = dynamicDowncast<SVGSVGElement>(icon))
        return svgAltText(*svg).isEmpty();

    return false;
}

static bool hasSingleUnlabeledIconChild(Element& element)
{
    RefPtr icon = onlyElementChild(element);
    if (!icon || !icon->attributeWithoutSynchronization(HTMLNames::titleAttr).isEmpty())
        return false;

    if (isUnlabeledIcon(*icon))
        return true;

    RefPtr wrappedIcon = onlyElementChild(*icon);
    return wrappedIcon && wrappedIcon->attributeWithoutSynchronization(HTMLNames::titleAttr).isEmpty() && isUnlabeledIcon(*wrappedIcon);
}

static String textDescription(Element& element, Vector<String>& stringsToValidate, bool isTargetElement = true)
{
    StringBuilder description;

    if (element.hasEditableStyle())
        description.append("editable "_s);

    auto tagName = element.tagName().convertToASCIILowercase();
    if (element.isLink())
        description.append("link"_s);
    else
        description.append(tagName);

    auto needsParentContext = true;
    auto hasAccessibleName = false;
    auto hrefLacksEnoughContext = false;

    if (element.isLink()) {
        if (auto text = normalizeText(element.attributeWithoutSynchronization(HTMLNames::hrefAttr)); !text.isEmpty()) {
            auto shortenedHREF = shortenedHREFAttributeForDescription(text);
            hrefLacksEnoughContext = TextExtraction::hrefLacksEnoughContext(shortenedHREF);
            description.append(makeString(" with href "_s, wrapWithDoubleQuotes(shortenedHREF)));
            stringsToValidate.append(WTF::move(shortenedHREF));
            needsParentContext = false;
            hasAccessibleName = !hrefLacksEnoughContext;
        }
    }

    if (auto text = normalizeText(element.attributeWithoutSynchronization(HTMLNames::roleAttr)); !text.isEmpty() && text != tagName) {
        description.append(makeString(" with role "_s, wrapWithDoubleQuotes(WTF::move(text))));
        needsParentContext = false;
        hasAccessibleName = true;
    }

    if (auto text = labelTextForDescription(element, IncludeAssociatedLabels::Yes); !text.isEmpty()) {
        description.append(makeString(" labeled "_s, wrapWithDoubleQuotes(WTF::move(text))));
        stringsToValidate.append(WTF::move(text));
        needsParentContext = false;
        hasAccessibleName = true;
    }

    if (auto text = normalizeText(element.attributeWithoutSynchronization(HTMLNames::titleAttr)); !text.isEmpty()) {
        description.append(makeString(" titled "_s, wrapWithDoubleQuotes(WTF::move(text))));
        stringsToValidate.append(WTF::move(text));
        needsParentContext = false;
        hasAccessibleName = true;
    }

    if (auto text = element.attributeWithoutSynchronization(HTMLNames::typeAttr); !text.isEmpty() && text != tagName)
        description.append(makeString(" of type "_s, text));

    if (auto text = normalizeText(element.attributeWithoutSynchronization(HTMLNames::placeholderAttr)); !text.isEmpty()) {
        description.append(makeString(" with placeholder "_s, wrapWithDoubleQuotes(WTF::move(text))));
        stringsToValidate.append(WTF::move(text));
        needsParentContext = false;
        hasAccessibleName = true;
    }

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        bool includeValue = std::ranges::any_of(std::array { "submit"_s, "button"_s, "reset"_s }, [&](const auto& typeToInclude) {
            return equalLettersIgnoringASCIICase(input->type(), typeToInclude);
        });

        if (includeValue) {
            if (auto text = normalizeText(input->value()); !text.isEmpty()) {
                description.append(makeString(" with value "_s, wrapWithDoubleQuotes(WTF::move(text))));
                stringsToValidate.append(WTF::move(text));
                needsParentContext = false;
                hasAccessibleName = true;
            }
        }
    }

    static constexpr auto maximumNumberOfClasses = 3;

    if (auto text = element.attributeWithoutSynchronization(HTMLNames::idAttr); isCandidateClassOrId(text)) {
        description.append(makeString(" with id "_s, wrapWithDoubleQuotes(text)));
        needsParentContext = false;
    }

    if (auto classValue = element.attributeWithoutSynchronization(HTMLNames::classAttr); !classValue.isEmpty()) {
        Vector<String, maximumNumberOfClasses> humanReadableClassNames;
        for (auto className : StringView { classValue }.split(' ')) {
            if (!isCandidateClassOrId(className))
                continue;

            humanReadableClassNames.append(className.toString());
            if (humanReadableClassNames.size() >= maximumNumberOfClasses)
                break;
        }

        if (!humanReadableClassNames.isEmpty()) {
            auto classOrClasses = humanReadableClassNames.size() > 1 ? " with classes "_s : " with class "_s;
            description.append(makeString(classOrClasses, wrapWithDoubleQuotes(makeStringByJoining(borrow(humanReadableClassNames)->span(), " "_s))));
            needsParentContext = false;
        }
    }

    if (!hasAccessibleName && is<HTMLButtonElement>(element) && hasSingleUnlabeledIconChild(element) && hasNoRenderedTextOrLabeledChild(element)) {
        if (auto candidates = dataAttributeHintCandidates(element); !candidates.isEmpty()) {
            Borrow borrowedCandidates = candidates;
            auto& [name, value] = borrowedCandidates->first();
            description.append(makeString(" with "_s, name, ' ', wrapWithDoubleQuotes(value)));
            needsParentContext = false;
        }
    }

    auto elementDescription = description.toString();

    if (isTargetElement && is<HTMLImageElement>(element)) {
        if (RefPtr ancestor = closestLinkOrButtonAncestor(element)) {
            auto ancestorDescription = textDescription(*ancestor, stringsToValidate, false);
            if (!ancestorDescription.isEmpty())
                return makeString(WTF::move(elementDescription), " under "_s, WTF::move(ancestorDescription));
        }
    }

    String neighborTextDescription;
    if (isTargetElement && !hasAccessibleName) {
        bool isSingleWordLinkWithoutDestination = hrefLacksEnoughContext
            && !containsMultipleWords(normalizeText(plainText(makeRangeSelectingNodeContents(element), behaviorsForTextExtraction)));

        if (is<HTMLImageElement>(element) || element.isSVGElement() || hasNoRenderedTextOrLabeledChild(element) || isSingleWordLinkWithoutDestination) {
            bool hasImageAltText = false;
            if (RefPtr image = dynamicDowncast<HTMLImageElement>(element))
                hasImageAltText = !normalizeText(image->altText()).isEmpty();

            if (!hasImageAltText)
                neighborTextDescription = adjacentRenderedTextLabelDescription(element, stringsToValidate);
        }
    }

    auto describedElement = [&] {
        return makeString(elementDescription, neighborTextDescription);
    };

    if (!needsParentContext)
        return describedElement();

    RefPtr parent = element.parentElementInComposedTree();
    if (!parent)
        return describedElement();

    auto parentDescription = textDescription(*parent, stringsToValidate, false);
    if (parentDescription.isEmpty())
        return describedElement();

    if (isTargetElement)
        return makeString(describedElement(), " under "_s, WTF::move(parentDescription));

    return parentDescription;
}

static String textDescription(Element& element)
{
    Vector<String> ignoredStringsToValidate;
    return textDescription(element, ignoredStringsToValidate);
}

static String textDescription(Node* node, Vector<String>& stringsToValidate)
{
    if (!node)
        return { };

    addBoxShadowIfNeeded(*node, "#ff383c"_s);

    auto addRenderedTextOrLabeledChild = [&](const String& description) {
        StringBuilder extendedDescription;
        extendedDescription.append(description);

        String renderedTextSuffix;
        auto range = makeRangeSelectingNodeContents(*node);
        if (auto text = normalizeText(plainText(range, behaviorsForTextExtraction)); !text.isEmpty()) {
            stringsToValidate.append(text);
            extendedDescription.append(makeString(", with rendered text "_s, wrapWithDoubleQuotes(WTF::move(text))));
        }

        String labeledChildSuffix;
        if (RefPtr container = dynamicDowncast<ContainerNode>(node)) {
            for (Ref child : descendantsOfType<Element>(*container)) {
                auto label = labelTextForDescription(child);
                if (label.isEmpty())
                    continue;

                stringsToValidate.append(label);
                extendedDescription.append(makeString(", containing child labeled "_s, wrapWithDoubleQuotes(WTF::move(label))));
                break;
            }
        }

        return extendedDescription.toString();
    };

    if (RefPtr element = dynamicDowncast<Element>(*node))
        return addRenderedTextOrLabeledChild(textDescription(*element, stringsToValidate));

    if (RefPtr parentElement = node->parentElementInComposedTree())
        return addRenderedTextOrLabeledChild(makeString("child node of "_s, textDescription(*parentElement, stringsToValidate)));

    return { };
}

static String textDescription(std::optional<NodeIdentifier> identifier, Vector<String>& stringsToValidate)
{
    if (!identifier)
        return { };

    return textDescription(RefPtr { Node::fromIdentifier(*identifier) }.get(), stringsToValidate);
}

static bool searchTextMatchesUnrenderedElementText(const Element& element, const String& searchText)
{
    if (containsInteractiveDescendant(element))
        return false;

    CheckedPtr box = dynamicDowncast<RenderBox>(element.renderer());
    if (!box)
        return false;

    static constexpr auto maximumTargetHeight = 100;
    static constexpr auto maximumTargetWidth = 400;
    if (box->borderBoxHeight().toFloat() > maximumTargetHeight || box->borderBoxWidth().toFloat() > maximumTargetWidth)
        return false;

    auto withoutWhitespace = [](const String& string) {
        return normalizeText(string).removeCharacters([](char16_t character) {
            return isUnicodeWhitespace(character);
        });
    };

    auto strippedSearchText = withoutWhitespace(searchText);
    return !strippedSearchText.isEmpty() && withoutWhitespace(element.textContent()).containsIgnoringASCIICase(strippedSearchText);
}

static String textDescription(LocalFrame& frame, std::optional<NodeIdentifier> identifier, const String& searchText, Action action, Vector<String>& stringsToValidate)
{
    if (!identifier && searchText.isEmpty())
        return { };

    RefPtr target = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!target)
        return { };

    auto searchTextPrefix = emptyString();
    if (!searchText.isEmpty()) {
        auto range = searchForInteractionTargetText(*target, searchText, action == Action::Click ? InteractionTextSearchKind::ClickTarget : InteractionTextSearchKind::Text);
        if (range) {
            target = commonInclusiveAncestor<ComposedTree>(*range);
            if (!target)
                return { };

            auto escapedSearchText = normalizeText(searchText);
            stringsToValidate.append(escapedSearchText);
            searchTextPrefix = makeString(wrapWithDoubleQuotes(escapedSearchText), " in "_s);
        } else {
            RefPtr element = dynamicDowncast<Element>(target.get());
            if (!identifier || !element)
                return { };

            if (!element->isLink() && !is<HTMLFormControlElement>(element)) {
                if (!searchTextMatchesElementLabelOrRenderedText(*element, searchText) && !searchTextMatchesUnrenderedElementText(*element, searchText))
                    return { };
            }
        }
    }

    return makeString(WTF::move(searchTextPrefix), textDescription(target.get(), stringsToValidate));
}

static String textDescription(LocalFrame& frame, FloatPoint locationInRootView, Vector<String>& stringsToValidate)
{
    RefPtr document = frame.document();
    if (!document)
        return { };

    RefPtr view = frame.view();
    if (!view)
        return { };

    RefPtr targetNode = findNodeAtRootViewLocation(*view, *document, locationInRootView);
    if (!targetNode)
        return { };

    return textDescription(targetNode.get(), stringsToValidate);
}

static ScrollableContainer findLargeScrollableContainer(LocalFrame& frame)
{
    RefPtr view = frame.view();
    if (!view)
        return { };

    auto viewportArea = view->visibleSize().area<RecordOverflow>();
    if (viewportArea.hasOverflowed() || viewportArea <= 0)
        return { };

    RefPtr document = frame.document();
    CheckedPtr renderView = document ? document->renderView() : nullptr;
    if (!renderView)
        return { };

    ScrollableContainer best;
    unsigned bestArea = 0;

    for (CheckedRef descendant : descendantsOfType<RenderBox>(*renderView)) {
        if (!descendant->canBeScrolledAndHasScrollableArea())
            continue;

        RefPtr element = descendant->element();
        if (!element || is<HTMLIFrameElement>(*element))
            continue;

        CheckedPtr layer = descendant->layer();
        if (!layer)
            continue;

        CheckedPtr scrollableArea = layer->scrollableArea();
        if (!scrollableArea)
            continue;

        auto maxOffset = scrollableArea->maximumScrollOffset();
        if (!maxOffset.x() && !maxOffset.y())
            continue;

        auto area = scrollableArea->visibleSize().area<RecordOverflow>();
        if (area.hasOverflowed())
            continue;

        if (area < viewportArea / 2)
            continue;

        if (area <= bestArea)
            continue;

        bestArea = area;
        best.element = WTF::move(element);
        best.scrollableArea = scrollableArea.get();
    }

    return best;
}

static std::optional<std::pair<String, ScrollableContainer>> redirectToLargeScrollableContainerIfNeeded(LocalFrame& frame, bool identifierProvided, ScrollableArea* scroller, Vector<String>& stringsToValidate)
{
    if (identifierProvided)
        return { };

    if (!scroller)
        return { };

    auto maxOffset = protect(scroller)->maximumScrollOffset();
    if (!maxOffset.isZero())
        return { };

    auto [element, scrollableArea] = findLargeScrollableContainer(frame);
    if (!element || !scrollableArea)
        return { };

    StringBuilder description;
    auto tagName = protect(element)->tagName().convertToASCIILowercase();
    description.append(tagName);

    if (auto label = normalizedLabelText(*protect(element)); !label.isEmpty()) {
        description.append(makeString(" labeled "_s, wrapWithDoubleQuotes(label)));
        stringsToValidate.append(WTF::move(label));
    } else if (auto role = normalizeText(element->attributeWithoutSynchronization(HTMLNames::roleAttr)); !role.isEmpty() && role != tagName) {
        description.append(makeString(" with role "_s, wrapWithDoubleQuotes(role)));
        stringsToValidate.append(WTF::move(role));
    }

    return { { description.toString(), { WTF::move(element), WTF::move(scrollableArea) } } };
}

static void scrollBy(LocalFrame& frame, std::optional<NodeIdentifier>&& identifier, FloatSize scrollDelta, Vector<String>& stringsToValidate, CompletionHandler<void(bool, String&&)>&& completion)
{
    bool identifierProvided = identifier.has_value();
    RefPtr foundNode = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(WTF::move(identifier)));

    WeakPtr weakScroller = CheckedRef { frame.eventHandler() }->enclosingScrollableArea(foundNode.get());
    if (!weakScroller)
        return completion(false, "No scrollable area found"_s);

    String fallbackDescription;
    if (auto fallbackResult = redirectToLargeScrollableContainerIfNeeded(protect(frame), identifierProvided, protect(weakScroller), stringsToValidate)) {
        fallbackDescription = WTF::move(fallbackResult->first);
        foundNode = WTF::move(fallbackResult->second.element);
        weakScroller = WTF::move(fallbackResult->second.scrollableArea);
    }

    addBoxShadowIfNeeded(*foundNode, "#34c759"_s);
    CheckedPtr scroller = weakScroller;
    scroller->scrollToOffsetWithoutAnimation(FloatPoint { scroller->scrollOffset() } + scrollDelta);

    String summary;
    if (!fallbackDescription.isEmpty())
        summary = makeString("Scrolled within "_s, WTF::move(fallbackDescription), " (root frame is unscrollable)"_s);

    completion(true, WTF::move(summary));
}

static void scrollToNextPage(LocalFrame& frame, std::optional<NodeIdentifier>&& identifier, Vector<String>& stringsToValidate, CompletionHandler<void(bool, String&&)>&& completion)
{
    bool identifierProvided = identifier.has_value();
    RefPtr foundNode = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(WTF::move(identifier)));

    WeakPtr weakScroller = CheckedRef { frame.eventHandler() }->enclosingScrollableArea(foundNode.get());
    if (!weakScroller)
        return completion(false, "No scrollable area found"_s);

    String fallbackDescription;
    if (auto fallbackResult = redirectToLargeScrollableContainerIfNeeded(frame, identifierProvided, protect(weakScroller), stringsToValidate)) {
        fallbackDescription = WTF::move(fallbackResult->first);
        foundNode = WTF::move(fallbackResult->second.element);
        weakScroller = WTF::move(fallbackResult->second.scrollableArea);
    }

    addBoxShadowIfNeeded(*foundNode, "#34c759"_s);

    CheckedPtr scroller = weakScroller;
    auto currentOffset = scroller->scrollOffset();
    auto maxOffset = scroller->maximumScrollOffset();

    bool scrollsHorizontally = maxOffset.x() > maxOffset.y();
    bool isAtEnd = scrollsHorizontally ? currentOffset.x() >= maxOffset.x() : currentOffset.y() >= maxOffset.y();
    bool isRTL = scroller->shouldPlaceVerticalScrollbarOnLeft();

    auto buildSummary = [&](int distance, ASCIILiteral direction, ASCIILiteral wrapNote) -> String {
        StringBuilder builder;
        builder.append(makeString("Scrolled "_s, distance, "px "_s, direction));
        if (!fallbackDescription.isEmpty()) {
            builder.append(makeString(" within "_s, fallbackDescription));
            if (wrapNote.isNull())
                builder.append(" (root frame is unscrollable)"_s);
            else
                builder.append(makeString(" (root frame is unscrollable, "_s, wrapNote, ')'));
        } else if (!wrapNote.isNull())
            builder.append(makeString(" ("_s, wrapNote, ')'));
        return builder.toString();
    };

    if (isAtEnd) {
        scroller->scrollToOffsetWithoutAnimation({ });
        auto direction = scrollsHorizontally ? (isRTL ? "right"_s : "left"_s) : "up"_s;
        auto distance = scrollsHorizontally ? roundToInt(currentOffset.x()) : roundToInt(currentOffset.y());
        completion(true, buildSummary(distance, direction, "wrapped to start"_s));
    } else {
        auto visibleSize = scroller->visibleSize();
        auto delta = scrollsHorizontally ? FloatSize { static_cast<float>(visibleSize.width()), 0 } : FloatSize { 0, static_cast<float>(visibleSize.height()) };
        scroller->scrollToOffsetWithoutAnimation(FloatPoint { currentOffset } + delta);
        auto direction = scrollsHorizontally ? (isRTL ? "left"_s : "right"_s) : "down"_s;
        auto distance = scrollsHorizontally
            ? std::min(roundToInt(visibleSize.width()), roundToInt(maxOffset.x() - currentOffset.x()))
            : std::min(roundToInt(visibleSize.height()), roundToInt(maxOffset.y() - currentOffset.y()));
        completion(true, buildSummary(distance, direction, ASCIILiteral { }));
    }
}

static void scrollToReveal(LocalFrame& frame, std::optional<NodeIdentifier>&& identifier, String&& searchText, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr searchScope = resolveNodeWithBodyOrDocumentElementAsFallback(frame, identifier);
    if (!searchScope)
        return completion(false, invalidNodeIdentifierDescription(WTF::move(identifier)));

    auto foundRange = searchForText(*searchScope, searchText);
    if (!foundRange && identifier) {
        if (RefPtr fallbackScope = bodyOrDocumentElement(frame); fallbackScope && fallbackScope != searchScope) {
            // Fall back to searching the rest of the document (after the start of the target node).
            if (auto expandedRange = makeSimpleRange(positionBeforeNode(*searchScope), positionAfterNode(*fallbackScope)))
                foundRange = searchForText(WTF::move(*expandedRange), searchText);
        }
    }
    if (!foundRange)
        return completion(false, searchTextNotFoundDescription(searchText));

    RefPtr elementToReveal = lineageOfType<Element>(foundRange->startContainer()).first();
    if (!elementToReveal)
        return completion(false, searchTextNotFoundDescription(searchText));

    elementToReveal->scrollIntoView();
    completion(true, { });
}

static bool simulateKeyPress(LocalFrame& frame, const String& key)
{
    auto keyDown = PlatformKeyboardEvent::syntheticEventFromText(PlatformEvent::Type::KeyDown, key);
    if (!keyDown)
        return false;

    auto keyUp = PlatformKeyboardEvent::syntheticEventFromText(PlatformEvent::Type::KeyUp, key);
    if (!keyUp)
        return false;

    frame.eventHandler().keyEvent(*keyDown);
    frame.eventHandler().keyEvent(*keyUp);
    return true;
}

static void simulateKeyPress(LocalFrame& targetFrame, std::optional<NodeIdentifier>&& identifier, const String& text, CompletionHandler<void(bool, String&&)>&& completion)
{
    if (identifier) {
        RefPtr focusTarget = dynamicDowncast<Element>(Node::fromIdentifier(*identifier));
        if (!focusTarget)
            return completion(false, makeString(identifier->loggingString()));

        if (focusTarget != protect(focusTarget->document())->activeElement())
            focusTarget->focus();
    }

    String canonicalKey = text;
    if (text == "\n"_s || text == "Return"_s)
        canonicalKey = "Enter"_s;
    else if (text == "Left"_s || text == "Right"_s || text == "Up"_s || text == "Down"_s)
        canonicalKey = makeString("Arrow"_s, text);

    if (simulateKeyPress(targetFrame, canonicalKey))
        return completion(true, { });

    if (!text.is8Bit()) {
        // FIXME: Consider falling back to simulating text insertion.
        return completion(false, "Only 8-bit strings are supported"_s);
    }

    bool succeeded = true;
    for (auto character : text.span8()) {
        if (!simulateKeyPress(targetFrame, { std::span { &character, 1 } }))
            succeeded = false;
    }

    completion(succeeded, succeeded
        ? makeString('\'', text, "' is not a valid key, but we successfully fell back to typing each character in the string separately"_s)
        : makeString("One or more key events failed (tried to input '"_s, text, "' character by character"_s));
}

static void focusAndInsertText(NodeIdentifier identifier, String&& text, bool replaceAll, CompletionHandler<void(bool, String&&)>&& completion)
{
    RefPtr foundNode = Node::fromIdentifier(identifier);
    if (!foundNode)
        return completion(false, invalidNodeIdentifierDescription(identifier));

    if (is<HTMLSelectElement>(*foundNode))
        return completion(false, "Target is a select element; enter the text of one of its options to choose it"_s);

    if (!canBeEdited(*foundNode))
        return completion(false, "Target is readonly"_s);

    RefPtr<Element> elementToFocus;
    if (RefPtr element = dynamicDowncast<Element>(*foundNode); element && element->isTextField())
        elementToFocus = element;
    else if (RefPtr host = foundNode->shadowHost(); host && host->isTextField()) {
        if (RefPtr formControl = dynamicDowncast<HTMLTextFormControlElement>(host))
            elementToFocus = WTF::move(formControl);
    }

    if (!elementToFocus)
        elementToFocus = foundNode->isRootEditableElement() ? dynamicDowncast<Element>(*foundNode) : foundNode->rootEditableElement();

    if (!elementToFocus)
        return completion(false, makeString(identifier.loggingString(), " cannot be edited (requires text field or contentEditable)"_s));

    Ref document = elementToFocus->document();
    RefPtr frame = document->frame();
    if (!frame)
        return completion(false, nullFrameDescription);

    // First, attempt to dispatch a click over the editable area (and fall back to programmatically setting focus).
    dispatchSimulatedClick(*elementToFocus, { }, [document = document.copyRef(), elementToFocus, frame, replaceAll, text = WTF::move(text), completion = WTF::move(completion)](bool clicked, String&&) mutable {
        if (!clicked || elementToFocus != document->activeElement())
            elementToFocus->focus();

        if (replaceAll) {
            if (elementToFocus->isRootEditableElement())
                document->selection().setSelectedRange(makeRangeSelectingNodeContents(*elementToFocus), Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes, UserTriggered::Yes);
            else
                document->selection().selectAll();
        }

        UserTypingGestureIndicator indicator { *frame };

        protect(document->editor())->pasteAsPlainText(text, false);
        completion(true, makeString("Inserted text into "_s, textDescription(*elementToFocus)));
    });
}

static void dispatchInteraction(Interaction&& interaction, LocalFrame& frame, Vector<String>& stringsToValidate, CompletionHandler<void(bool, String&&)>&& completion)
{
    switch (interaction.action) {
    case Action::Click: {
        if (interaction.duration < 0_s || interaction.duration > maximumClickDuration)
            return completion(false, makeString("Click duration must be between 0 and "_s, maximumClickDuration.seconds(), " seconds"_s));

        // A nonzero duration presses and holds, rather than clicking.
        if (interaction.duration > 0_s) {
            if (auto location = interaction.locationInRootView)
                return dispatchSimulatedClickAndHold(frame, roundedIntPoint(*location), interaction.duration, WTF::move(completion));

            if (auto identifier = interaction.nodeIdentifier)
                return dispatchSimulatedClickAndHold(*identifier, WTF::move(interaction.text), interaction.duration, WTF::move(completion));

            if (RefPtr body = bodyOrDocumentElement(frame); body && !interaction.text.isEmpty())
                return dispatchSimulatedClickAndHold(*body, WTF::move(interaction.text), interaction.duration, WTF::move(completion));

            return completion(false, "Missing nodeIdentifier and/or text"_s);
        }

        if (auto location = interaction.locationInRootView)
            return dispatchSimulatedClick(frame, roundedIntPoint(*location), WTF::move(completion));

        if (auto identifier = interaction.nodeIdentifier) {
            if (auto [handled, failureReason] = chooseClickedOption(*identifier); handled) {
                if (failureReason.isEmpty())
                    return completion(true, interactedWithSelectElementDescription);

                return completion(false, WTF::move(failureReason));
            }

            return dispatchSimulatedClick(*identifier, WTF::move(interaction.text), WTF::move(completion));
        }

        if (RefPtr body = bodyOrDocumentElement(frame); body && !interaction.text.isEmpty())
            return dispatchSimulatedClick(*body, WTF::move(interaction.text), WTF::move(completion));

        return completion(false, "Missing nodeIdentifier and/or text"_s);
    }
    case Action::SelectMenuItem: {
        if (auto identifier = interaction.nodeIdentifier) {
            if (auto [handled, failureReason] = selectOptionMatchingText(*identifier, interaction.text); handled) {
                if (failureReason.isEmpty())
                    return completion(true, interactedWithSelectElementDescription);

                return completion(false, WTF::move(failureReason));
            }

            return dispatchSimulatedClick(*identifier, interaction.text, WTF::move(completion));
        }

        return completion(false, "Missing nodeIdentifier"_s);
    }
    case Action::SelectText: {
        if (auto identifier = interaction.nodeIdentifier) {
            if (auto [handled, failureReason] = selectOptionMatchingText(WTF::move(*identifier), interaction.text); handled) {
                if (failureReason.isEmpty())
                    return completion(true, interactedWithSelectElementDescription);

                return completion(false, WTF::move(failureReason));
            }
        }

        if (interaction.text.isEmpty() && !interaction.nodeIdentifier)
            return completion(false, "Missing nodeIdentifier and/or text"_s);

        return selectText(frame, WTF::move(interaction.nodeIdentifier), WTF::move(interaction.text), interaction.scrollToVisible, WTF::move(completion));
    }
    case Action::TextInput: {
        if (auto identifier = interaction.nodeIdentifier) {
            if (auto [handled, failureReason] = selectOptionMatchingText(*identifier, interaction.text); handled) {
                if (failureReason.isEmpty())
                    return completion(true, interactedWithSelectElementDescription);

                return completion(false, WTF::move(failureReason));
            }

            return focusAndInsertText(*identifier, WTF::move(interaction.text), interaction.replaceAll, WTF::move(completion));
        }

        return completion(false, "Missing nodeIdentifier"_s);
    }
    case Action::KeyPress:
        return simulateKeyPress(frame, WTF::move(interaction.nodeIdentifier), interaction.text, WTF::move(completion));
    case Action::HighlightText: {
        if (interaction.text.isEmpty() && !interaction.nodeIdentifier)
            return completion(false, "Missing nodeIdentifier and/or text"_s);

        return highlightText(frame, WTF::move(interaction.nodeIdentifier), WTF::move(interaction.text), interaction.scrollToVisible, WTF::move(completion));
    }
    case Action::Scroll:
        if (!interaction.text.isEmpty())
            return scrollToReveal(frame, WTF::move(interaction.nodeIdentifier), WTF::move(interaction.text), WTF::move(completion));

        if (interaction.scrollDelta.isZero())
            return scrollToNextPage(frame, WTF::move(interaction.nodeIdentifier), stringsToValidate, WTF::move(completion));

        return scrollBy(frame, WTF::move(interaction.nodeIdentifier), interaction.scrollDelta, stringsToValidate, WTF::move(completion));
    case Action::Hover: {
        if (auto location = interaction.locationInRootView)
            return dispatchSimulatedHover(frame, roundedIntPoint(*location), WTF::move(completion));

        if (auto identifier = interaction.nodeIdentifier)
            return dispatchSimulatedHover(*identifier, WTF::move(interaction.text), WTF::move(completion));

        if (RefPtr body = bodyOrDocumentElement(frame); body && !interaction.text.isEmpty())
            return dispatchSimulatedHover(*body, WTF::move(interaction.text), WTF::move(completion));

        return completion(false, "Missing nodeIdentifier and/or text"_s);
    }
    default:
        ASSERT_NOT_REACHED();
        break;
    }
    completion(false, "Invalid action"_s);
}

static constexpr unsigned maximumNumberOfOptionsToDescribe = 50;

static String descriptionOfOptionsShownInSelect(HTMLSelectElement& select, Vector<String>& stringsToValidate)
{
    Vector<String> optionDescriptions;
    unsigned numberOfOptions = 0;
    for (WeakPtr weakItem : select.listItems()) {
        RefPtr option = dynamicDowncast<HTMLOptionElement>(weakItem);
        if (!option)
            continue;

        auto label = normalizeText(option->label());
        if (label.isEmpty())
            continue;

        if (++numberOfOptions > maximumNumberOfOptionsToDescribe)
            continue;

        optionDescriptions.append(makeString(wrapWithDoubleQuotes(label), option->selected() ? " (selected)"_s : ""_s));
        stringsToValidate.append(WTF::move(label));
    }

    StringBuilder description;
    description.append("Showing the options in "_s, textDescription(select, stringsToValidate), ": "_s, makeStringByJoining(borrow(optionDescriptions)->span(), ", "_s));
    if (numberOfOptions > maximumNumberOfOptionsToDescribe)
        description.append(", and "_s, numberOfOptions - maximumNumberOfOptionsToDescribe, " more"_s);
    description.append(". Click an option's uid, or enter the option's text into the select element, to choose it."_s);
    return description.toString();
}

static bool interactionKeepsSelectOptionsShown(Action action)
{
    return action == Action::Scroll || action == Action::Hover;
}

static RefPtr<HTMLSelectElement> dropdownSelectOpenedByClick(Node* clickedNode)
{
    if (!clickedNode)
        return nullptr;

    RefPtr select = dynamicDowncast<HTMLSelectElement>(*clickedNode);
    if (!select)
        select = dynamicDowncast<HTMLSelectElement>(clickedNode->shadowHost());

    if (!select || select->isDisabledFormControl() || !select->isDropdownBox() || select->usesBaseAppearancePicker())
        return nullptr;

    // The select only gains focus if the page didn't prevent the default handling of the click.
    if (protect(select->document())->activeElement() != select)
        return nullptr;

    return select;
}

void handleInteraction(Interaction&& interaction, LocalFrame& frame, CompletionHandler<void(bool, String&&, Vector<String>&&, FloatRect)>&& completion)
{
    RefPtr page = frame.page();
    if (!page)
        return completion(false, String { nullFrameDescription }, { }, { });

    RefPtr<Node> targetNode;
    if (auto location = interaction.locationInRootView) {
        if (RefPtr view = frame.view()) {
            if (RefPtr document = frame.document())
                targetNode = findNodeAtRootViewLocation(*view, *document, *location);
        }
    } else if (auto identifier = interaction.nodeIdentifier)
        targetNode = Node::fromIdentifier(*identifier);

    if (RefPtr option = dynamicDowncast<HTMLOptionElement>(targetNode)) {
        if (RefPtr select = option->ownerSelectElement())
            targetNode = WTF::move(select);
    }

    auto action = interaction.action;
    if (!interactionKeepsSelectOptionsShown(action))
        page->setSelectElementShowingOptionsForTextExtraction(nullptr);

    auto stringsToValidate = Box<Vector<String>>::create();
    bool wasHandlingTextExtractionInteraction = page->isHandlingTextExtractionInteraction();
    page->setIsHandlingTextExtractionInteraction(true);
    auto interactionScope = makeScopeExit([page, wasHandlingTextExtractionInteraction] {
        page->setIsHandlingTextExtractionInteraction(wasHandlingTextExtractionInteraction);
    });

    dispatchInteraction(WTF::move(interaction), frame, *stringsToValidate, [completion = WTF::move(completion), targetNode = WTF::move(targetNode), stringsToValidate, page, action](bool success, String&& message) mutable {
        if (success && action == Action::Click && message.isEmpty()) {
            if (RefPtr select = dropdownSelectOpenedByClick(targetNode.get())) {
                page->setSelectElementShowingOptionsForTextExtraction(select.get());
                message = descriptionOfOptionsShownInSelect(*select, *stringsToValidate);
            }
        }

        FloatRect bounds;
        if (targetNode)
            bounds = mainFrameViewBounds(*targetNode);
        completion(success, WTF::move(message), WTF::move(*stringsToValidate), bounds);
    });
}

static InteractionDescription descriptionOfChoosingOption(HTMLOptionElement& option, HTMLSelectElement& select, Tense tense)
{
    Vector<String> stringsToValidate;
    StringBuilder description;
    description.append(tense == Tense::Past ? "Chose option"_s : "Choose option"_s);

    if (auto label = normalizeText(option.label()); !label.isEmpty()) {
        description.append(' ', wrapWithDoubleQuotes(label));
        stringsToValidate.append(WTF::move(label));
    }

    if (auto selectDescription = textDescription(select, stringsToValidate); !selectDescription.isEmpty())
        description.append(" in "_s, selectDescription);

    return { description.toString(), WTF::move(stringsToValidate), option.isConnected(), true };
}

InteractionDescription interactionDescription(const Interaction& interaction, LocalFrame& frame, Tense tense)
{
    auto action = interaction.action;
    bool pastTense = tense == Tense::Past;
    bool isSingleKeyPress = action == Action::KeyPress && PlatformKeyboardEvent::syntheticEventFromText(PlatformEvent::Type::KeyUp, interaction.text);

    if (action == Action::Click && !interaction.locationInRootView && interaction.nodeIdentifier) {
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(Node::fromIdentifier(*interaction.nodeIdentifier))) {
            if (RefPtr select = option->ownerSelectElement())
                return descriptionOfChoosingOption(*option, *select, tense);
        }
    }

    StringBuilder description;
    description.append([&] -> String {
        if (isSingleKeyPress)
            return makeString(pastTense ? "Pressed"_s : "Press"_s, " the "_s, interaction.text, " key"_s);

        switch (action) {
        case Action::Click:
            return pastTense ? "Clicked"_s : "Click"_s;
        case Action::SelectText:
            return makeString(pastTense ? "Selected"_s : "Select"_s, " text"_s);
        case Action::SelectMenuItem:
            return makeString(pastTense ? "Selected"_s : "Select"_s, " menu item"_s);
        case Action::TextInput:
        case Action::KeyPress:
            return makeString(pastTense ? "Entered"_s : "Enter"_s, " text"_s);
        case Action::HighlightText:
            return makeString(pastTense ? "Highlighted"_s : "Highlight"_s, " text"_s);
        case Action::Scroll:
            return pastTense ? "Scrolled"_s : "Scroll"_s;
        case Action::Hover:
            return pastTense ? "Hovered"_s : "Hover"_s;
        }
        ASSERT_NOT_REACHED();
        return { };
    }());

    bool usesSearchText = [&] {
        switch (action) {
        case Action::SelectText:
        case Action::Click:
        case Action::HighlightText:
        case Action::Scroll:
        case Action::Hover:
            return true;
        case Action::SelectMenuItem:
        case Action::TextInput:
        case Action::KeyPress:
            return false;
        }
        ASSERT_NOT_REACHED();
        return false;
    }();

    Vector<String> stringsToValidate;
    if (!usesSearchText) {
        if (auto escapedString = normalizeText(interaction.text); !escapedString.isEmpty()) {
            description.append(makeString(" "_s, wrapWithDoubleQuotes(String { escapedString })));
            stringsToValidate.append(WTF::move(escapedString));
        }
    }

    if (action == Action::Scroll && interaction.text.isEmpty()) {
        if (interaction.scrollDelta.isZero())
            description.append(" to next page"_s);
        else {
            auto delta = roundedIntSize(interaction.scrollDelta);
            description.append(makeString(" by ("_s, delta.width(), ", "_s, delta.height(), ')'));
        }
    }

    bool didAppendElementString = false;
    auto appendElementString = [&]<typename... T>(T&&... args) {
        auto elementString = textDescription(std::forward<T>(args)...);
        if (elementString.isEmpty())
            return;

        auto elementPrefix = [&interaction] -> String {
            switch (interaction.action) {
            case Action::Click:
                return " on "_s;
            case Action::SelectText:
                return " inside "_s;
            case Action::SelectMenuItem:
            case Action::KeyPress:
            case Action::HighlightText:
                return " in "_s;
            case Action::Scroll:
                return interaction.text.isEmpty() ? " in "_s : " to reveal "_s;
            case Action::TextInput:
                return " into "_s;
            case Action::Hover:
                return " over "_s;
            }
            ASSERT_NOT_REACHED();
            return { };
        }();

        description.append(makeString(WTF::move(elementPrefix), WTF::move(elementString)));
        didAppendElementString = true;
    };

    if (auto location = interaction.locationInRootView) {
        auto roundedLocation = roundedIntPoint(*location);
        description.append(" at coordinates ("_s, roundedLocation.x(), ", "_s, roundedLocation.y(), ')');
        appendElementString(frame, *location, stringsToValidate);
    } else if (usesSearchText)
        appendElementString(frame, interaction.nodeIdentifier, interaction.text, interaction.action, stringsToValidate);
    else
        appendElementString(interaction.nodeIdentifier, stringsToValidate);

    if (action == Action::Click && interaction.duration > 0_s)
        description.append(makeString(pastTense ? " and held for "_s : " and hold for "_s, interaction.duration.seconds(), " seconds"_s));

    bool appendedReplaceTextDescription = false;
    if ((action == Action::KeyPress || action == Action::TextInput) && interaction.replaceAll) {
        appendedReplaceTextDescription = true;
        description.append(", replacing any existing content"_s);
    }

    if ((action == Action::SelectText || action == Action::HighlightText) && interaction.scrollToVisible)
        description.append(makeString(appendedReplaceTextDescription ? " and"_s : ","_s, " scrolling the targeted range into view"_s));

    bool didFindTargetNode = true;
    if (interaction.nodeIdentifier) {
        RefPtr node = Node::fromIdentifier(*interaction.nodeIdentifier);
        didFindTargetNode = node && node->isConnected();
    }

    bool targetsSpecificElement = interaction.locationInRootView || interaction.nodeIdentifier || interaction.targetNodeHandleIdentifier || (usesSearchText && !interaction.text.isEmpty());

    return { description.toString(), WTF::move(stringsToValidate), didFindTargetNode, didAppendElementString || !targetsSpecificElement };
}

std::optional<FrameIdentifier> contentFrameIdentifierForNode(NodeIdentifier identifier)
{
    RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(Node::fromIdentifier(identifier));
    if (!frameOwner)
        return { };

    RefPtr contentFrame = frameOwner->contentFrame();
    if (!contentFrame)
        return { };

    return contentFrame->frameID();
}

RefPtr<Element> elementForExtractedText(const LocalFrame& frame, ExtractedText&& extractedText)
{
    auto nodeIdentifier = extractedText.nodeIdentifier;
    auto range = rangeForExtractedText(frame, WTF::move(extractedText));
    RefPtr node = range.transform([](auto& range) -> RefPtr<Node> {
        return commonInclusiveAncestor<ComposedTree>(range);
    }).value_or(nodeIdentifier ? Node::fromIdentifier(WTF::move(*nodeIdentifier)) : nullptr);
    if (!node)
        return { };

    RefPtr element = dynamicDowncast<Element>(node);
    return element ? element : RefPtr { node->parentElementInComposedTree() };
}

static RefPtr<Element> findLargeElementAboveNode(Node& node)
{
    RefPtr container = findLargeContainerAboveNode(node, minimumSizeForLargeContainer);
    if (!container)
        return { };

    if (RefPtr containerElement = dynamicDowncast<Element>(container))
        return containerElement;

    if (RefPtr containerElement = container->parentElementInComposedTree())
        return containerElement;

    return { };
}

RefPtr<Element> containerElementForExtractedText(const LocalFrame& frame, ExtractedText&& extractedText)
{
    RefPtr element = elementForExtractedText(frame, WTF::move(extractedText));
    if (!element)
        return { };

    if (RefPtr largeElement = findLargeElementAboveNode(*element))
        return largeElement;

    return element;
}

RefPtr<Element> containerElementForSearchTexts(const LocalFrame& frame, Vector<String>&& searchTextsMoveIn, std::optional<NodeIdentifier>&& targetNodeIdentifier)
{
    const auto searchTexts = WTF::move(searchTextsMoveIn);
    RefPtr body = bodyOrDocumentElement(frame);
    if (!body)
        return { };

    RefPtr target = resolveNodeWithBodyOrDocumentElementAsFallback(frame, targetNodeIdentifier);
    if (!target)
        return { };

    std::optional<SimpleRange> encompassingMatchRange;
    auto targetSearchRange = makeSimpleRange(makeBoundaryPointBeforeNodeContents(*target), makeBoundaryPointAfterNodeContents(*body));
    auto bodySearchRange = makeRangeSelectingNodeContents(*body);
    bool canFallBackToFullSearch = target != body;
    for (auto& text : searchTexts) {
        auto matchRange = searchForText(targetSearchRange, text);
        if (!matchRange && canFallBackToFullSearch)
            matchRange = searchForText(bodySearchRange, text);

        if (!matchRange)
            continue;

        if (!encompassingMatchRange) {
            encompassingMatchRange = WTF::move(matchRange);
            continue;
        }

        encompassingMatchRange = unionRange(*encompassingMatchRange, *matchRange);
    }

    if (encompassingMatchRange) {
        if (RefPtr commonAncestor = commonInclusiveAncestor<ComposedTree>(*encompassingMatchRange)) {
            if (RefPtr largeElement = findLargeElementAboveNode(*commonAncestor))
                return largeElement;
        }
    }

    if (RefPtr largeElement = findLargeElementAboveNode(*target))
        return largeElement;

    if (RefPtr targetElement = dynamicDowncast<Element>(*target))
        return targetElement;

    if (RefPtr parentElement = target->parentElementInComposedTree())
        return parentElement;

    return { };
}

std::optional<SimpleRange> rangeForExtractedText(const LocalFrame& frame, ExtractedText&& extractedText)
{
    auto [text, nodeIdentifier] = extractedText;

    RefPtr node = resolveNodeWithBodyOrDocumentElementAsFallback(frame, nodeIdentifier);
    if (!node)
        return { };

    if (text.isEmpty())
        return { makeRangeSelectingNodeContents(*node) };

    return searchForText(*node, text);
}

Vector<FilterRule> extractRules(Vector<FilterRuleData>&& data)
{
    return WTF::map(WTF::move(data), [](auto&& data) -> FilterRule {
        auto&& [name, urlPattern, scriptSource] = WTF::move(data);
        if (urlPattern.isEmpty())
            return { WTF::move(name), { FilterRulePattern::Global }, WTF::move(scriptSource) };

        auto regex = Yarr::RegularExpression { urlPattern, { Yarr::Flags::IgnoreCase } };
        if (!regex.isValid())
            return { WTF::move(name), { FilterRulePattern::Global }, WTF::move(scriptSource) };

        return { WTF::move(name), { WTF::move(regex) }, WTF::move(scriptSource) };
    });
}

} // namespace WebCore::TextExtraction
