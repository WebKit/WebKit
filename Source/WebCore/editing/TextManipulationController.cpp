/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "TextManipulationController.h"

#include "AXObjectCacheInlines.h"
#include "AccessibilityObject.h"
#include "CharacterData.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "DocumentView.h"
#include "EditingInlines.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementRareData.h"
#include "FontCascadeInlines.h"
#include "FrameDestructionObserverInlines.h"
#include "HTMLBRElement.h"
#include "HTMLElement.h"
#include "HTMLHeadingElement.h"
#include "HTMLInputElement.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "InputTypeNames.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "NodeRenderStyle.h"
#include "NodeTraversal.h"
#include "PseudoElement.h"
#include "RenderBox.h"
#include "ScriptDisallowedScope.h"
#include "ShadowRoot.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TaskSource.h"
#include "Text.h"
#include "TextIterator.h"
#include "TextManipulationItem.h"
#include "UnicodeHelpers.h"
#include "VisibleUnits.h"
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextManipulationController);

inline bool TextManipulationControllerExclusionRule::match(const Element& element) const
{
    return WTF::switchOn(rule, [&element] (ElementRule rule) {
        return rule.localName == element.localName();
    }, [&element] (AttributeRule rule) {
        return equalIgnoringASCIICase(element.getAttribute(rule.name), rule.value);
    }, [&element] (ClassRule rule) {
        return element.hasClassName(rule.className);
    });
}

class ExclusionRuleMatcher {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    using ExclusionRule = TextManipulationController::ExclusionRule;
    using Type = TextManipulationController::ExclusionRule::Type;

    ExclusionRuleMatcher(const Vector<ExclusionRule>& rules)
        : m_rules(rules)
    { }

    bool isExcluded(Node* node)
    {
        if (!node)
            return false;

        auto* startingElement = dynamicDowncast<Element>(*node);
        if (!startingElement)
            startingElement = node->parentElement();

        if (!startingElement)
            return false;

        Type type = Type::Include;
        Element* matchingElement = nullptr;
        for (auto& element : lineageOfType<Element>(*startingElement)) {
            if (auto typeOrNullopt = typeForElement(element)) {
                type = *typeOrNullopt;
                matchingElement = &element;
                break;
            }
        }

        for (auto& element : lineageOfType<Element>(*startingElement)) {
            m_cache.set(&element, type);
            if (&element == matchingElement)
                break;
        }

        return type == Type::Exclude;
    }

    std::optional<Type> typeForElement(Element& element)
    {
        if (auto type = m_cache.getOptional(&element))
            return *type;

        for (auto& rule : borrow(m_rules)) {
            if (rule.match(element))
                return rule.type;
        }

        return std::nullopt;
    }

private:
    const Vector<ExclusionRule>& m_rules;
    GCRootedHashMap<Element*, ExclusionRule::Type> m_cache;
};

TextManipulationController::TextManipulationController(Document& document)
    : m_document(document)
{
}

void TextManipulationController::startObservingParagraphs(ManipulationItemCallback&& callback, Vector<ExclusionRule>&& exclusionRules)
{
    auto* document = m_document.get();
    if (!document)
        return;

    m_callback = WTF::move(callback);
    m_exclusionRules = WTF::move(exclusionRules);

    observeParagraphs(firstPositionInNode(*document), lastPositionInNode(*document));
    flushPendingItemsForCallback();
}

NODELETE static bool isInPrivateUseArea(char16_t character)
{
    return 0xE000 <= character && character <= 0xF8FF;
}

NODELETE static bool isTokenDelimiter(char16_t character)
{
    return isHTMLLineBreak(character) || isInPrivateUseArea(character);
}

NODELETE static bool isNotSpace(char16_t character)
{
    if (character == noBreakSpace)
        return false;

    return !isASCIIWhitespace(character);
}

class ParagraphContentIterator {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    ParagraphContentIterator(const Position& start, const Position& end)
        : m_iterator(*makeSimpleRange(start, end), TextIteratorBehavior::IgnoresStyleVisibility)
        , m_node(start.firstNode())
        , m_pastEndNode(end.firstNode())
    {
        if (shouldAdvanceIteratorPastCurrentNode())
            advanceIteratorNodeAndUpdateText();
    }

    void advance()
    {
        m_text = std::nullopt;
        advanceNode();

        if (shouldAdvanceIteratorPastCurrentNode())
            advanceIteratorNodeAndUpdateText();
    }

    struct CurrentContent {
        WTF_FORBID_HEAP_ALLOCATION;
    public:
        Node* node { nullptr };
        Vector<String> text;
        bool isTextContent { false };
        bool isReplacedContent { false };
    };

    CurrentContent currentContent()
    {
        CurrentContent content = { m_node, m_text ? m_text.value() : Vector<String> { }, !!m_text };
        if (content.node) {
            if (auto* renderer = content.node->renderer()) {
                if (renderer->isRenderReplaced()) {
                    content.isTextContent = false;
                    content.isReplacedContent = true;
                }
            }
        }
        return content;
    }

    NODELETE bool atEnd() const { return !m_text && m_node == m_pastEndNode; }

private:
    bool shouldAdvanceIteratorPastCurrentNode() const
    {
        if (m_iterator.atEnd())
            return false;

        auto* iteratorNode = m_iterator.node();
        return !iteratorNode || iteratorNode == m_node;
    }

    void advanceNode()
    {
        if (m_node == m_pastEndNode)
            return;

        m_node = NodeTraversal::next(*m_node);
        if (!m_node)
            m_node = m_pastEndNode;
    }

    void appendToText(Vector<String>& text, StringBuilder& stringBuilder)
    {
        if (!stringBuilder.isEmpty()) {
            text.append(stringBuilder.toString());
            stringBuilder.clear();
        }
    }

    void advanceIteratorNodeAndUpdateText()
    {
        ASSERT(shouldAdvanceIteratorPastCurrentNode());

        StringBuilder stringBuilder;
        Vector<String> text;
        while (shouldAdvanceIteratorPastCurrentNode()) {
            auto iteratorText = m_iterator.text();
            if (m_iterator.range().collapsed()) {
                if (iteratorText == "\n"_s) {
                    appendToText(text, stringBuilder);
                    text.append({ });
                }
            } else
                stringBuilder.append(iteratorText);

            m_iterator.advance();
        }
        appendToText(text, stringBuilder);
        m_text = text;
    }

    TextIterator m_iterator;
    Node* m_node { nullptr };
    Node* const m_pastEndNode { nullptr };
    std::optional<Vector<String>> m_text;
};

NODELETE static bool shouldExtractValueForTextManipulation(const HTMLInputElement& input)
{
    // FIXME: Consider using `type()` instead of checking the attribute, so that plain text fields
    // with and without an explicit `type="text"` behave consistently.
    if (input.isSearchField() || equalIgnoringASCIICase(input.attributeWithoutSynchronization(HTMLNames::typeAttr), InputTypeNames::text()))
        return !input.lastChangeWasUserEdit();

    return input.isTextButton();
}

NODELETE static bool isAttributeForTextManipulation(const QualifiedName& nameToCheck)
{
    using namespace HTMLNames;
    static const std::array attributeNames {
        &titleAttr.get(),
        &altAttr.get(),
        &placeholderAttr.get(),
        &aria_labelAttr.get(),
        &aria_placeholderAttr.get(),
        &aria_roledescriptionAttr.get(),
        &aria_valuetextAttr.get(),
    };
    for (auto& entry : attributeNames) {
        if (*entry == nameToCheck)
            return true;
    }
    return false;
}

NODELETE static bool canPerformTextManipulationByReplacingEntireTextContent(const Element& element)
{
    return element.hasTagName(HTMLNames::titleTag) || element.hasTagName(HTMLNames::optionTag);
}

static std::optional<TextManipulationTokenInfo> tokenInfo(Node* node)
{
    if (!node)
        return std::nullopt;

    TextManipulationTokenInfo result;
    result.documentURL = node->document().url();
    auto* element = dynamicDowncast<Element>(*node);
    if (!element)
        element = node->parentElement();
    if (element) {
        result.tagName = element->tagName();
        if (element->hasAttributeWithoutSynchronization(HTMLNames::roleAttr))
            result.roleAttribute = element->attributeWithoutSynchronization(HTMLNames::roleAttr);
        if (RefPtr frame = node->document().frame(); frame && frame->view() && element->renderer()) {
            // FIXME: This doesn't account for overflow clip.
            auto elementRect = protect(element->renderer())->absoluteAnchorRect();
            auto visibleContentRect = protect(frame->view())->visibleContentRect();
            result.isVisible = visibleContentRect.intersects(enclosingIntRect(elementRect));
        }
    }
    return result;
}

static bool isEnclosingItemBoundaryElement(const Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return false;

    auto role = [](const Element& element) -> AccessibilityRole {
        return AccessibilityObject::ariaRoleToWebCoreRole(element.attributeWithoutSynchronization(HTMLNames::roleAttr));
    };

    if (element.hasTagName(HTMLNames::buttonTag) || role(element) == AccessibilityRole::Button)
        return true;

    auto displayType = renderer->style().display();
    bool isListItem = element.hasTagName(HTMLNames::liTag);
    if (isListItem || element.hasTagName(HTMLNames::aTag)) {
        if (displayType == Style::DisplayType::BlockFlow || displayType == Style::DisplayType::InlineFlowRoot)
            return true;

        auto floating = renderer->style().floating();
        if (isListItem && (floating == Float::Left || floating == Float::Right))
            return true;

        for (auto* parent = element.parentElement(); parent; parent = parent->parentElement()) {
            if (parent->hasTagName(HTMLNames::navTag) || role(*parent) == AccessibilityRole::LandmarkNavigation)
                return true;
        }

        // Treat a or li with text-wrap-mode: nowrap as its own paragraph so that wrapping whitespace between them will be preserved.
        if (renderer->style().textWrapMode() == TextWrapMode::NoWrap)
            return true;
    }

    if (displayType == Style::DisplayType::TableCell)
        return true;

    if (element.hasTagName(HTMLNames::spanTag) && displayType == Style::DisplayType::InlineFlowRoot)
        return true;

    if (displayType == Style::DisplayType::BlockFlow && is<HTMLHeadingElement>(element))
        return true;

    return false;
}

NODELETE static bool shouldIgnoreNodeInTextField(const Node& node)
{
    auto* input = dynamicDowncast<HTMLInputElement>(node.shadowHost());
    if (!input)
        return false;

    return input->lastChangeWasUserEdit() || input->autofilled();
}

TextManipulationController::ManipulationUnit TextManipulationController::createUnit(const Vector<String>& text, Node& textNode)
{
    ManipulationUnit unit = { &textNode, { } };
    for (auto& textEntry : borrow(text)) {
        if (!textEntry.isNull())
            parse(unit, textEntry, textNode);
        else {
            if (unit.tokens.isEmpty())
                unit.firstTokenContainsDelimiter = true;
            unit.lastTokenContainsDelimiter = true;
        }
    }
    return unit;
}

bool TextManipulationController::shouldExcludeNodeBasedOnStyle(const Node& node)
{
    CheckedPtr style = node.renderStyle();
    if (!style)
        return false;

    Ref font = style->fontCascade().primaryFont();
    auto familyName = font->platformData().familyName();
    if (familyName.isEmpty())
        return false;

    if (auto cachedResult = m_cachedFontFamilyExclusionResults.getOptional(familyName))
        return *cachedResult;

    // FIXME: We should reconsider whether a node should be excluded if the primary font
    // used to render the node changes, since this "icon font" heuristic may return a
    // different result.
    bool result = font->isProbablyOnlyUsedToRenderIcons();
    m_cachedFontFamilyExclusionResults.set(familyName, result);
    return result;
}

void TextManipulationController::parse(ManipulationUnit& unit, const String& text, Node& textNode)
{
    ExclusionRuleMatcher exclusionRuleMatcher(m_exclusionRules);
    bool isNodeExcluded = exclusionRuleMatcher.isExcluded(&textNode) || shouldExcludeNodeBasedOnStyle(textNode);
    size_t positionOfLastNonHTMLSpace = notFound;
    size_t startPositionOfCurrentToken = 0;
    size_t index = 0;
    for (; index < text.length(); ++index) {
        auto character = text[index];
        if (isTokenDelimiter(character)) {
            if (positionOfLastNonHTMLSpace != notFound && startPositionOfCurrentToken <= positionOfLastNonHTMLSpace) {
                auto stringForToken = text.substring(startPositionOfCurrentToken, positionOfLastNonHTMLSpace + 1 - startPositionOfCurrentToken);
                unit.tokens.append(TextManipulationToken { TextManipulationTokenIdentifier::generate(), stringForToken, tokenInfo(&textNode), isNodeExcluded });
                startPositionOfCurrentToken = positionOfLastNonHTMLSpace + 1;
            }

            while (index < text.length() && (isASCIIWhitespace(text[index]) || isInPrivateUseArea(text[index])))
                ++index;

            --index;

            auto stringForToken = text.substring(startPositionOfCurrentToken, index + 1 - startPositionOfCurrentToken);
            if (unit.tokens.isEmpty() && !unit.firstTokenContainsDelimiter)
                unit.firstTokenContainsDelimiter = true;
            unit.tokens.append(TextManipulationToken { TextManipulationTokenIdentifier::generate(), stringForToken, tokenInfo(&textNode), true });
            startPositionOfCurrentToken = index + 1;
            unit.lastTokenContainsDelimiter = true;
        } else if (isNotSpace(character)) {
            if (!isNodeExcluded)
                unit.areAllTokensExcluded = false;
            positionOfLastNonHTMLSpace = index;
        }
    }

    if (startPositionOfCurrentToken < text.length()) {
        auto stringForToken = text.substring(startPositionOfCurrentToken, index + 1 - startPositionOfCurrentToken);
        unit.tokens.append(TextManipulationToken { TextManipulationTokenIdentifier::generate(), stringForToken, tokenInfo(&textNode), isNodeExcluded });
        unit.lastTokenContainsDelimiter = false;
    }
}

void TextManipulationController::addItemIfPossible(GCRootedVector<ManipulationUnit>&& units)
{
    if (units.isEmpty())
        return;

    size_t index = 0;
    size_t end = units.size();
    while (index < units.size() && units[index].areAllTokensExcluded)
        ++index;

    while (end > 0 && units[end - 1].areAllTokensExcluded)
        --end;

    if (index == end)
        return;

    ASSERT(end);
    auto startPosition = firstPositionInOrBeforeNode(units[index].node);
    auto endPosition = positionAfterNode(*units[end - 1].node);
    Vector<TextManipulationToken> tokens;
    for (; index < end; ++index)
        tokens.appendVector(WTF::move(units[index].tokens));

    std::optional<ViewportProximityInfo> proximityInfo;
    std::optional<FloatRect> mainFrameBoundingRect;
    if (auto range = makeSimpleRange(startPosition, endPosition)) {
        auto bounds = absoluteTextBounds(*range);
        proximityInfo = viewportProximityInfoForRange(*range, bounds);
        mainFrameBoundingRect = boundingRectInMainFrameDocument(range->startContainer().document(), bounds.unclipped);
    }

    addItem(ManipulationItemData { startPosition, endPosition, nullptr, nullQName(), WTF::move(tokens), proximityInfo, mainFrameBoundingRect });
}

void TextManipulationController::observeParagraphs(const Position& start, const Position& end)
{
    if (start.isNull() || end.isNull() || start.isOrphan() || end.isOrphan())
        return;

    auto* document = start.document();
    ASSERT(document);
    // TextIterator's constructor may have updated the layout and executed arbitrary scripts.
    if (document != start.document() || document != end.document())
        return;

    GCRootedVector<ManipulationUnit> unitsInCurrentParagraph;
    GCRootedVector<Element*> enclosingItemBoundaryElements;
    ParagraphContentIterator iterator { start, end };
    for (; !iterator.atEnd(); iterator.advance()) {
        auto content = iterator.currentContent();
        auto* contentNode = content.node;
        ASSERT(contentNode);

        if (auto* shadowRoot = contentNode->shadowRoot(); shadowRoot && shadowRoot->mode() != ShadowRootMode::UserAgent)
            observeParagraphs(firstPositionInNode(*shadowRoot), lastPositionInNode(*shadowRoot));

        while (!enclosingItemBoundaryElements.isEmpty() && !enclosingItemBoundaryElements.last()->contains(contentNode)) {
            addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));
            enclosingItemBoundaryElements.removeLast();
        }

        if (m_manipulatedNodes.contains(*contentNode)) {
            addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));
            continue;
        }

        if (auto* currentElement = dynamicDowncast<Element>(*contentNode)) {
            auto elementBoundingRect = [&] -> std::optional<FloatRect> {
                CheckedPtr renderer = currentElement->renderer();
                if (!renderer)
                    return std::nullopt;
                return boundingRectInMainFrameDocument(currentElement->document(), renderer->absoluteBoundingBoxRect());
            };

            if (!content.isTextContent && canPerformTextManipulationByReplacingEntireTextContent(*currentElement))
                addItem(ManipulationItemData { Position(), Position(), *currentElement, nullQName(), { TextManipulationToken { TextManipulationTokenIdentifier::generate(), currentElement->textContent(), tokenInfo(currentElement) } }, std::nullopt, elementBoundingRect() });

            if (currentElement->hasAttributes()) {
                for (auto& attribute : currentElement->attributes()) {
                    if (isAttributeForTextManipulation(attribute.name()))
                        addItem(ManipulationItemData { Position(), Position(), *currentElement, attribute.name(), { TextManipulationToken { TextManipulationTokenIdentifier::generate(), attribute.value(), tokenInfo(currentElement) } }, std::nullopt, elementBoundingRect() });
                }
            }

            if (auto* input = dynamicDowncast<HTMLInputElement>(*currentElement)) {
                if (shouldExtractValueForTextManipulation(*input))
                    addItem(ManipulationItemData { { }, { }, *currentElement, HTMLNames::valueAttr, { TextManipulationToken { TextManipulationTokenIdentifier::generate(), input->value(), tokenInfo(currentElement) } }, std::nullopt, elementBoundingRect() });
            }

            if (isEnclosingItemBoundaryElement(*currentElement)) {
                addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));
                enclosingItemBoundaryElements.append(currentElement);
            }
        }

        if (content.isReplacedContent) {
            if (!unitsInCurrentParagraph.isEmpty())
                unitsInCurrentParagraph.append(ManipulationUnit { contentNode, { TextManipulationToken { TextManipulationTokenIdentifier::generate(), "[]"_s, tokenInfo(content.node), true } } });
            continue;
        }

        if (!content.isTextContent)
            continue;

        auto currentUnit = createUnit(content.text, *contentNode);
        if (currentUnit.firstTokenContainsDelimiter)
            addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));

        if (unitsInCurrentParagraph.isEmpty() && currentUnit.areAllTokensExcluded)
            continue;

        bool currentUnitEndsWithDelimiter = currentUnit.lastTokenContainsDelimiter;
        unitsInCurrentParagraph.append(WTF::move(currentUnit));

        if (currentUnitEndsWithDelimiter)
            addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));
    }

    addItemIfPossible(std::exchange(unitsInCurrentParagraph, { }));
}

void TextManipulationController::didUpdateContentForNode(Node& node)
{
    if (!m_manipulatedNodes.contains(node))
        return;

    scheduleObservationUpdate();

    m_manipulatedNodesWithNewContent.add(node);
}

void TextManipulationController::didAddOrCreateRendererForNode(Node& node)
{
    if (m_manipulatedNodes.contains(node))
        return;

    scheduleObservationUpdate();

    if (auto* pseudoElement = dynamicDowncast<PseudoElement>(node)) {
        if (auto* host = pseudoElement->hostElement())
            m_addedOrNewlyRenderedNodes.add(*host);
    } else
        m_addedOrNewlyRenderedNodes.add(node);
}

void TextManipulationController::scheduleObservationUpdate()
{
    if (m_didScheduleObservationUpdate)
        return;

    if (!m_document)
        return;

    m_didScheduleObservationUpdate = true;

    m_document.get()->queueTask(TaskSource::InternalAsyncTask, [weakThis = WeakPtr { *this }] {
        CheckedPtr controller = weakThis.get();
        if (!controller)
            return;

        controller->m_didScheduleObservationUpdate = false;

        GCRootedHashSet<Node*> nodesToObserve;
        for (auto& weakText : controller->m_manipulatedNodesWithNewContent) {
            auto* text = weakText.get();
            if (!text)
                continue;
            if (!controller->m_manipulatedNodes.contains(*text))
                continue;
            if (shouldIgnoreNodeInTextField(*text))
                continue;
            controller->m_manipulatedNodes.remove(*text);
            nodesToObserve.add(text);
        }
        controller->m_manipulatedNodesWithNewContent.clear();

        for (auto& weakNode : controller->m_addedOrNewlyRenderedNodes) {
            auto* node = weakNode.get();
            if (!node)
                continue;
            if (shouldIgnoreNodeInTextField(*node))
                continue;
            nodesToObserve.add(node);
        }
        controller->m_addedOrNewlyRenderedNodes.clear();

        if (nodesToObserve.isEmpty())
            return;

        Node* commonAncestor = nullptr;
        for (auto* node : nodesToObserve) {
            if (!node->isConnected())
                continue;

            if (auto* host = dynamicDowncast<HTMLInputElement>(node->shadowHost()); host && host->lastChangeWasUserEdit())
                continue;

            if (!commonAncestor)
                commonAncestor = is<ContainerNode>(*node) ? node : node->parentNode();
            else if (!node->isDescendantOf(commonAncestor))
                commonAncestor = commonInclusiveAncestor<ComposedTree>(*commonAncestor, *node);
        }

        Position start;
        if (auto* element = dynamicDowncast<Element>(commonAncestor)) {
            // Ensure to include the element in the range.
            if (canPerformTextManipulationByReplacingEntireTextContent(*element))
                start = positionBeforeNode(*element);
        }
        if (start.isNull())
            start = firstPositionInOrBeforeNode(commonAncestor);

        auto end = lastPositionInOrAfterNode(commonAncestor);
        controller->observeParagraphs(start, end);

        if (controller->m_items.isEmpty() && commonAncestor) {
            controller->m_manipulatedNodes.add(*commonAncestor);
            return;
        }

        controller->flushPendingItemsForCallback();
    });
}

void TextManipulationController::addItem(ManipulationItemData&& itemData)
{
    const unsigned itemCallbackBatchingSize = 128;

    auto* document = m_document.get();
    ASSERT(document);
    if (!document)
        return;
    ASSERT(!itemData.tokens.isEmpty());
    auto newID = TextManipulationItemIdentifier::generate();
    m_pendingItemsForCallback.append(TextManipulationItem {
        document->frame()->frameID(),
        !document->frame()->isMainFrame(),
        !protect(document->topOrigin())->isSameSiteAs(protect(document->securityOrigin())),
        newID,
        itemData.tokens.map([](auto& token) { return token; }),
        itemData.viewportProximityInfo,
        itemData.mainFrameBoundingRect
    });
    m_items.add(newID, WTF::move(itemData));

    if (m_pendingItemsForCallback.size() >= itemCallbackBatchingSize)
        flushPendingItemsForCallback();
}

void TextManipulationController::flushPendingItemsForCallback()
{
    if (m_pendingItemsForCallback.isEmpty())
        return;

    auto* documentPtr = m_document.get();
    if (!documentPtr)
        return;
    auto& document = *documentPtr;
    m_callback(document, m_pendingItemsForCallback);
    m_pendingItemsForCallback.clear();
}

TextManipulationController::ManipulationResult TextManipulationController::completeManipulation(const Vector<TextManipulationItem>& completionItems)
{
    Vector<ManipulationFailure> failures;
    Vector<uint64_t> succeededIndexes;
    GCRootedHashSet<Node*> containersWithoutVisualOverflowBeforeReplacement;
    Borrow borrowedCompletionItems = completionItems;
    for (unsigned i = 0; i < completionItems.size(); ++i) {
        auto& itemToComplete = borrowedCompletionItems[i];
        auto frameID = itemToComplete.frameID;
        if (!frameID)
            continue;
        auto itemID = itemToComplete.identifier;
        auto* document = m_document.get();
        if (!document || !document->frame() || (frameID != document->frame()->frameID())) {
            failures.append(ManipulationFailure { *frameID, itemID, i, ManipulationFailure::Type::NotAvailable });
            continue;
        }

        if (!itemID) {
            failures.append(ManipulationFailure { *frameID, itemID, i, ManipulationFailure::Type::InvalidItem });
            continue;
        }

        auto itemData = m_items.takeOptional(*itemID);
        if (!itemData) {
            failures.append(ManipulationFailure { *frameID, itemID, i, ManipulationFailure::Type::InvalidItem });
            continue;
        }

        if (auto failureOrNullopt = replace(*itemData, itemToComplete.tokens, containersWithoutVisualOverflowBeforeReplacement)) {
            failures.append(ManipulationFailure { *frameID, itemID, i, *failureOrNullopt });
            continue;
        }

        succeededIndexes.append(i);
    }

    if (!containersWithoutVisualOverflowBeforeReplacement.isEmpty()) {
        if (auto* document = m_document.get())
            document->updateLayoutIgnorePendingStylesheets();

        for (auto* container : containersWithoutVisualOverflowBeforeReplacement) {
            auto* element = dynamicDowncast<StyledElement>(*container);
            if (!element)
                continue;

            CheckedPtr box = element->renderBox();
            if (!box || !box->hasVisualOverflow())
                continue;

            CheckedRef style = box->style();
            if (style->width().isFixed() && style->height().isFixed() && !style->hasOutOfFlowPosition() && style->clip().isAuto()) {
                element->setInlineStyleProperty(CSSPropertyID::OverflowX, CSSValueID::Hidden);
                element->setInlineStyleProperty(CSSPropertyID::OverflowY, CSSValueID::Auto);
            }
        }
    }

    return { WTF::move(failures), WTF::move(succeededIndexes) };
}

struct TokenExchangeData {
    WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW;
public:
    Node* node { nullptr };
    String originalContent;
    bool isExcluded { false };
    bool isConsumed { false };
};

GCRootedVector<Node*> TextManipulationController::getPath(Node* ancestor, Node* node)
{
    GCRootedVector<Node*> path;
    auto* containerNode = dynamicDowncast<ContainerNode>(*node);
    if (!containerNode)
        containerNode = node->parentNode();
    for (; containerNode && containerNode != ancestor; containerNode = containerNode->parentNode())
        path.append(containerNode);
    path.reverse();
    return path;
}

void TextManipulationController::updateInsertions(GCRootedVector<NodeEntry>& lastTopDownPath, const GCRootedVector<Node*>& currentTopDownPath, Node* currentNode, GCRootedHashSet<Node*>& insertedNodes, GCRootedVector<NodeInsertion>& insertions)
{
    size_t i = 0;
    while (i < lastTopDownPath.size() && i < currentTopDownPath.size() && lastTopDownPath[i].first == currentTopDownPath[i])
        ++i;

    if (i != lastTopDownPath.size() || i != currentTopDownPath.size()) {
        if (i < lastTopDownPath.size())
            lastTopDownPath.shrink(i);

        for (;i < currentTopDownPath.size(); ++i) {
            auto* node = currentTopDownPath[i];
            if (!insertedNodes.add(node).isNewEntry) {
                auto* clonedNode = &node->cloneNode(CloneSubtree::No);
                if (auto* data = node->eventTargetData())
                    data->eventListenerMap.copyEventListenersNotCreatedFromMarkupToTarget(clonedNode);
                node = clonedNode;
            }
            insertions.append(NodeInsertion { lastTopDownPath.size() ? lastTopDownPath.last().second : nullptr, node });
            lastTopDownPath.append(NodeEntry { currentTopDownPath[i], node });
        }
    }

    if (currentNode)
        insertions.append(NodeInsertion { lastTopDownPath.size() ? lastTopDownPath.last().second : nullptr, currentNode });
}

static void updateEnclosingBlockDirectionAfterReplacement(Node& replacedContentContainer, StringView replacementText)
{
    auto newDirection = baseTextDirection(replacementText);
    if (!newDirection)
        return;

    auto* block = enclosingBlock(&replacedContentContainer);
    if (!block)
        return;

    if (equalLettersIgnoringASCIICase(block->attributeWithoutSynchronization(HTMLNames::dirAttr), "auto"_s))
        return;

    CheckedPtr renderer = block->renderer();
    if (!renderer || renderer->writingMode().bidiDirection() == *newDirection)
        return;

    block->setAttribute(HTMLNames::dirAttr, *newDirection == TextDirection::RTL ? rtlAtom() : ltrAtom());
}

auto TextManipulationController::replace(const ManipulationItemData& item, const Vector<TextManipulationToken>& replacementTokens, GCRootedHashSet<Node*>& containersWithoutVisualOverflowBeforeReplacement) -> std::optional<ManipulationFailure::Type>
{
    if (item.start.isOrphan() || item.end.isOrphan())
        return ManipulationFailure::Type::ContentChanged;

    if (item.start.isNull() || item.end.isNull()) {
        RELEASE_ASSERT(item.tokens.size() == 1);
        auto* element = item.element.get();
        if (!element)
            return ManipulationFailure::Type::ContentChanged;
        if (replacementTokens.size() > 1 && !canPerformTextManipulationByReplacingEntireTextContent(*element) && item.attributeName == nullQName())
            return ManipulationFailure::Type::InvalidToken;
        auto expectedTokenIdentifier = item.tokens[0].identifier;
        StringBuilder newValue;
        for (size_t i = 0; i < replacementTokens.size(); ++i) {
            if (replacementTokens[i].identifier != expectedTokenIdentifier)
                return ManipulationFailure::Type::InvalidToken;
            if (i)
                newValue.append(' ');
            newValue.append(replacementTokens[i].content);
        }
        if (item.attributeName == nullQName())
            element->setTextContent(String { newValue.toString() });
        else if (auto* input = dynamicDowncast<HTMLInputElement>(*element); input && item.attributeName == HTMLNames::valueAttr)
            input->setValue(newValue.toString());
        else
            element->setAttribute(item.attributeName, newValue.toAtomString());

        if (item.attributeName == nullQName())
            updateEnclosingBlockDirectionAfterReplacement(*element, newValue.toString());

        m_manipulatedNodes.add(*element);
        return std::nullopt;
    }

    if (auto* container = item.start.containerNode(); container && shouldIgnoreNodeInTextField(*container))
        return ManipulationFailure::Type::ContentChanged;

    size_t currentTokenIndex = 0;
    GCRootedHashMap<TextManipulationTokenIdentifier, TokenExchangeData> tokenExchangeMap;
    Node* commonAncestor = nullptr;
    Node* firstContentNode = nullptr;
    Node* lastChildOfCommonAncestorInRange = nullptr;
    GCRootedHashSet<Node*> nodesToRemove;
    
    Borrow borrowedItemTokens = item.tokens;
    for (ParagraphContentIterator iterator { item.start, item.end }; !iterator.atEnd(); iterator.advance()) {
        auto content = iterator.currentContent();
        ASSERT(content.node);

        bool isReplacedOrTextContent = content.isReplacedContent || content.isTextContent;
        if (!isReplacedOrTextContent && is<ContainerNode>(*content.node) && !content.node->hasChildNodes() && content.text.isEmpty())
            continue;

        lastChildOfCommonAncestorInRange = content.node;
        nodesToRemove.add(content.node);

        if (!isReplacedOrTextContent)
            continue;

        Vector<TextManipulationToken> tokensInCurrentNode;
        if (content.isReplacedContent) {
            if (currentTokenIndex >= item.tokens.size())
                return ManipulationFailure::Type::ContentChanged;

            tokensInCurrentNode.append(borrowedItemTokens[currentTokenIndex]);
        } else
            tokensInCurrentNode = createUnit(content.text, *content.node).tokens;

        bool isNodeIncluded = std::ranges::any_of(tokensInCurrentNode, [](auto& token) {
            return !token.isExcluded;
        });
        for (auto& token : borrow(tokensInCurrentNode)) {
            if (currentTokenIndex >= item.tokens.size())
                return ManipulationFailure::Type::ContentChanged;

            auto& currentToken = borrowedItemTokens[currentTokenIndex++];
            bool isContentUnchanged = StringView(currentToken.content).trim(deprecatedIsSpaceOrNewline) == StringView(token.content).trim(deprecatedIsSpaceOrNewline);
            if (!content.isReplacedContent && !isContentUnchanged)
                return ManipulationFailure::Type::ContentChanged;

            tokenExchangeMap.set(currentToken.identifier, TokenExchangeData { content.node, currentToken.content, !isNodeIncluded });
        }

        if (!firstContentNode)
            firstContentNode = content.node;

        auto* parentNode = content.node->parentNode();
        if (!commonAncestor)
            commonAncestor = parentNode;
        else if (!parentNode->isDescendantOf(commonAncestor)) {
            commonAncestor = commonInclusiveAncestor<ComposedTree>(*commonAncestor, *parentNode);
            ASSERT(commonAncestor);
        }
    }

    if (!firstContentNode)
        return ManipulationFailure::Type::ContentChanged;

    while (lastChildOfCommonAncestorInRange && lastChildOfCommonAncestorInRange->parentNode() != commonAncestor)
        lastChildOfCommonAncestorInRange = lastChildOfCommonAncestorInRange->parentNode();

    if (!lastChildOfCommonAncestorInRange) {
        RELEASE_LOG_ERROR(TextManipulation, "%p - TextManipulationController::replace lastChildOfCommonAncestorInRange is null", this);
        return ManipulationFailure::Type::ContentChanged;
    }

    for (auto* node = commonAncestor; node; node = node->parentNode())
        nodesToRemove.remove(node);

    GCRootedHashSet<Node*> reusedOriginalNodes;
    GCRootedVector<NodeInsertion> insertions;
    auto startTopDownPath = getPath(commonAncestor, firstContentNode);
    while (!startTopDownPath.isEmpty()) {
        auto* lastNode = startTopDownPath.last();
        if (!downcast<ContainerNode>(*lastNode).hasOneChild())
            break;
        nodesToRemove.add(startTopDownPath.takeLast());
    }
    GCRootedVector<NodeEntry> lastTopDownPath;
    lastTopDownPath.reserveInitialCapacity(startTopDownPath.size());
    for (auto* node : startTopDownPath) {
        reusedOriginalNodes.add(node);
        lastTopDownPath.append(NodeEntry { node, node });
    }

    Borrow borrowedReplacementTokens = replacementTokens;
    for (size_t index = 0; index < replacementTokens.size(); ++index) {
        auto& replacementToken = borrowedReplacementTokens[index];
        auto it = tokenExchangeMap.find(replacementToken.identifier);
        if (it == tokenExchangeMap.end())
            return ManipulationFailure::Type::InvalidToken;

        auto& exchangeData = it->value;
        auto* originalNode = exchangeData.node;
        ASSERT(originalNode);
        auto replacementText = replacementToken.content;

        Node* replacementNode = nullptr;
        if (exchangeData.isExcluded) {
            if (exchangeData.isConsumed)
                return ManipulationFailure::Type::ExclusionViolation;
            exchangeData.isConsumed = true;

            if (!replacementToken.content.isNull() && replacementToken.content != exchangeData.originalContent)
                return ManipulationFailure::Type::ExclusionViolation;

            replacementNode = originalNode;
            for (auto* descendentNode = NodeTraversal::next(*originalNode, originalNode); descendentNode; descendentNode = NodeTraversal::next(*descendentNode, originalNode))
                nodesToRemove.remove(descendentNode);
        } else
            replacementNode = &Text::create(commonAncestor->document(), WTF::move(replacementText));

        auto topDownPath = getPath(commonAncestor, originalNode);
        updateInsertions(lastTopDownPath, topDownPath, replacementNode, reusedOriginalNodes, insertions);
    }

    auto* node = item.end.firstNode();
    if (node && lastChildOfCommonAncestorInRange->contains(node)) {
        auto topDownPath = getPath(commonAncestor, node->parentNode());
        updateInsertions(lastTopDownPath, topDownPath, nullptr, reusedOriginalNodes, insertions);
    }
    while (lastChildOfCommonAncestorInRange->contains(node)) {
        auto& parentNode = *node->parentNode();
        while (!lastTopDownPath.isEmpty() && lastTopDownPath.last().first != &parentNode)
            lastTopDownPath.removeLast();

        insertions.append(NodeInsertion { lastTopDownPath.size() ? lastTopDownPath.last().second : nullptr, node, IsNodeManipulated::No });
        lastTopDownPath.append(NodeEntry { node, node });
        node = NodeTraversal::next(*node);
    }

    auto* insertionPointNode = lastChildOfCommonAncestorInRange->nextSibling();

    if (CheckedPtr cache = commonAncestor->document().existingAXObjectCache())
        cache->deferReRenderedContent(*commonAncestor);

    for (auto* node : nodesToRemove)
        node->remove();

    for (auto& insertion : insertions) {
        auto* parentContainer = insertion.parentIfDifferentFromCommonAncestor;
        if (!parentContainer) {
            parentContainer = commonAncestor;
            parentContainer->insertBefore(*insertion.child, insertionPointNode);
        } else
            parentContainer->appendChild(*insertion.child);

        if (CheckedPtr box = parentContainer->renderBox()) {
            if (!box->hasVisualOverflow())
                containersWithoutVisualOverflowBeforeReplacement.add(parentContainer);
        }

        if (insertion.isChildManipulated == IsNodeManipulated::Yes)
            m_manipulatedNodes.add(*insertion.child);
    }

    if (commonAncestor) {
        StringBuilder replacementText;
        for (auto& token : borrowedReplacementTokens) {
            if (token.content.isNull())
                continue;
            if (!replacementText.isEmpty())
                replacementText.append(' ');
            replacementText.append(token.content);
        }
        updateEnclosingBlockDirectionAfterReplacement(*commonAncestor, replacementText.toString());
    }

    return std::nullopt;
}

void TextManipulationController::removeNode(Node& node)
{
    m_manipulatedNodes.remove(node);
}

} // namespace WebCore
