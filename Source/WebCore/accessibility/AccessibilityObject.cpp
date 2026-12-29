/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "AccessibilityObject.h"

#include "AccessibilityNodeObjectInlines.h"
#include "AXAttributeCacheScope.h"
#include "AXChildIterator.h"
#include "AXComputedObjectAttributeCache.h"
#include "AXIsolatedTree.h"
#include "AXLogger.h"
#include "AXLoggerBase.h"
#include "AXNotifications.h"
#include "AXObjectCacheInlines.h"
#include "AXObjectRareData.h"
#include "AXRemoteFrame.h"
#include "AXTextMarker.h"
#include "AXUtilities.h"
#include "AccessibilityMockObject.h"
#include "AccessibilityObjectInlines.h"
#include "AccessibilityRenderObject.h"
#include "AccessibilityScrollView.h"
#include "BoundaryPointInlines.h"
#include "CachedImage.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ContainerNodeInlines.h"
#include "ContextMenuController.h"
#include "CustomElementDefaultARIA.h"
#include "DOMTokenList.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "DrawableImage.h"
#include "EditingInlines.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "ElementIterator.h"
#include "Event.h"
#include "EventDispatcher.h"
#include "EventHandler.h"
#include "EventNames.h"
#include "FloatRect.h"
#include "FocusController.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "GeometryUtilities.h"
#include "HTMLAnchorElement.h"
#include "HTMLAreaElement.h"
#include "HTMLBRElement.h"
#include "HTMLBodyElement.h"
#include "HTMLButtonElement.h"
#include "HTMLDataListElement.h"
#include "HTMLDetailsElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLHeadingElement.h"
#include "HTMLInputElement.h"
#include "HTMLModelElement.h"
#include "HTMLNames.h"
#include "HTMLOptGroupElement.h"
#include "HTMLOptionElement.h"
#include "HTMLParserIdioms.h"
#include "HTMLSelectElement.h"
#include "HTMLSlotElement.h"
#include "HTMLTableSectionElement.h"
#include "HTMLTextAreaElement.h"
#include "HitTestResult.h"
#include "Image.h"
#include "ImageBuffer.h"
#include "LocalFrame.h"
#include "LocalizedStrings.h"
#include "Logging.h"
#include "MathMLNames.h"
#include "NodeList.h"
#include "NodeName.h"
#include "NodeTraversal.h"
#include "Page.h"
#include "PixelBuffer.h"
#include "PositionInlines.h"
#include "ProgressTracker.h"
#include "Range.h"
#include "RemoteFrame.h"
#include "RenderBlockFlow.h"
#include "RenderDescendantIterator.h"
#include "RenderElementInlines.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerInlines.h"
#include "RenderListItem.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTextControl.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "RenderWidget.h"
#include "RenderedPosition.h"
#include "SVGNames.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include "SimulatedClick.h"
#include "TextCheckerClient.h"
#include "TextCheckingHelper.h"
#include "TextControlInnerElements.h"
#include "TextIterator.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "UserGestureIndicator.h"
#include "VisibleUnits.h"
#include <numeric>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/JSONValues.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringView.h>
#include <wtf/text/WTFString.h>
#include <wtf/unicode/CharacterNames.h>

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
#include "ModelPlayerAccessibilityChildren.h"
#endif

namespace WebCore {

using namespace HTMLNames;

AccessibilityObject::AccessibilityObject(AXID axID, AXObjectCache& cache)
    : AXCoreObject(axID)
    , m_axObjectCache(cache)
{
}

AccessibilityObject::~AccessibilityObject()
{
    AX_ASSERT(isDetached());

    if (CheckedPtr cache = axObjectCache()) {
        if (cache->isCounted(*this))
            cache->uncount(*this);
    }
}

String AccessibilityObject::debugDescriptionInternal(bool verbose, std::optional<OptionSet<AXDebugStringOption>> debugOptions) const
{
    StringBuilder result;
    result.append("{"_s);
    result.append("role: "_s, roleToString(role()));
    result.append(", ID "_s, objectID().loggingString());

    if (debugOptions) {
        if (verbose || *debugOptions & AXDebugStringOption::Ignored)
            result.append(isIgnored() ? ", ignored"_s : emptyString());

        if (verbose || *debugOptions & AXDebugStringOption::RelativeFrame) {
            FloatRect frame = relativeFrame();
            result.append(", relativeFrame ((x: "_s, frame.x(), ", y: "_s, frame.y(), "), (w: "_s, frame.width(), ", h: "_s, frame.height(), "))"_s);
        }

        if (verbose || *debugOptions & AXDebugStringOption::RemoteFrameOffset)
            result.append(", remoteFrameOffset ("_s, remoteFrameOffset().x(), ", "_s, remoteFrameOffset().y(), ")"_s);

        if (verbose || *debugOptions & AXDebugStringOption::IsRemoteFrame)
            result.append(isRemoteFrame() ? ", remote frame"_s : emptyString());
    }

    if (auto* renderer = this->renderer())
        result.append(", "_s, renderer->debugDescription());
    else if (auto* node = this->node())
        result.append(", "_s, node->debugDescription());

    if (String extraDebugInfo = this->extraDebugInfo(); !extraDebugInfo.isEmpty()) {
        result.append(" ("_s);
        result.append(WTF::move(extraDebugInfo));
        result.append(")"_s);
    }

    result.append("}"_s);
    return result.toString();
}

void AccessibilityObject::postMenuClosedNotificationIfNecessary() const
{
    if (!isMenu())
        return;
    if (CheckedPtr cache = axObjectCache()) {
        // Assistive technologies need to be informed when menus close.
        // No element is passed in the notification because it's a destruction event.
        cache->postNotification(nullptr, protect(cache->document()), AXNotification::MenuClosed);
    }
}

void AccessibilityObject::detachRemoteParts(AccessibilityDetachmentType detachmentType)
{
    if (detachmentType == AccessibilityDetachmentType::ElementDestroyed)
        postMenuClosedNotificationIfNecessary();

    // Clear any children and call detachFromParent on them so that
    // no children are left with dangling pointers to their parent.
    clearChildren();
}

OptionSet<AXAncestorFlag> AccessibilityObject::computeAncestorFlags() const
{
    OptionSet<AXAncestorFlag> computedFlags;

    if (hasAncestorFlag(AXAncestorFlag::IsInDescriptionListDetail) || matchesAncestorFlag(AXAncestorFlag::IsInDescriptionListDetail))
        computedFlags.set(AXAncestorFlag::IsInDescriptionListDetail, 1);

    if (hasAncestorFlag(AXAncestorFlag::IsInDescriptionListTerm) || matchesAncestorFlag(AXAncestorFlag::IsInDescriptionListTerm))
        computedFlags.set(AXAncestorFlag::IsInDescriptionListTerm, 1);

    if (hasAncestorFlag(AXAncestorFlag::IsInCell) || matchesAncestorFlag(AXAncestorFlag::IsInCell))
        computedFlags.set(AXAncestorFlag::IsInCell, 1);

    if (hasAncestorFlag(AXAncestorFlag::IsInRow) || matchesAncestorFlag(AXAncestorFlag::IsInRow))
        computedFlags.set(AXAncestorFlag::IsInRow, 1);

    return computedFlags;
}

OptionSet<AXAncestorFlag> AccessibilityObject::computeAncestorFlagsWithTraversal() const
{
    // If this object's flags are initialized, this traversal is unnecessary. Use AccessibilityObject::ancestorFlags() instead.
    AX_ASSERT(!ancestorFlagsAreInitialized());

    OptionSet<AXAncestorFlag> computedFlags;
    computedFlags.set(AXAncestorFlag::FlagsInitialized, true);
    Accessibility::enumerateAncestors<AccessibilityObject>(*this, false, [&] (const AccessibilityObject& ancestor) {
        computedFlags.add(ancestor.computeAncestorFlags());
    });
    return computedFlags;
}

bool AccessibilityObject::matchesAncestorFlag(AXAncestorFlag flag) const
{
    auto role = this->role();
    switch (flag) {
    case AXAncestorFlag::IsInDescriptionListDetail:
        return role == AccessibilityRole::DescriptionListDetail;
    case AXAncestorFlag::IsInDescriptionListTerm:
        return role == AccessibilityRole::DescriptionListTerm;
    case AXAncestorFlag::IsInCell:
        return role == AccessibilityRole::Cell;
    case AXAncestorFlag::IsInRow:
        return role == AccessibilityRole::Row;
    default:
        AX_ASSERT_NOT_REACHED();
        return false;
    }
}

bool AccessibilityObject::hasAncestorMatchingFlag(AXAncestorFlag flag) const
{
    return Accessibility::findAncestor<AccessibilityObject>(*this, false, [flag] (const AccessibilityObject& object) {
        if (object.ancestorFlagsAreInitialized())
            return object.ancestorFlags().contains(flag);

        return object.matchesAncestorFlag(flag);
    }) != nullptr;
}

bool AccessibilityObject::isInDescriptionListDetail() const
{
    if (ancestorFlagsAreInitialized())
        return m_ancestorFlags.contains(AXAncestorFlag::IsInDescriptionListDetail);

    return hasAncestorMatchingFlag(AXAncestorFlag::IsInDescriptionListDetail);
}

bool AccessibilityObject::isInDescriptionListTerm() const
{
    if (ancestorFlagsAreInitialized())
        return m_ancestorFlags.contains(AXAncestorFlag::IsInDescriptionListTerm);

    return hasAncestorMatchingFlag(AXAncestorFlag::IsInDescriptionListTerm);
}

bool AccessibilityObject::isInCell() const
{
    if (ancestorFlagsAreInitialized())
        return m_ancestorFlags.contains(AXAncestorFlag::IsInCell);

    return hasAncestorMatchingFlag(AXAncestorFlag::IsInCell);
}

bool AccessibilityObject::isInRow() const
{
    if (ancestorFlagsAreInitialized())
        return m_ancestorFlags.contains(AXAncestorFlag::IsInRow);

    return hasAncestorMatchingFlag(AXAncestorFlag::IsInRow);
}

// ARIA marks elements as having their accessible name derive from either their contents, or their author-provided name.
bool AccessibilityObject::accessibleNameDerivesFromContent() const
{
    // First check for objects specifically identified by ARIA.
    switch (ariaRoleAttribute()) {
    case AccessibilityRole::ApplicationAlert:
    case AccessibilityRole::ApplicationAlertDialog:
    case AccessibilityRole::ApplicationDialog:
    case AccessibilityRole::ApplicationLog:
    case AccessibilityRole::ApplicationMarquee:
    case AccessibilityRole::ApplicationStatus:
    case AccessibilityRole::ApplicationTimer:
    case AccessibilityRole::ComboBox:
    case AccessibilityRole::Definition:
    case AccessibilityRole::Document:
    case AccessibilityRole::DocumentArticle:
    case AccessibilityRole::DocumentMath:
    case AccessibilityRole::DocumentNote:
    case AccessibilityRole::LandmarkRegion:
    case AccessibilityRole::LandmarkDocRegion:
    case AccessibilityRole::Form:
    case AccessibilityRole::Grid:
    case AccessibilityRole::Group:
    case AccessibilityRole::Image:
    case AccessibilityRole::List:
    case AccessibilityRole::ListBox:
    case AccessibilityRole::LandmarkBanner:
    case AccessibilityRole::LandmarkComplementary:
    case AccessibilityRole::LandmarkContentInfo:
    case AccessibilityRole::LandmarkNavigation:
    case AccessibilityRole::LandmarkMain:
    case AccessibilityRole::LandmarkSearch:
    case AccessibilityRole::Menu:
    case AccessibilityRole::MenuBar:
    case AccessibilityRole::ProgressIndicator:
    case AccessibilityRole::Meter:
    case AccessibilityRole::RadioGroup:
    case AccessibilityRole::SectionFooter:
    case AccessibilityRole::SectionHeader:
    case AccessibilityRole::ScrollBar:
    case AccessibilityRole::Slider:
    case AccessibilityRole::SpinButton:
    case AccessibilityRole::Splitter:
    case AccessibilityRole::Table:
    case AccessibilityRole::TabList:
    case AccessibilityRole::TabPanel:
    case AccessibilityRole::TextArea:
    case AccessibilityRole::TextField:
    case AccessibilityRole::Toolbar:
    case AccessibilityRole::TreeGrid:
    case AccessibilityRole::Tree:
    case AccessibilityRole::WebApplication:
        return false;
    default:
        break;
    }

    // Now check for generically derived elements now that we know the element does not match a specific ARIA role.
    switch (role()) {
    case AccessibilityRole::Slider:
    case AccessibilityRole::ListBox:
        return false;
    default:
        break;
    }

    return true;
}

String AccessibilityObject::computedLabel()
{
    // This method is being called by WebKit inspector, which may happen at any time, so we need to update our backing store now.
    // Also hold onto this object in case updateBackingStore deletes this node.
    Ref protectedThis { *this };
    updateBackingStore();
    Vector<AccessibilityText> text;
    accessibilityText(text);
    if (text.size())
        return text[0].text;
    return { };
}

static String accessibilityNodeID(const AXCoreObject& object)
{
    return String::number(object.objectID().toUInt64());
}

static ASCIILiteral buttonStateString(AccessibilityButtonState state)
{
    switch (state) {
    case AccessibilityButtonState::On:
        return "true"_s;
    case AccessibilityButtonState::Mixed:
        return "mixed"_s;
    case AccessibilityButtonState::Off:
        break;
    }
    return "false"_s;
}

static bool supportsSelectedState(const AccessibilityObject& object)
{
    if (object.isTabItem() || object.canSetSelectedAttribute())
        return true;

    switch (object.role()) {
    case AccessibilityRole::Cell:
    case AccessibilityRole::ColumnHeader:
    case AccessibilityRole::GridCell:
    case AccessibilityRole::ListBoxOption:
    case AccessibilityRole::Row:
    case AccessibilityRole::RowHeader:
    case AccessibilityRole::TreeItem:
        return object.hasAttribute(aria_selectedAttr);
    default:
        return false;
    }
}

RefPtr<JSON::Object> AccessibilityObject::computedAccessibilityProperties()
{
    if (isIgnored())
        return nullptr;

    Ref protectedThis { *this };

    auto properties = JSON::Object::create();
    properties->setString("accessibilityId"_s, accessibilityNodeID(*this).releaseImpl());
    properties->setString("role"_s, computedRoleString().releaseImpl());
    properties->setString("label"_s, computedLabel().releaseImpl());

    if (RefPtr parent = parentObjectUnignored())
        properties->setString("parent"_s, accessibilityNodeID(*parent).releaseImpl());
    else
        properties->setValue("parent"_s, JSON::Value::null());

    auto children = JSON::Array::create();
    for (const auto& child : unignoredChildren())
        children->pushString(accessibilityNodeID(child.get()).releaseImpl());
    properties->setArray("children"_s, WTF::move(children));

    if (isToggleButton())
        properties->setString("pressed"_s, buttonStateString(checkboxOrRadioValue()));
    else if (supportsCheckedState())
        properties->setString("checked"_s, buttonStateString(checkboxOrRadioValue()));

    if (supportsSelectedState(*this))
        properties->setString("selected"_s, isSelected() ? "true"_s : "false"_s);

    if (supportsRequiredAttribute() && isRequired())
        properties->setString("required"_s, "true"_s);

    unsigned level = headingLevel();
    if (!level)
        level = hierarchicalLevel();
    if (level)
        properties->setString("level"_s, String::number(level).releaseImpl());

    return properties;
}

// FIXME: We should unify all of the special cases for live regions, textUnderElement, title, description, etc. under one method, similar to computedLabel.
String AccessibilityObject::announcementText() const
{
    Vector<AccessibilityText> computedText;
    accessibilityText(computedText);

#if PLATFORM(COCOA)
    String descriptionText = descriptionAttributeValue(&computedText);
    if (!descriptionText.isEmpty())
        return descriptionText;
#endif

    if (is<HTMLInputElement>(node())) {
        // Many inputs derive their accessible name from their title.
        if (String titleText = title(&computedText); !titleText.isEmpty())
            return titleText;
    }

    TextUnderElementMode mode;
    mode.includeListMarkers = IncludeListMarkerText::Yes;
    // We want all of the text beneath this object when speaking live regions.
    mode.descendIntoContainers = DescendIntoContainers::Yes;
    mode.childrenInclusion = TextUnderElementMode::Children::IncludeNameFromContentsChildren;
    return textUnderElement(mode);
}

bool AccessibilityObject::isEditableWebArea() const
{
    if (!isWebArea())
        return false;

    RefPtr page = this->page();
    if (page && page->isEditable())
        return true;

    RefPtr document = this->document();
    return document && document->inDesignMode();
}

Vector<AXTextMarkerRange> AccessibilityObject::misspellingRanges() const
{
    AXTRACE("AccessibilityObject::misspellingRanges"_s);

    RefPtr node = this->node();
    if (!node)
        return { };

    RefPtr frame = protect(node->document())->frame();
    if (!frame)
        return { };

    Ref editor = frame->editor();
    auto* textChecker = editor->textChecker();
    if (!textChecker)
        return { };

    // In order to resolve to the correct ranges, Editor::rangeForTextCheckingResult(...)
    // assumes that the selection is within the Node for which text we are calling checkTextOfParagraph.
    // Therefore, remember the current selection, set it to the beginning of the Node and restore it aftwards.
    auto originalSelection = frame->selection().selection();
    if (auto range = simpleRange()) {
        // Passing UserTriggered::No, which is the default value, guaranties that accessibility is not notified of text selection changes.
        protect(frame->selection())->setSelectedRange(SimpleRange { range->start, range->start }, Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes, UserTriggered::No);
    }

    Vector<AXTextMarkerRange> ranges;
    if (unifiedTextCheckerEnabled(frame.get())) {
        Vector<TextCheckingResult> misspellings;
        checkTextOfParagraph(*textChecker, stringValue(), TextCheckingType::Spelling, misspellings, frame->selection().selection());
        auto elementRange = simpleRange();
        for (auto& misspelling : borrow(misspellings)) {
            if (!elementRange || !misspelling.range.length)
                continue;
            std::optional<SimpleRange> range = resolveCharacterRange(*elementRange, misspelling.range);
            if (editor->isSpellCheckingEnabledFor(range->start.container.ptr()))
                ranges.append(range);
        }
    } else if (editor->isSpellCheckingEnabledFor(node.get())) {
        int location = -1;
        int length = 0;
        textChecker->checkSpellingOfString(stringValue(), &location, &length);
        if (location > -1 && length > 0)
            ranges = { { treeID(), objectID(), static_cast<unsigned>(location), static_cast<unsigned>(length) } };
    }

    protect(frame->selection())->setSelectedRange(originalSelection.range(), Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes, UserTriggered::No);
    return ranges;
}

std::optional<SimpleRange> AccessibilityObject::misspellingRange(const SimpleRange& start, AccessibilitySearchDirection direction) const
{
    auto node = this->node();
    if (!node)
        return std::nullopt;

    RefPtr frame = protect(node->document())->frame();
    if (!frame)
        return std::nullopt;

    if (!unifiedTextCheckerEnabled(frame.get()))
        return std::nullopt;

    Ref editor = frame->editor();

    TextCheckerClient* textChecker = editor->textChecker();
    if (!textChecker)
        return std::nullopt;

    auto elementRange = simpleRange();
    if (!elementRange)
        return std::nullopt;

    Vector<TextCheckingResult> misspellings;
    checkTextOfParagraph(*textChecker, stringValue(), TextCheckingType::Spelling, misspellings, frame->selection().selection());

    // The offsets are into stringValue(), so resolve them against this object's range rather than the selection's paragraph.
    auto rangeForMisspelling = [&](const TextCheckingResult& misspelling) -> std::optional<SimpleRange> {
        if (!misspelling.range.length)
            return std::nullopt;
        return resolveCharacterRange(*elementRange, misspelling.range);
    };

    // Find the first misspelling past the start.
    if (direction == AccessibilitySearchDirection::Next) {
        for (auto& misspelling : borrow(misspellings)) {
            auto misspellingRange = rangeForMisspelling(misspelling);
            if (misspellingRange && editor->isSpellCheckingEnabledFor(misspellingRange->start.container.ptr()) && is_gt(treeOrder<ComposedTree>(misspellingRange->end, start.end)))
                return *misspellingRange;
        }
    } else {
        for (auto& misspelling : borrow(misspellings).get() | std::views::reverse) {
            auto misspellingRange = rangeForMisspelling(misspelling);
            if (misspellingRange && editor->isSpellCheckingEnabledFor(misspellingRange->start.container.ptr()) && is_lt(treeOrder<ComposedTree>(misspellingRange->start, start.start)))
                return *misspellingRange;
        }
    }

    return std::nullopt;
}

AXTextMarkerRange AccessibilityObject::textInputMarkedTextMarkerRange() const
{
    WeakPtr node = this->node();
    if (!node)
        return { };

    RefPtr frame = protect(node->document())->frame();
    if (!frame)
        return { };

    CheckedPtr cache = axObjectCache();
    if (!cache)
        return { };

    Ref editor = frame->editor();
    RefPtr object = cache->getOrCreate(protect(editor->compositionNode()));
    if (!object)
        return { };

    if (RefPtr observableObject = object->observableObject())
        object = observableObject;

    if (object->objectID() != objectID())
        return { };

    return { editor->compositionRange() };
}

AccessibilityObject* AccessibilityObject::displayContentsParent() const
{
    RefPtr parentNode = node() ? node()->parentNode() : nullptr;
    if (RefPtr parentElement = dynamicDowncast<Element>(parentNode); !parentElement || !parentElement->hasDisplayContents())
        return nullptr;

    CheckedPtr cache = axObjectCache();
    return cache ? cache->getOrCreate(*parentNode) : nullptr;
}

AccessibilityObject::iterator::iterator(const AccessibilityObject* object, const AccessibilityObject* displayContentsParent)
    : m_current(object)
    , m_displayContentsParent(displayContentsParent)
{
    RefPtr parentNode = displayContentsParent ? dynamicDowncast<ContainerNode>(displayContentsParent->node()) : nullptr;
    RefPtr node = object ? object->node() : nullptr;
    if (!parentNode || !node || composedParentIgnoringDocumentFragments(*node) != parentNode)
        return;

    auto children = composedTreeChildren</* InlineContextCapacity */ 0>(*parentNode);
    auto child = children.at(*node);
    auto end = children.end();
    if (child != end)
        m_composedTreeChildren = ComposedTreeChildren { WTF::move(child), WTF::move(end) };
}

RefPtr<AccessibilityObject> AccessibilityObject::iterator::nextSiblingInComposedTree()
{
    if (!m_composedTreeChildren)
        return nullptr;

    CheckedPtr cache = protect(m_displayContentsParent)->axObjectCache();
    if (!cache)
        return nullptr;

    auto& [child, end] = *m_composedTreeChildren;
    for (++child; child != end; ++child) {
        Ref node = *child;
        if (RefPtr object = cache->getOrCreate(node.get()))
            return object;
    }
    return nullptr;
}

RefPtr<AccessibilityObject> AccessibilityObject::iterator::previousSiblingInComposedTree()
{
    if (!m_composedTreeChildren)
        return nullptr;

    CheckedPtr cache = protect(m_displayContentsParent)->axObjectCache();
    if (!cache)
        return nullptr;

    auto& [child, end] = *m_composedTreeChildren;
    for (--child; child != end; --child) {
        Ref node = *child;
        if (RefPtr object = cache->getOrCreate(node.get()))
            return object;
    }
    return nullptr;
}

AccessibilityObject* AccessibilityObject::nextSiblingUnignored(unsigned limit) const
{
    AX_ASSERT(limit);

    for (auto sibling = iterator(protect(nextSibling())); limit && sibling; --limit, ++sibling) {
        if (!protect(*sibling)->isIgnored())
            return sibling.ptr();
    }
    return nullptr;
}

AccessibilityObject* AccessibilityObject::previousSiblingUnignored(unsigned limit) const
{
    AX_ASSERT(limit);

    for (auto sibling = iterator(protect(previousSibling())); limit && sibling; --limit, --sibling) {
        if (!protect(*sibling)->isIgnored())
            return sibling.ptr();
    }
    return nullptr;
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
static FloatRect screenRectForContentsRect(const AccessibilityScrollView& rootScrollView, const IntRect& snappedFrameRect, bool isTopPageScrollViewOwnFrame, bool applyCurrentScroll)
{
    auto geometry = rootScrollView.frameGeometry();

    // The top-level page scroll view's own frame is in view/device space (the viewport). Every other
    // object's frame is content-space. screenTransform is the content->screen page-zoom scale, so
    // applying it to the already-device-space viewport double-scales it (viewport * pageZoom),
    // shrinking the frame that Voice Control, Switch Control, etc. clips its set of visible elements
    // against. Skip the transform for the top page scroll view's own frame only.
    //
    // Guard on "no ancestor scroll view" -- NOT isRoot(), which is also true for local iframe roots under
    // ACCESSIBILITY_LOCAL_FRAME -- so iframe scroll views (content-space elementRect) are still scaled.
    // No-op at page zoom 1.0 (screenTransform is identity).
    auto scaledRect = isTopPageScrollViewOwnFrame
        ? FloatRect(snappedFrameRect)
        : geometry.screenTransform.mapRect(FloatRect(snappedFrameRect));

    auto screenPosition = geometry.screenPosition;

    IntPoint currentScrollOffset;
    if (RefPtr scrollView = rootScrollView.scrollView())
        currentScrollOffset = scrollView->documentScrollPositionRelativeToViewOrigin();
    auto currentScroll = geometry.screenTransform.mapPoint(FloatPoint(currentScrollOffset));

    // This was the scroll at the time |geometry.screenPosition| was taken. The scroll
    // may have changed since then, and we may not have gotten the corresponding AXFrameGeometry
    // update yet. We can avoid serving stale geometry in this scenario by taking |cachedScroll|
    // and undo'ing it from the screen position, and then applying the current-scroll offset (which we
    // can do in this context, being on the main-thread). This prevents ATs from temporarily reading
    // a stale value.
    auto cachedScroll = geometry.screenTransform.mapPoint(FloatPoint(rootScrollView.frameViewOriginScrollPosition()));

    // macOS uses bottom-left origin, non-macOS assumes top-left origin.
    // FIXME: It would be cleaner to store screenPosition as one canonical value
    // and apply the Mac transformations only as a final step.
#if PLATFORM(MAC)
    constexpr int yScale = -1;
#else
    constexpr int yScale = 1;
#endif
    FloatPoint scrollDelta = cachedScroll;
    if (applyCurrentScroll)
        scrollDelta.move(-currentScroll.x(), -currentScroll.y());
    screenPosition.move(roundToInt(scrollDelta.x()), yScale * roundToInt(scrollDelta.y()));

    FloatPoint position = {
        screenPosition.x() + scaledRect.x(),
#if PLATFORM(MAC)
        screenPosition.y() - scaledRect.maxY()
#else
        screenPosition.y() + scaledRect.y()
#endif
    };
    return { position, scaledRect.size() };
}

// A same-process subframe's own screen position arrives asynchronously from the UI process and goes stale when an
// ancestor frame scrolls. Content of such a frame is placed through the main frame, whose screen position is current.
static RefPtr<AccessibilityScrollView> mainFrameScrollViewForLocalSubframe(const AccessibilityScrollView& rootScrollView)
{
    RefPtr frameView = dynamicDowncast<LocalFrameView>(rootScrollView.scrollView());
    if (!frameView || frameView->frame().isMainFrame())
        return nullptr;

    RefPtr mainFrame = dynamicDowncast<LocalFrame>(frameView->frame().mainFrame());
    RefPtr mainFrameView = mainFrame ? mainFrame->view() : nullptr;
    RefPtr mainDocument = mainFrame ? mainFrame->document() : nullptr;
    CheckedPtr cache = mainDocument ? mainDocument->existingAXObjectCache() : nullptr;
    if (!mainFrameView || !cache)
        return nullptr;

    return dynamicDowncast<AccessibilityScrollView>(cache->getOrCreate(*mainFrameView));
}
#endif // ENABLE(ACCESSIBILITY_LOCAL_FRAME)

FloatRect AccessibilityObject::convertFrameToSpace(const FloatRect& frameRect, AccessibilityConversionSpace conversionSpace) const
{
    AX_ASSERT(isMainThread());

    // Find the appropriate scroll view to use to convert the contents to the window.
    RefPtr parentAccessibilityScrollView = ancestorAccessibilityScrollView(false /* includeSelf */);
    RefPtr parentScrollView = parentAccessibilityScrollView ? parentAccessibilityScrollView->scrollView() : nullptr;

    auto snappedFrameRect = snappedIntRect(IntRect(frameRect));

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    if (conversionSpace == AccessibilityConversionSpace::Screen) {
        // screenPosition is content-origin-based (shifts with scroll). Element rects are in content
        // space (no scroll applied). These compose directly to give correct screen coordinates.

        RefPtr rootScrollView = dynamicDowncast<AccessibilityScrollView>(ancestorAccessibilityScrollView(true /* includeSelf */));
        if (!rootScrollView)
            return snappedFrameRect;

        if (this != rootScrollView.get()) {
            if (RefPtr mainScrollView = mainFrameScrollViewForLocalSubframe(*rootScrollView)) {
                RefPtr frameView = rootScrollView->scrollView();
                RefPtr mainFrameView = mainScrollView->scrollView();
                auto rectInMainFrame = mainFrameView->rootViewToContents(frameView->contentsToRootView(snappedFrameRect));
                return screenRectForContentsRect(*mainScrollView, rectInMainFrame, false, true);
            }
        }

#if PLATFORM(MAC)
        // accessibility/mac/webkit-scrollarea-position.html demands that we don't
        // apply the current scroll for the root.
        const bool applyCurrentScroll = this != rootScrollView.get();
#else
        const bool applyCurrentScroll = true;
#endif
        return screenRectForContentsRect(*rootScrollView, snappedFrameRect, this == rootScrollView.get() && !parentAccessibilityScrollView, applyCurrentScroll);
    }

    // For page space geometry (somewhat deprecated with ENABLE_ACCESSIBILITY_LOCAL_FRAME), return element rects in content space (no scroll applied).
    return snappedFrameRect;
#else
    // Legacy behavior: contentsToRootView walks up through all frames for local frames.
    // For remote frames, the caller (e.g., relativeFrame()) adds remoteFrameOffset().
    if (parentScrollView)
        snappedFrameRect = parentScrollView->contentsToRootView(snappedFrameRect);

    if (conversionSpace == AccessibilityConversionSpace::Screen) {
        RefPtr page = this->page();
        if (!page)
            return snappedFrameRect;

        // If we have an empty chrome client (like SVG) then we should use the page
        // of the scroll view parent to help us get to the screen rect.
        if (parentAccessibilityScrollView && page->chrome().client().isEmptyChromeClient())
            page = parentAccessibilityScrollView->page();

        snappedFrameRect = page->chrome().rootViewToAccessibilityScreen(snappedFrameRect);
    }
#endif // ENABLE(ACCESSIBILITY_LOCAL_FRAME)

    return snappedFrameRect;
}

FloatRect AccessibilityObject::relativeFrame() const
{
    auto rect = elementRect();
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    rect.moveBy(remoteFrameOffset());
#endif
    return convertFrameToSpace(rect, AccessibilityConversionSpace::Page);
}

AccessibilityObject* AccessibilityObject::firstAccessibleObjectFromNode(const Node* node)
{
    return WebCore::firstAccessibleObjectFromNode(node, [] (const AccessibilityObject& accessible) {
        return !accessible.isIgnored();
    });
}

AccessibilityObject* firstAccessibleObjectFromNode(const Node* node, NOESCAPE const Function<bool(const AccessibilityObject&)>& isAccessible)
{
    RefPtr axNode = node;
    if (!axNode)
        return nullptr;

    CheckedPtr cache = protect(axNode->document())->axObjectCache();
    if (!cache)
        return nullptr;

    while (true) {
        RefPtr accessibleObject = cache->getOrCreate(const_cast<Node&>(*axNode));
        if (!accessibleObject)
            return nullptr;
        if (isAccessible(*accessibleObject))
            return cache->get(const_cast<Node&>(*axNode));

        axNode = NodeTraversal::next(*axNode);

        while (axNode && !axNode->renderer())
            axNode = NodeTraversal::nextSkippingChildren(*axNode);

        if (!axNode)
            return nullptr;
    }
}

// FIXME: Usages of this function should be replaced by a new flag in AccessibilityObject::m_ancestorFlags.
bool AccessibilityObject::isDescendantOfRole(AccessibilityRole role) const
{
    return Accessibility::findAncestor<AccessibilityObject>(*this, false, [&role] (const AccessibilityObject& object) {
        return object.role() == role;
    }) != nullptr;
}

static bool isTableComponent(AXCoreObject& axObject)
{
    return axObject.isTable() || axObject.isTableColumn() || axObject.isExposedTableRow() || axObject.isTableCell();
}

void AccessibilityObject::insertChild(AccessibilityObject& child, unsigned index, DescendIfIgnored descendIfIgnored)
{
    if (child.anyObjectHasAriaOwns()) {
        auto owners = child.owners();
        if (owners.size()) {
            size_t indexOfThis = owners.findIf([this] (const Ref<AXCoreObject>& object) {
                return object.ptr() == this;
            });

            if (indexOfThis == notFound) {
                // The child is aria-owned, and not by us, so we shouldn't insert it.
                return;
            }
        }
    }

    if (is<HTMLAreaElement>(child.node())) [[unlikely]] {
        // Despite the DOM parent for <area> elements being <map>, we expose <area> elements as children
        // of the <img> using the <map>. This provides a better experience for AT users, e.g. a screenreader
        // would hear "image map" or "group" plus the image description, then the links, which provides the
        // added context for what the links represent.
        //
        // Due to the difference in DOM vs. expected AX hierarchy, make sure area elements are only inserted
        // by their associated image as children.
        if (child.parentObject() != this)
            return;
    }

    // If the parent is asking for this child's children, then either it's the first time (and clearing is a no-op),
    // or its visibility has changed. In the latter case, this child may have a stale child cached.
    // This can prevent aria-hidden changes from working correctly. Hence, whenever a parent is getting children, ensure data is not stale.
    // Only clear the child's children when we know it's in the updating chain in order to avoid unnecessary work.
    if (child.needsToUpdateChildren() || m_subtreeDirty) {
        child.clearChildren();
        // Pass m_subtreeDirty flag down to the child so that children cache gets reset properly.
        if (m_subtreeDirty)
            child.setNeedsToUpdateSubtree();
    }

#if USE(ATSPI)
    // FIXME: Consider removing this ATSPI-only branch with https://bugs.webkit.org/show_bug.cgi?id=282117.
    RefPtr displayContentsParent = child.displayContentsParent();
    // To avoid double-inserting a child of a `display: contents` element, only insert if `this` is the rightful parent.
    if (displayContentsParent && displayContentsParent != this) {
        // Make sure the display:contents parent object knows it has a child it needs to add.
        displayContentsParent->setNeedsToUpdateChildren();

        // Don't exit early for certain table components, as they rely on inserting children for which they are not the rightful parent to behave correctly.
        bool allowInsert = isTableColumn() || role() == AccessibilityRole::TableHeaderContainer;

        // AccessibilityTable::addChildren never actually calls `insertChild` for table section elements
        // (e.g. tbody, thead), so don't block this `insertChild` for display:contents section elements,
        // or else the child elements of the section element will never be inserted into the tree.
        allowInsert = allowInsert || (isTable() && is<HTMLTableSectionElement>(displayContentsParent->element()));
        if (!allowInsert)
            return;
    }
#endif // USE(ATSPI)

    auto insert = [this] (Ref<AXCoreObject>&& object, unsigned index) {
        std::ignore = setChildIndexInParent(object.get(), index);
        m_children.insert(index, WTF::move(object));
        // Update child-index for children after the newly inserted object.
        for (unsigned i = index + 1; i < m_children.size(); i++)
            std::ignore = setChildIndexInParent(m_children[i].get(), i);
    };

    auto thisAncestorFlags = computeAncestorFlags();
    child.initializeAncestorFlags(thisAncestorFlags);
    setIsIgnoredFromParentDataForChild(child);
    if (!includeIgnoredInCoreTree() && child.isIgnored()) {
        if (descendIfIgnored == DescendIfIgnored::Yes) {
            unsigned insertionIndex = index;
            auto childAncestorFlags = child.computeAncestorFlags();
            for (auto grandchildCoreObject : child.children()) {
                Ref grandchild = downcast<AccessibilityObject>(grandchildCoreObject.get());

                // Even though `child` is ignored, we still need to set ancestry flags based on it.
                grandchild->initializeAncestorFlags(childAncestorFlags);
                grandchild->addAncestorFlags(thisAncestorFlags);
                // Calls to `child.isIgnored()` or `child.children()` can cause layout, which in turn can cause this object to clear its m_children. This can cause `insertionIndex` to no longer be valid. Detect this and break early if necessary.
                if (insertionIndex > m_children.size())
                    break;
                insert(WTF::move(grandchild), insertionIndex);
                ++insertionIndex;
            }
        }
    } else {
        // Table component child-parent relationships often don't line up properly, hence the need for methods
        // like parentTable() and parentRow(). Exclude them from this ASSERT.
        // FIXME: We hit this ASSERT on gmail.com. https://bugs.webkit.org/show_bug.cgi?id=293264
        AX_BROKEN_ASSERT(isTableComponent(child) || isTableComponent(*this) || child.parentObject() == this);
        insert(Ref { child }, index);
    }

    // Reset the child's m_isIgnoredFromParentData since we are done adding that child and its children.
    child.clearIsIgnoredFromParentData();
}

void AccessibilityObject::resetChildrenIndexInParent() const
{
    if (!shouldSetChildIndexInParent())
        return;

    unsigned index = 0;
    for (const auto& child : m_children) {
        bool didSet = setChildIndexInParent(child.get(), index);
        // We check shouldSetChildIndexInParent above, so this should always be true.
        ASSERT_UNUSED(didSet, didSet);
        ++index;
    }
}

AXCoreObject::AccessibilityChildrenVector AccessibilityObject::findMatchingObjectsWithin(AccessibilitySearchCriteria&& criteria)
{
    if (CheckedPtr cache = axObjectCache())
        cache->startCachingComputedObjectAttributesUntilTreeMutates();

    return AXCoreObject::findMatchingObjectsWithin(WTF::move(criteria));
}

// Returns the range that is fewer positions away from the reference range.
// NOTE: The after range is expected to ACTUALLY be after the reference range and the before
// range is expected to ACTUALLY be before. These are not checked for performance reasons.
static std::optional<SimpleRange> rangeClosestToRange(const SimpleRange& referenceRange, std::optional<SimpleRange>&& afterRange, std::optional<SimpleRange>&& beforeRange)
{
    if (!beforeRange)
        return WTF::move(afterRange);
    if (!afterRange)
        return WTF::move(beforeRange);
    auto distanceBefore = characterCount({ beforeRange->end, referenceRange.start });
    auto distanceAfter = characterCount({ afterRange->start, referenceRange.end });
    return WTF::move(distanceBefore <= distanceAfter ? beforeRange : afterRange);
}

std::optional<SimpleRange> AccessibilityObject::rangeOfStringClosestToRangeInDirection(const SimpleRange& referenceRange, AccessibilitySearchDirection searchDirection, const Vector<String>& searchStrings) const
{
    RefPtr frame = this->frame();
    if (!frame)
        return std::nullopt;

    bool isBackwardSearch = searchDirection == AccessibilitySearchDirection::Previous;
    FindOptions findOptions { FindOption::AtWordStarts, FindOption::AtWordEnds, FindOption::CaseInsensitive, FindOption::StartInSelection };
    if (isBackwardSearch)
        findOptions.add(FindOption::Backwards);

    std::optional<SimpleRange> closestStringRange;
    for (auto& searchString : borrow(searchStrings)) {
        if (std::optional foundStringRange = protect(frame->editor())->rangeOfString(searchString, referenceRange, findOptions)) {
            bool foundStringIsCloser;
            if (!closestStringRange)
                foundStringIsCloser = true;
            else {
                foundStringIsCloser = isBackwardSearch
                    ? is_gt(treeOrder<ComposedTree>(foundStringRange->end, closestStringRange->end))
                    : is_lt(treeOrder<ComposedTree>(foundStringRange->start, closestStringRange->start));
            }

            if (foundStringIsCloser)
                closestStringRange = *foundStringRange;
        }
    }
    return closestStringRange;
}

VisibleSelection AccessibilityObject::selection() const
{
    RefPtr document = this->document();
    RefPtr frame = document ? document->frame() : nullptr;
    return frame ? frame->selection().selection() : VisibleSelection();
}

// Returns an collapsed range preceding the document contents if there is no selection.
// FIXME: Why is that behavior more useful than returning null in that case?
std::optional<SimpleRange> AccessibilityObject::selectionRange() const
{
    RefPtr frame = this->frame();
    if (!frame)
        return std::nullopt;

    if (auto range = frame->selection().selection().firstRange())
        return *range;

    Ref document = *frame->document();
    return { { { document.get(), 0 }, { document.get(), 0 } } };
}

#if ENABLE(WRITING_TOOLS)
bool AccessibilityObject::writingToolsAvailable() const
{
    RefPtr page = this->page();
    return page && page->chrome().client().writingToolsAvailable();
}
#endif // ENABLE(WRITING_TOOLS)

std::optional<SimpleRange> AccessibilityObject::simpleRange() const
{
    RefPtr node = this->node();
    if (!node)
        return std::nullopt;

    std::optional stitchGroup = stitchGroupIfRepresentative();
    if (!stitchGroup)
        return AXObjectCache::rangeForNodeContents(*node);

    // |this| is a stitching of multiple objects, so we need to include all of their contents in the range.
    CheckedPtr cache = axObjectCache();
    if (RefPtr endNode = cache ? lastNonAriaHiddenNode(stitchGroup->members(), *cache) : nullptr) {
        if (std::optional range = makeSimpleRange(positionBeforeNode(*node), positionAfterNode(*endNode)))
            return range;
    }
    return AXObjectCache::rangeForNodeContents(*node);
}

HTMLTextFormControlElement* AccessibilityObject::nativeTextControl() const
{
    if (auto* textArea = dynamicDowncast<HTMLTextAreaElement>(node()))
        return textArea;

    auto* input = dynamicDowncast<HTMLInputElement>(node());
    return input && (input->isText() || input->isNumberField()) ? input : nullptr;
}

AXTextMarkerRange AccessibilityObject::textMarkerRange() const
{
    // A native text control's value lives in its shadow inner text element, so the host has no
    // children whose contents to take: simpleRange covers the control as a single replaced object,
    // which stringifies to an object replacement character rather than the value.
    if (RefPtr textControl = nativeTextControl()) {
        if (RefPtr innerText = textControl->innerTextElement()) {
            auto range = AXObjectCache::rangeForNodeContents(*innerText);
            // A value ending in a line break renders an empty final line, which
            // HTMLTextFormControlElement::setInnerTextValue gives a line box by appending a
            // placeholder <br>. That <br>'s newline is collapsed out by rendering and is not a
            // character of the value, so leave it out.
            if (is<HTMLBRElement>(innerText->lastChild()) && range.end.offset)
                --range.end.offset;
            // A control with no value has no text to point at, so leave it pointing at itself,
            // which is the only marker its callers can place in the document.
            if (range.start != range.end)
                return AXTextMarkerRange { std::optional { range } };
        }
    }
    return simpleRange();
}

Vector<BoundaryPoint> AccessibilityObject::previousLineStartBoundaryPoints(const VisiblePosition& startingPosition, const SimpleRange& targetRange, unsigned positionsToRetrieve) const
{
    Vector<BoundaryPoint> boundaryPoints(ReserveCapacityTag { }, positionsToRetrieve);

    std::optional<VisiblePosition> lastPosition = startingPosition;
    for (unsigned i = 0; i < positionsToRetrieve; i++) {
        auto currentPosition = *lastPosition;
        lastPosition = previousLineStartPositionInternal(currentPosition);
        // visibleCharacterRangeInternal asks for batches until one comes back empty, so a batch that
        // doesn't move backward would make it loop forever.
        if (!lastPosition || !is_lt(*lastPosition <=> currentPosition))
            break;

        auto boundaryPoint = makeBoundaryPoint(*lastPosition);
        if (!boundaryPoint || !contains(targetRange, *boundaryPoint))
            break;

        boundaryPoints.append(WTF::move(*boundaryPoint));
    }
    boundaryPoints.shrinkToFit();
    return boundaryPoints;
}

std::optional<BoundaryPoint> AccessibilityObject::lastBoundaryPointContainedInRect(const Vector<BoundaryPoint>& boundaryPoints, const BoundaryPoint& startBoundary, const FloatRect& rect, int leftIndex, int rightIndex, bool isFlippedWritingMode) const
{
    if (leftIndex > rightIndex || boundaryPoints.isEmpty())
        return std::nullopt;

    auto indexIsValid = [&] (int index) {
        return index >= 0 && static_cast<size_t>(index) < boundaryPoints.size();
    };
    auto boundaryPointContainedInRect = [&] (const BoundaryPoint& boundary) {
        return boundaryPointsContainedInRect(startBoundary, boundary, rect, isFlippedWritingMode);
    };

    int midIndex = std::midpoint(leftIndex, rightIndex);
    if (boundaryPointContainedInRect(borrow(boundaryPoints)[midIndex])) {
        // We have a match if `midIndex` boundary point is contained in the rect, but the one at `midIndex - 1` isn't.
        if (indexIsValid(midIndex - 1) && !boundaryPointContainedInRect(borrow(boundaryPoints)[midIndex - 1]))
            return boundaryPoints.at(midIndex);

        return lastBoundaryPointContainedInRect(boundaryPoints, startBoundary, rect, leftIndex, midIndex - 1, isFlippedWritingMode);
    }
    // And vice versa, we have a match if the `midIndex` boundary point is not contained in the rect, but the one at `midIndex + 1` is.
    if (indexIsValid(midIndex + 1) && boundaryPointContainedInRect(borrow(boundaryPoints)[midIndex + 1]))
        return boundaryPoints.at(midIndex + 1);

    return lastBoundaryPointContainedInRect(boundaryPoints, startBoundary, rect, midIndex + 1, rightIndex, isFlippedWritingMode);
}

NODELETE static IntPoint textStartPoint(const IntRect& rect, bool isFlippedWritingMode)
{
    if (!isFlippedWritingMode)
        return rect.minXMinYCorner();
    return rect.maxXMinYCorner();
}

NODELETE static IntPoint textEndPoint(const IntRect& rect, bool isFlippedWritingMode)
{
    if (!isFlippedWritingMode)
        return rect.maxXMaxYCorner();
    return rect.minXMaxYCorner();
}

bool AccessibilityObject::boundaryPointsContainedInRect(const BoundaryPoint& startBoundary, const BoundaryPoint& endBoundary, const FloatRect& rect, bool isFlippedWritingMode) const
{
    auto elementRect = boundsForRange({ startBoundary, endBoundary });
    return rect.contains(textEndPoint(elementRect, isFlippedWritingMode));
}

std::optional<SimpleRange> AccessibilityObject::visibleCharacterRangeInternal(SimpleRange& range, const FloatRect& contentRect, const IntRect& startingElementRect) const
{
    if (!contentRect.intersects(startingElementRect))
        return std::nullopt;

    auto elementRect = startingElementRect;
    auto startBoundary = range.start;
    auto endBoundary = range.end;

    const CheckedPtr style = this->style();
    bool isFlipped = style && style->writingMode().isBlockFlipped();
    // In vertical-rl writing-modes (e.g. some Japanese text), text lays out vertically from right-to-left, meaning the the start of the text
    // has a larger `x`-coordinate than the end.
    bool laysOutIntoNegativeX = isFlipped && style->writingMode().isVertical();

    // Origin isn't contained in visible rect, start moving forward by line.
    while (!contentRect.contains(textStartPoint(elementRect, isFlipped))) {
        auto currentPosition = VisiblePosition(makeContainerOffsetPosition(startBoundary));
        auto nextLinePosition = nextLineEndPosition(currentPosition);
        if (nextLinePosition == currentPosition) {
            // We tried to move to the next line end, but got the same position back. Break to avoid
            // looping infinitely. It would be better if we understood *why* nextLineEndPosition
            // is returning the same position, but do this for now. If you hit this assert, please
            // file a bug with steps to reproduce.
            AX_ASSERT_NOT_REACHED();
            break;
        }

        auto testStartBoundary = makeBoundaryPoint(nextLinePosition);
        if (!testStartBoundary || !contains(range, *testStartBoundary))
            break;

        // testStartBoundary is valid, so commit it and update the elementRect.
        startBoundary = *testStartBoundary;
        elementRect = boundsForRange(SimpleRange(startBoundary, range.end));
        if (elementRect.isEmpty() || (elementRect.x() < 0 && !laysOutIntoNegativeX) || elementRect.y() < 0)
            break;
    }

    bool didCorrectStartBoundary = false;
    // Sometimes we shrink one line too far -- check the previous line start to see if it's in bounds.
    auto previousLineStartPosition = previousLineStartPositionInternal(VisiblePosition(makeContainerOffsetPosition(startBoundary)));
    if (previousLineStartPosition) {
        if (auto previousLineStartBoundaryPoint = makeBoundaryPoint(*previousLineStartPosition)) {
            auto lineStartRect = boundsForRange(SimpleRange(*previousLineStartBoundaryPoint, range.end));
            if (previousLineStartBoundaryPoint->container.ptr() == startBoundary.container.ptr() && contentRect.contains(textStartPoint(lineStartRect, isFlipped))) {
                elementRect = lineStartRect;
                startBoundary = *previousLineStartBoundaryPoint;
                didCorrectStartBoundary = true;
            }
        }
    }

    if (!didCorrectStartBoundary) {
        // We iterated to a line-end position above. We must also check if the start of this line is in bounds.
        auto startBoundaryLineStartPosition = startOfLine(VisiblePosition(makeContainerOffsetPosition(startBoundary)));
        auto lineStartBoundaryPoint = makeBoundaryPoint(startBoundaryLineStartPosition);
        if (lineStartBoundaryPoint && lineStartBoundaryPoint->container.ptr() == startBoundary.container.ptr()) {
            auto lineStartRect = boundsForRange(SimpleRange(*lineStartBoundaryPoint, range.end));
            Ref lineStartContainer = lineStartBoundaryPoint->container;
            if (contentRect.contains(textStartPoint(lineStartRect, isFlipped))) {
                elementRect = lineStartRect;
                startBoundary = *lineStartBoundaryPoint;
            } else if (lineStartBoundaryPoint->offset < lineStartContainer->length()) {
                // Sometimes we're one character off from being in-bounds. Check for this too.
                lineStartBoundaryPoint->offset = lineStartBoundaryPoint->offset + 1;
                lineStartRect = boundsForRange(SimpleRange(*lineStartBoundaryPoint, range.end));
                lineStartBoundaryPoint->offset = lineStartBoundaryPoint->offset - 1;
                if (contentRect.contains(textStartPoint(lineStartRect, isFlipped))) {
                    elementRect = lineStartRect;
                    startBoundary = *lineStartBoundaryPoint;
                }
            }
        }
    }

    // Computing previous line start positions is cheap relative to computing boundsForRange, so compute the end boundary by
    // grabbing batches of lines and binary searching within them to minimize calls to boundsForRange.
    Vector<BoundaryPoint> boundaryPoints = { endBoundary };
    do {
        // If the first boundary point is contained in contentRect, then it's a match because we know everything in the last batch
        // of lines was not contained in contentRect.
        if (boundaryPointsContainedInRect(startBoundary, borrow(boundaryPoints)[0], contentRect, isFlipped)) {
            endBoundary = copy(boundaryPoints[0]);
            break;
        }

        auto lastBoundaryPoint = boundaryPoints.last();
        elementRect = boundsForRange({ startBoundary, lastBoundaryPoint });
        if (elementRect.isEmpty())
            break;
        // Otherwise if the last boundary point is contained in contentRect, then we know some boundary point in this batch is
        // our target end boundary point.
        if (contentRect.contains(textEndPoint(elementRect, isFlipped))) {
            endBoundary = lastBoundaryPointContainedInRect(boundaryPoints, startBoundary, contentRect, isFlipped).value_or(lastBoundaryPoint);
            break;
        }
        boundaryPoints = previousLineStartBoundaryPoints(VisiblePosition(makeContainerOffsetPosition(lastBoundaryPoint)), range, 64);
    } while (!boundaryPoints.isEmpty());

    // Sometimes we shrink one line too far. Check the next line end to see if it's in bounds.
    auto nextLineEndPosition = this->nextLineEndPosition(VisiblePosition(makeContainerOffsetPosition(endBoundary)));
    auto nextLineEndBoundaryPoint = makeBoundaryPoint(nextLineEndPosition);
    if (nextLineEndBoundaryPoint && nextLineEndBoundaryPoint->container.ptr() == endBoundary.container.ptr()) {
        auto lineEndRect = boundsForRange(SimpleRange(startBoundary, *nextLineEndBoundaryPoint));

        if (contentRect.contains(textEndPoint(lineEndRect, isFlipped)))
            endBoundary = *nextLineEndBoundaryPoint;
    }

    return { { startBoundary, endBoundary } };
}

std::optional<SimpleRange> AccessibilityObject::findTextRange(const Vector<String>& searchStrings, const SimpleRange& startRange, AccessibilitySearchTextDirection direction) const
{
    auto findRange = [this, &searchStrings, &direction] (const SimpleRange& referenceRange) -> std::optional<SimpleRange> {
        switch (direction) {
        case AccessibilitySearchTextDirection::Forward:
            return rangeOfStringClosestToRangeInDirection(referenceRange, AccessibilitySearchDirection::Next, searchStrings);
        case AccessibilitySearchTextDirection::Backward:
            return rangeOfStringClosestToRangeInDirection(referenceRange, AccessibilitySearchDirection::Previous, searchStrings);
        case AccessibilitySearchTextDirection::Closest: {
            std::optional foundAfter = rangeOfStringClosestToRangeInDirection(referenceRange, AccessibilitySearchDirection::Next, searchStrings);
            std::optional foundBefore = rangeOfStringClosestToRangeInDirection(referenceRange, AccessibilitySearchDirection::Previous, searchStrings);
            return rangeClosestToRange(referenceRange, WTF::move(foundAfter), WTF::move(foundBefore));
        }
        case AccessibilitySearchTextDirection::All: {
            // This function should never be called with the All variant, as we don't handle it properly at this time.
            ASSERT_NOT_REACHED();
            break;
        }
        }

        return std::nullopt;
    };

    std::optional found = findRange(startRange);
    while (found && *found == startRange) {
        // We must make progress in some direction (forward or backward) — callers do not expect the returned
        // range to be the same as the range given as a parameter, and could infinitely loop if this happens.
        // Loop until we have moved to a new range.

        // To achieve this, we slide the range to the next or previous node (depending on the direction).
        SimpleRange movedStartRange = startRange;
        if (direction == AccessibilitySearchTextDirection::Forward) {
            Ref currentNode = startRange.start.container.get();
            if (RefPtr nextNode = NodeTraversal::next(currentNode.get()))
                movedStartRange = { { *nextNode, 0 }, startRange.end };
            else
                break;
        } else if (direction == AccessibilitySearchTextDirection::Backward) {
            Ref currentNode = startRange.end.container.get();
            if (RefPtr previousNode = NodeTraversal::previous(currentNode.get())) {
                unsigned length = previousNode->isCharacterDataNode() ? previousNode->length() : previousNode->countChildNodes();
                movedStartRange = { startRange.start, { *previousNode, length } };
            } else
                break;
        } else {
            // For other directions, try advancing forward first, then backward if that fails.
            Ref startNode = startRange.start.container.get();
            if (RefPtr nextNode = NodeTraversal::next(startNode.get()))
                movedStartRange = { { *nextNode, 0 }, startRange.end };
            else {
                Ref endNode = startRange.end.container.get();
                if (RefPtr<Node> previousNode = NodeTraversal::previous(endNode.get())) {
                    unsigned length = previousNode->isCharacterDataNode() ? previousNode->length() : previousNode->countChildNodes();
                    movedStartRange = { startRange.start, { *previousNode, length } };
                } else
                    break;
            }
        }

        found = findRange(movedStartRange);
    }

    if (found) {
        // If the search started within a text control, ensure that the result is inside that element.
        if (element() && element()->isTextField()) {
            if (!found->startContainer().isShadowIncludingDescendantOf(element())
                || !found->endContainer().isShadowIncludingDescendantOf(element()))
                return std::nullopt;
        }
    }
    return found;
}

Vector<SimpleRange> AccessibilityObject::findTextRanges(const AccessibilitySearchTextCriteria& criteria) const
{
    std::optional<SimpleRange> range;
    if (criteria.start == AccessibilitySearchTextStartFrom::Selection)
        range = selectionRange();
    else
        range = simpleRange();
    if (!range)
        return { };

    if (criteria.start == AccessibilitySearchTextStartFrom::Begin)
        range->end = range->start;
    else if (criteria.start == AccessibilitySearchTextStartFrom::End)
        range->start = range->end;
    else if (criteria.direction == AccessibilitySearchTextDirection::Backward)
        range->start = range->end;
    else
        range->end = range->start;

    Vector<SimpleRange> result;
    switch (criteria.direction) {
    case AccessibilitySearchTextDirection::Forward:
    case AccessibilitySearchTextDirection::Backward:
    case AccessibilitySearchTextDirection::Closest:
        if (auto foundRange = findTextRange(criteria.searchStrings, *range, criteria.direction))
            result.append(*foundRange);
        break;
    case AccessibilitySearchTextDirection::All:
        auto appendFoundRanges = [&](AccessibilitySearchTextDirection direction) {
            for (std::optional foundRange = range; (foundRange = findTextRange(criteria.searchStrings, *foundRange, direction)); )
                result.append(*foundRange);
        };
        appendFoundRanges(AccessibilitySearchTextDirection::Forward);
        appendFoundRanges(AccessibilitySearchTextDirection::Backward);
        break;
    }
    return result;
}

struct TextOperationRange {
    SimpleRange scope;
    CharacterRange characterRange;
};

static std::optional<TextOperationRange> textOperationRangeFromRange(const SimpleRange& range)
{
    RefPtr<Element> rootEditableElement = protect(range.startContainer())->rootEditableElement();
    if (!rootEditableElement)
        return std::nullopt;

    auto scopeStart = firstPositionInNode(*rootEditableElement);
    auto scopeEnd = lastPositionInNode(*rootEditableElement);

    std::optional<SimpleRange> scope = makeSimpleRange(scopeStart, scopeEnd);
    if (!scope)
        return std::nullopt;

    return TextOperationRange { *scope, characterRange(*scope, range, { }) };
}

static SimpleRange rangeFromTextOperationRange(const TextOperationRange& textOperationRange)
{
    return resolveCharacterRange(textOperationRange.scope, textOperationRange.characterRange, { });
}

Vector<String> AccessibilityObject::performTextOperation(const AccessibilityTextOperation& operation)
{
    Vector<TextOperationRange> textOperationRanges(ReserveCapacityTag { }, operation.textRanges.size());

    Vector<String> result(ReserveCapacityTag { }, operation.textRanges.size());

    if (operation.textRanges.isEmpty())
        return result;

    RefPtr frame = this->frame();
    if (!frame)
        return result;

    size_t replacementStringsCount = operation.replacementStrings.size();
    bool useFirstReplacementStringForAllReplacements = (replacementStringsCount == 1);

    // Precompute character ranges with respect to their root editable element because
    // the SimpleRanges stored in AccessibilityTextOperation may be invalidated after
    // performing a replacement in the same editable element.
    for (const auto& range : borrow(operation.textRanges)) {
        auto textOperationRange = textOperationRangeFromRange(range);
        if (!textOperationRange) {
            AX_ASSERT_NOT_REACHED();
            return result;
        }

        textOperationRanges.append(*textOperationRange);
    }

    Borrow borrowedTextOperationRanges { textOperationRanges };
    for (size_t i = 0; i < borrowedTextOperationRanges->size(); ++i) {
        const auto& textOperationRange = borrowedTextOperationRanges[i];
        auto textRange = rangeFromTextOperationRange(textOperationRange);

        String replacementString;
        if (useFirstReplacementStringForAllReplacements)
            replacementString = copy(operation.replacementStrings[0]);
        else if (i < replacementStringsCount)
            replacementString = copy(operation.replacementStrings[i]);

        if (!protect(frame->selection())->setSelectedRange(textRange, Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes))
            continue;

        String text = plainText(textRange);
        bool replaceSelection = false;
        switch (operation.type) {
        case AccessibilityTextOperationType::Capitalize:
            replacementString = capitalize(text, nullAtom()); // FIXME: Needs locale to work correctly.
            replaceSelection = true;
            break;
        case AccessibilityTextOperationType::Uppercase:
            replacementString = text.convertToUppercaseWithoutLocale(); // FIXME: Needs locale to work correctly.
            replaceSelection = true;
            break;
        case AccessibilityTextOperationType::Lowercase:
            replacementString = text.convertToLowercaseWithoutLocale(); // FIXME: Needs locale to work correctly.
            replaceSelection = true;
            break;
        case AccessibilityTextOperationType::Replace: {
            replaceSelection = true;
            // When applying find and replace activities, we want to match the capitalization of the replaced text,
            // (unless we're replacing with an abbreviation.)
            if (text.length() > 0
                && replacementString.length() > 2
                && replacementString != replacementString.convertToUppercaseWithoutLocale()) {
                if (text[0] == u_toupper(text[0]))
                    replacementString = capitalize(replacementString, nullAtom()); // FIXME: Needs locale to work correctly.
                else
                    replacementString = replacementString.convertToLowercaseWithoutLocale(); // FIXME: Needs locale to work correctly.
            }
            break;
        }
        case AccessibilityTextOperationType::ReplacePreserveCase:
            replaceSelection = true;
            break;
        case AccessibilityTextOperationType::Select:
            break;
        }

        // A bit obvious, but worth noting the API contract for this method is that we should
        // return the replacement string when replacing, but the selected string if not.
        if (replaceSelection) {
            // Insert text instead of replacing when the selection length is zero, because replacements
            // aren't performed correctly in certain edge cases like at the the boundary between nodes
            // separated by spaces <p> foo <i>bar</i>[insert here] baz </p>.
            Ref editor = frame->editor();
            if (textOperationRange.characterRange.length)
                editor->replaceSelectionWithText(replacementString, Editor::SelectReplacement::Yes, operation.smartReplace == AccessibilityTextOperationSmartReplace::No ? Editor::SmartReplace::No : Editor::SmartReplace::Yes);
            else
                editor->insertText(replacementString, /* triggeringEvent */ nullptr);

            result.append(replacementString);
        } else
            result.append(text);
    }

    return result;
}

String AccessibilityObject::altText() const
{
    const auto& alt = getAttribute(altAttr);
    if (!alt.isNull()) {
        // Note that !isNull() is explicitly chosen over !isEmpty(), as alt="" is a meaningful value
        // and should be respected.
        return alt;
    }

    return altTextFromContent();
}

// Alternative text from 'content' only applies where that content is used: a pseudo-element's
// generated content, or an element replaced by a 'content' image.
String AccessibilityObject::altTextFromContent() const
{
    if (auto contentAlt = altTextFromStyle(); !contentAlt.isNull())
        return contentAlt;
    if (CheckedPtr image = dynamicDowncast<RenderImage>(renderer()); image && image->isGeneratedContent())
        return image->altText();
    return nullString();
}

String AccessibilityObject::altTextFromStyle() const
{
    CheckedPtr renderer = dynamicDowncast<RenderElement>(this->renderer());
    if (!renderer || !renderer->style().pseudoElementType())
        return nullString();
    return renderer->style().content().altText();
}

bool AccessibilityObject::isARIAInput(AccessibilityRole ariaRole)
{
    switch (ariaRole) {
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::RadioButton:
    case AccessibilityRole::SearchField:
    case AccessibilityRole::Switch:
    case AccessibilityRole::TextField:
        return true;
    default:
        return false;
    }
}

bool AccessibilityObject::isARIAControl(AccessibilityRole ariaRole)
{
    if (isARIAInput(ariaRole))
        return true;

    switch (ariaRole) {
    case AccessibilityRole::Button:
    case AccessibilityRole::ComboBox:
    case AccessibilityRole::ListBox:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::Slider:
    case AccessibilityRole::TextArea:
    case AccessibilityRole::ToggleButton:
        return true;
    default:
        return false;
    }
}

bool AccessibilityObject::supportsCheckedState() const
{
    auto role = this->role();
    if (hasTreeItemRole() || role == AccessibilityRole::ListBoxOption)
        return hasAttribute(aria_checkedAttr);

    return isCheckboxOrRadio()
    || role == AccessibilityRole::MenuItemCheckbox
    || role == AccessibilityRole::MenuItemRadio
    || role == AccessibilityRole::Switch
    || isToggleButton();
}

bool AccessibilityObject::isRangeControl() const
{
    switch (role()) {
    case AccessibilityRole::Meter:
    case AccessibilityRole::ProgressIndicator:
    case AccessibilityRole::Slider:
    case AccessibilityRole::ScrollBar:
    case AccessibilityRole::SpinButton:
        return true;
    case AccessibilityRole::Splitter:
        return canSetFocusAttribute();
    default:
        return false;
    }
}

static IntRect boundsForRects(const LayoutRect& rect1, const LayoutRect& rect2, const SimpleRange& dataRange)
{
    LayoutRect ourRect = rect1;
    ourRect.unite(rect2);

    // If the rectangle spans lines and contains multiple text characters, use the range's bounding box intead.
    if (rect1.maxY() != rect2.maxY() && characterCount(dataRange) > 1) {
        if (auto boundingBox = unionRect(RenderObject::absoluteTextRects(dataRange)); !boundingBox.isEmpty())
            ourRect = boundingBox;
    }

    return snappedIntRect(ourRect);
}

IntRect AccessibilityRenderObject::boundsForVisiblePositionRange(const VisiblePositionRange& visiblePositionRange) const
{
    if (visiblePositionRange.isNull())
        return IntRect();

    // Create a mutable VisiblePositionRange.
    VisiblePositionRange range(visiblePositionRange);
    LayoutRect rect1 = range.start.absoluteCaretBounds();
    LayoutRect rect2 = range.end.absoluteCaretBounds();

    // Readjust for position at the edge of a line. This is to exclude line rect that doesn't need to be accounted in the range bounds
    if (rect2.y() != rect1.y()) {
        VisiblePosition endOfFirstLine = endOfLine(range.start);
        if (range.start == endOfFirstLine) {
            range.start.setAffinity(Affinity::Downstream);
            rect1 = range.start.absoluteCaretBounds();
        }
        if (range.end == endOfFirstLine) {
            range.end.setAffinity(Affinity::Upstream);
            rect2 = range.end.absoluteCaretBounds();
        }
    }

    return boundsForRects(rect1, rect2, *makeSimpleRange(range));
}

IntRect AccessibilityObject::boundsForRange(const SimpleRange& range) const
{
    CheckedPtr cache = axObjectCache();
    if (!cache)
        return { };

    auto start = cache->startOrEndCharacterOffsetForRange(range, true);
    auto end = cache->startOrEndCharacterOffsetForRange(range, false);

    auto rect1 = cache->absoluteCaretBoundsForCharacterOffset(start);
    auto rect2 = cache->absoluteCaretBoundsForCharacterOffset(end);

    // Readjust for position at the edge of a line. This is to exclude line rect that doesn't need to be accounted in the range bounds.
    if (rect2.y() != rect1.y()) {
        auto endOfFirstLine = cache->endCharacterOffsetOfLine(start);
        if (start.isEqual(endOfFirstLine)) {
            start = cache->nextCharacterOffset(start, false);
            rect1 = cache->absoluteCaretBoundsForCharacterOffset(start);
        }
        if (end.isEqual(endOfFirstLine)) {
            end = cache->previousCharacterOffset(end, false);
            rect2 = cache->absoluteCaretBoundsForCharacterOffset(end);
        }
    }

    return boundsForRects(rect1, rect2, range);
}

IntPoint AccessibilityObject::linkClickPoint()
{
    AX_ASSERT(isLink());
    /* A link bounding rect can contain points that are not part of the link.
     For instance, a link that starts at the end of a line and finishes at the
     beginning of the next line will have a bounding rect that includes the
     entire two lines. In such a case, the middle point of the bounding rect
     may not belong to the link element and thus may not activate the link.
     Hence, return the middle point of the first character in the link if exists.
     */
    if (auto range = simpleRange()) {
        auto start = VisiblePosition { makeContainerOffsetPosition(range->start) };
        auto end = start.next();
        if (contains<ComposedTree>(*range, makeBoundaryPoint(end)))
            return { boundsForRange(*makeSimpleRange(start, end)).center() };
    }
    return clickPointFromElementRect();
}

IntPoint AccessibilityObject::clickPoint()
{
    // Headings are usually much wider than their textual content. If the mid point is used, often it can be wrong.
    if (isHeading()) {
        const auto& children = unignoredChildren();
        if (children.size() == 1)
            return copy(children.first())->clickPoint();
    }

    if (isLink())
        return linkClickPoint();

    // use the default position unless this is an editable web area, in which case we use the selection bounds.
    if (!isWebArea() || !canSetValueAttribute())
        return clickPointFromElementRect();

    return boundsForVisiblePositionRange(selection()).center();
}

IntPoint AccessibilityObject::clickPointFromElementRect() const
{
    return roundedIntPoint(elementRect().center());
}

IntRect AccessibilityObject::boundingBoxForQuads(RenderObject* obj, const Vector<FloatQuad>& quads)
{
    AX_ASSERT(obj);
    if (!obj)
        return IntRect();

    FloatRect result;
    for (const auto& quad : borrow(quads)) {
        FloatRect r = quad.enclosingBoundingBox();
        if (!r.isEmpty()) {
            if (obj->style().hasUsedAppearance())
                obj->theme().inflateRectForControlRenderer(downcast<RenderElement>(*obj), r);
            result.unite(r);
        }
    }
    return snappedIntRect(LayoutRect(result));
}

bool AccessibilityObject::press()
{
    // The presence of the actionElement will confirm whether we should even attempt a press.
    RefPtr actionElement = this->actionElement();
    if (!actionElement)
        return false;
    if (RefPtr frame = protect(actionElement->document())->frame())
        frame->loader().resetMultipleFormSubmissionProtection();

    // Hit test at this location to determine if there is a sub-node element that should act
    // as the target of the action.
    RefPtr<Element> hitTestElement;
    RefPtr document = this->document();
    if (document) {
        constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AccessibilityHitTest };
        HitTestResult hitTestResult { clickPoint() };
        document->hitTest(hitType, hitTestResult);
        if (RefPtr innerNode = hitTestResult.innerNode()) {
            if (RefPtr shadowHost = innerNode->shadowHost())
                hitTestElement = WTF::move(shadowHost);
            else if (RefPtr element = dynamicDowncast<Element>(*innerNode))
                hitTestElement = WTF::move(element);
            else
                hitTestElement = innerNode->parentElement();
        }
    }

    // Prefer the actionElement instead of this node, if the actionElement is inside this node.
    RefPtr pressElement = this->element();
    if (!pressElement || actionElement->isDescendantOf(*pressElement))
        pressElement = actionElement;

    AX_ASSERT(pressElement);
    // Prefer the hit test element, if it is inside the target element.
    if (hitTestElement && hitTestElement->isDescendantOf(*pressElement))
        pressElement = WTF::move(hitTestElement);

    UserGestureIndicator gestureIndicator(IsProcessingUserGesture::Yes, document.get());

    bool dispatchedEvent = false;
    bool dispatchedSimulatedTouch = false;
#if PLATFORM(IOS_FAMILY)
    if (hasTouchEventListener()) {
#if ENABLE(IOS_TOUCH_EVENTS)
        dispatchedSimulatedTouch = !!localMainFrame();
#endif
        dispatchedEvent = dispatchTouchEvent();
    }
#endif

    if (dispatchedEvent)
        return true;

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(*actionElement)) {
        if (RefPtr inputType = input->isDateField() || input->isDateTimeLocalField() ? input->inputType() : nullptr) {
            inputType->handleAccessibilityActivation();
            return true;
        }
    }

    // The simulated touch already dispatched pointerdown and pointerup, so like a tap, follow it with the
    // compatibility mouse events and a click, but not a second set of pointer events.
    std::optional<SimulatedClickWithoutPointerEventsScope> withoutPointerEventsScope;
    if (dispatchedSimulatedTouch)
        withoutPointerEventsScope.emplace();

    return pressElement->accessKeyAction(true) || pressElement->dispatchSimulatedClick(nullptr, SendMouseUpDownEvents);
}

bool AccessibilityObject::pressPreservingFocus()
{
    RefPtr document = this->document();
    RefPtr page = document ? document->page() : nullptr;
    WeakPtr cache = axObjectCache();
    if (!cache || !document || !page) {
        // Without a cache to suppress notifications through, or a document / page to reason about
        // focus within, there's nothing to preserve, so just perform the press.
        return press();
    }

    // The focus we want to preserve is the page's focused element, which need not live in the
    // action target's document. If it's in a remote (out-of-process) frame we can't reach it as an
    // Element at all. If it's in a different local frame, we can't cleanly suppress its notifications
    // from here (a cross-document focus change fires onFocusChange on both documents' caches). In
    // either case, fall back to a plain press, which may move focus to the target as it did before
    // this change.
    // FIXME: Preserve focus across frames (local *and* remote) too.
    auto& focusController = page->focusController();
    if (is<RemoteFrame>(focusController.focusedFrame()))
        return press();
    RefPtr focusedLocalFrame = focusController.localFocusedFrame();
    RefPtr originalFocusedElement = focusedLocalFrame ? focusedLocalFrame->document()->focusedElement() : nullptr;
    if (originalFocusedElement && &originalFocusedElement->document() != document.get())
        return press();

    RefPtr actionTarget = dynamicDowncast<Element>(node());
    cache->beginSuppressingFocusChange(actionTarget.get());
    bool result = press();

    if (!cache) {
        // press() can run author script that tears down the cache, in which case the WeakPtr is nulled
        // and there's nothing left to clean up.
        return result;
    }
    protect(cache)->endSuppressingFocusChange();

    if (!actionTarget || document->focusedElement() != actionTarget) {
        // Pressing didn't move focus, or author script moved it somewhere else (which we don't
        // want to overwrite).
        return result;
    }

    // Pressing the action target moved focus onto it. Restore focus to where it was (the original
    // element, or nothing if nothing was focused). We suppress that notification too, since as far
    // as assistive technology is concerned, focus never left where it was before the action.
    cache->beginSuppressingFocusChange(originalFocusedElement.get());
    if (originalFocusedElement)
        originalFocusedElement->focus({ .preventInputViewPresentation = true });
    else
        document->setFocusedElement(nullptr);

    if (!cache) {
        // focus() / setFocusedElement() can also run author script that tears down the cache.
        return result;
    }
    protect(cache)->endSuppressingFocusChange();

    // If focus didn't end up where we intended (e.g. author script disconnected the origin during
    // the press so it couldn't take focus back), surface the real focus now so assistive technology
    // moves to it, rather than being left pointed at the stale origin whose focus change we suppressed above.
    if (RefPtr currentFocusedElement = document->focusedElement(); currentFocusedElement && currentFocusedElement != originalFocusedElement)
        protect(cache)->onFocusChange(nullptr, currentFocusedElement.get());

    return result;
}

bool AccessibilityObject::performShowMenuAction()
{
#if ENABLE(CONTEXT_MENUS) && USE(ACCESSIBILITY_CONTEXT_MENUS)
    RefPtr page = this->page();
    if (!page)
        return false;

    RefPtr frameView = documentFrameView();
    if (!frameView)
        return false;

    RefPtr document = this->document();
    RefPtr frame = document ? document->frame() : nullptr;
    if (!frame)
        return false;

    UserGestureIndicator gestureIndicator(IsProcessingUserGesture::Yes, document.get());
    // Use the element's own frame rather than the main frame so that
    // sendContextMenuEvent (which does not dispatch to subframes) hit-tests
    // in the correct frame. This is necessary for elements inside iframes.
    auto point = frameView->contentsToWindow(roundedIntPoint(elementRect().center()));
    protect(page->contextMenuController())->showContextMenuAt(*frame, point);
    return true;
#else
    return false;
#endif // ENABLE(CONTEXT_MENUS) && USE(ACCESSIBILITY_CONTEXT_MENUS)
}

bool AccessibilityObject::dispatchTouchEvent()
{
#if ENABLE(IOS_TOUCH_EVENTS)
    if (RefPtr frame = localMainFrame()) {
        // The main frame's event handler expects a window point, and clickPoint() is in this object's own frame's contents.
        IntPoint location = clickPoint();
        if (RefPtr frameView = documentFrameView())
            location = frameView->contentsToWindow(location);
        return frame->eventHandler().dispatchSimulatedTouchEvent(location);
    }
#endif
    return false;
}

RefPtr<LocalFrame> AccessibilityObject::localMainFrame() const
{
    if (RefPtr page = this->page())
        return page->localMainFrame();
    return nullptr;
}

Document* AccessibilityObject::topDocument() const
{
    if (!document())
        return nullptr;
    return protect(document())->mainFrameDocument();
}

unsigned AccessibilityObject::ariaLevel() const
{
    return std::max(0, integralAttribute(aria_levelAttr));
}

unsigned AccessibilityObject::computedHeadingLevel() const
{
    if (RefPtr heading = dynamicDowncast<HTMLHeadingElement>(node()))
        return heading->level();
    return 0;
}

String AccessibilityObject::language() const
{
    const auto& lang = getAttribute(langAttr);
    if (!lang.isEmpty())
        return lang;

    if (isScrollArea() && !parentObject()) {
        // If this is the root, use the content language specified in the meta tag.
        if (RefPtr document = this->document())
            return document->contentLanguage();
    }

    // This object has no language of its own.
    return nullAtom();
}

VisiblePosition AccessibilityObject::visiblePositionForPoint(const IntPoint& point) const
{
    // Start from the root frame of this process. In a cross-site iframe's process, that's the iframe, since
    // the main frame's document isn't in this process.
    RefPtr document = this->document();
    RefPtr frame = document ? document->frame() : nullptr;
    RefPtr rootDocument = frame ? frame->rootFrame().document() : nullptr;
    CheckedPtr renderView = rootDocument ? rootDocument->renderView() : nullptr;
    if (!renderView)
        return VisiblePosition();

#if PLATFORM(MAC)
    CheckedRef frameView = renderView->frameView();
#endif

    RefPtr<Node> innerNode;

    // Locate the node containing the point
    // FIXME: Remove this loop and instead add HitTestRequest::Type::AllowVisibleChildFrameContentOnly to the hit test request type.
    LayoutPoint pointResult;
    while (1) {
        LayoutPoint pointToUse;
#if PLATFORM(MAC)
        pointToUse = AXObjectCache::mapScreenPointToContentsPoint(frameView.get(), point);
#else
        pointToUse = point;
#endif
        constexpr OptionSet hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active };
        HitTestResult result { pointToUse };
        protect(renderView->document())->hitTest(hitType, result);
        innerNode = result.innerNode();
        if (!innerNode)
            return VisiblePosition();

        CheckedPtr renderer = innerNode->renderer();
        if (!renderer)
            return VisiblePosition();

        pointResult = result.localPoint();

        // done if hit something other than a widget
        RefPtr renderWidget = dynamicDowncast<RenderWidget>(*renderer);
        if (!renderWidget)
            break;

        // descend into widget (FRAME, IFRAME, OBJECT...)
        RefPtr widget = renderWidget->widget();
        RefPtr frameView = dynamicDowncast<LocalFrameView>(widget);
        if (!frameView)
            break;
        RefPtr document = frameView->frame().document();
        if (!document)
            break;

        renderView = document->renderView();
#if PLATFORM(MAC)
        // FIXME: Can this be removed? This seems like a redundant assignment.
        frameView = downcast<LocalFrameView>(widget);
#endif
    }

    return protect(innerNode->renderer())->visiblePositionForPoint(pointResult, HitTestSource::User);
}

VisiblePositionRange AccessibilityObject::visiblePositionRangeForUnorderedPositions(const VisiblePosition& visiblePos1, const VisiblePosition& visiblePos2) const
{
    if (visiblePos1.isNull() || visiblePos2.isNull())
        return VisiblePositionRange();

    // If there's no common tree scope between positions, return early.
    if (!commonTreeScope(visiblePos1.deepEquivalent().deprecatedNode(), visiblePos2.deepEquivalent().deprecatedNode()))
        return VisiblePositionRange();

    VisiblePosition startPos;
    VisiblePosition endPos;
    bool alreadyInOrder;

    // upstream is ordered before downstream for the same position
    if (visiblePos1 == visiblePos2 && visiblePos2.affinity() == Affinity::Upstream)
        alreadyInOrder = false;

    // use selection order to see if the positions are in order
    else
        alreadyInOrder = VisibleSelection(visiblePos1, visiblePos2).isBaseFirst();

    if (alreadyInOrder) {
        startPos = visiblePos1;
        endPos = visiblePos2;
    } else {
        startPos = visiblePos2;
        endPos = visiblePos1;
    }

    return { startPos, endPos };
}

static VisiblePosition updateAXLineStartForVisiblePosition(const VisiblePosition& visiblePosition)
{
    // A line in the accessibility sense should include floating objects, such as aligned image, as part of a line.
    // So let's update the position to include that.
    VisiblePosition tempPosition;
    VisiblePosition startPosition = visiblePosition;
    while (true) {
        tempPosition = startPosition.previous();
        if (tempPosition.isNull() || tempPosition == startPosition) {
            // Without the tempPosition == startPosition check, we would loop infinitely.
            break;
        }
        Position p = tempPosition.deepEquivalent();
        CheckedPtr renderer = p.deprecatedNode()->renderer();
        if (!renderer || (renderer->isRenderBlock() && !p.deprecatedEditingOffset()))
            break;
        if (!RenderedPosition(tempPosition).isNull())
            break;
        startPosition = tempPosition;
    }

    return startPosition;
}

VisiblePositionRange AccessibilityObject::leftLineVisiblePositionRange(const VisiblePosition& visiblePos) const
{
    if (visiblePos.isNull())
        return VisiblePositionRange();

    // make a caret selection for the position before marker position (to make sure
    // we move off of a line start)
    VisiblePosition prevVisiblePos = visiblePos.previous();
    if (prevVisiblePos.isNull())
        return VisiblePositionRange();

    VisiblePosition startPosition = startOfLine(prevVisiblePos);

    // keep searching for a valid line start position. Unless the VisiblePosition is at the very beginning, there should
    // always be a valid line range. However, startOfLine will return null for position next to a floating object,
    // since floating object doesn't really belong to any line.
    // This check will reposition the marker before the floating object, to ensure we get a line start.
    if (startPosition.isNull()) {
        while (startPosition.isNull() && prevVisiblePos.isNotNull()) {
            auto previousPosition = prevVisiblePos;
            prevVisiblePos = prevVisiblePos.previous();
            if (prevVisiblePos == previousPosition) {
                // Without this break, we would loop infinitely.
                break;
            }
            startPosition = startOfLine(prevVisiblePos);
        }
    } else
        startPosition = updateAXLineStartForVisiblePosition(startPosition);

    return { startPosition, endOfLine(prevVisiblePos) };
}

VisiblePositionRange AccessibilityObject::rightLineVisiblePositionRange(const VisiblePosition& visiblePos) const
{
    if (visiblePos.isNull())
        return VisiblePositionRange();

    // make sure we move off of a line end
    VisiblePosition nextVisiblePos = visiblePos.next();
    if (nextVisiblePos.isNull())
        return VisiblePositionRange();

    VisiblePosition startPosition = startOfLine(nextVisiblePos);

    // fetch for a valid line start position
    if (startPosition.isNull()) {
        startPosition = visiblePos;
        nextVisiblePos = nextVisiblePos.next();
    } else
        startPosition = updateAXLineStartForVisiblePosition(startPosition);

    VisiblePosition endPosition = endOfLine(nextVisiblePos);

    // as long as the position hasn't reached the end of the doc, keep searching for a valid line end position
    // Unless the VisiblePosition is at the very end, there should always be a valid line range. However, endOfLine will
    // return null for position by a floating object, since floating object doesn't really belong to any line.
    // This check will reposition the marker after the floating object, to ensure we get a line end.
    while (endPosition.isNull() && nextVisiblePos.isNotNull()) {
        auto previousPosition = nextVisiblePos;
        nextVisiblePos = nextVisiblePos.next();
        if (nextVisiblePos == previousPosition) {
            // Without this break, we would loop infinitely.
            break;
        }
        endPosition = endOfLine(nextVisiblePos);
    }

    return { startPosition, endPosition };
}

// Text has the style of its parent here, so text in the same parent stays in one style range.
static const Style::ComputedStyle& styleForStyleRange(const RenderObject& renderer)
{
    if (is<RenderText>(renderer) && renderer.parent())
        return renderer.parent()->style();
    return renderer.style();
}

static VisiblePosition startOfStyleRange(const VisiblePosition& visiblePos)
{
    CheckedPtr renderer = visiblePos.deepEquivalent().deprecatedNode()->renderer();
    CheckedPtr startRenderer = renderer;
    CheckedPtr style = &styleForStyleRange(*renderer);

    // traverse backward by renderer to look for style change
    for (CheckedPtr r = renderer->previousInPreOrder(); r; r = r->previousInPreOrder()) {
        // skip non-leaf nodes
        if (r->firstChildSlow())
            continue;

        // stop at style change
        if (&styleForStyleRange(*r) != style.get())
            break;

        // remember match
        startRenderer = r;
    }

    return firstPositionInOrBeforeNode(protect(startRenderer->node()));
}

static VisiblePosition endOfStyleRange(const VisiblePosition& visiblePos)
{
    CheckedPtr renderer = visiblePos.deepEquivalent().deprecatedNode()->renderer();
    CheckedPtr endRenderer = renderer;
    const CheckedRef style = styleForStyleRange(*renderer);

    // traverse forward by renderer to look for style change
    for (CheckedPtr r = renderer->nextInPreOrder(); r; r = r->nextInPreOrder()) {
        // skip non-leaf nodes
        if (r->firstChildSlow())
            continue;

        // stop at style change
        if (&styleForStyleRange(*r) != style.ptr())
            break;

        // remember match
        endRenderer = r;
    }

    return lastPositionInOrAfterNode(protect(endRenderer->node()));
}

VisiblePositionRange AccessibilityObject::styleRangeForPosition(const VisiblePosition& visiblePos) const
{
    if (visiblePos.isNull())
        return { };

    return { startOfStyleRange(visiblePos), endOfStyleRange(visiblePos) };
}

// NOTE: Consider providing this utility method as AX API
VisiblePositionRange AccessibilityObject::visiblePositionRangeForRange(const CharacterRange& range) const
{
    if (range.location + range.length > getLengthForTextRange())
        return { };

    auto startPosition = visiblePositionForIndex(range.location);
    startPosition.setAffinity(Affinity::Downstream);
    return { startPosition, visiblePositionForIndex(range.location + range.length) };
}

std::optional<SimpleRange> AccessibilityObject::rangeForCharacterRange(const CharacterRange& range) const
{
    unsigned textLength = getLengthForTextRange();
    if (range.location + range.length > textLength)
        return std::nullopt;

    // Avoid setting selection to uneditable parent node in FrameSelection::setSelectedRange. See webkit.org/b/206093.
    if (!range.location && !range.length && !textLength)
        return std::nullopt;

    if (CheckedPtr cache = axObjectCache()) {
        auto start = cache->characterOffsetForIndex(range.location, this);
        auto end = cache->characterOffsetForIndex(range.location + range.length, this);
        return cache->rangeForUnorderedCharacterOffsets(start, end);
    }
    return std::nullopt;
}

VisiblePositionRange AccessibilityObject::lineRangeForPosition(const VisiblePosition& visiblePosition) const
{
    auto start = startOfLine(visiblePosition);
    if (start.isNull()) {
        // An out-of-flow (floated or positioned) replaced element generates no inline line
        // box, so startOfLine() is null and the caret has no line to read. Give it a line of
        // its own by selecting the element's node. Select the node itself, not its contents,
        // which are empty for a replaced element, so that reading the line emits the element's
        // object-replacement attachment.
        CheckedPtr renderer = this->renderer();
        if (RefPtr node = this->node(); node && renderer && isReplacedElement()
            && isRendererReplacedElement(renderer.get())
            && renderer->isFloatingOrOutOfFlowPositioned())
            return makeVisiblePositionRange(makeRangeSelectingNode(*node));
        return { };
    }

    // Walk forward to the first position that is no longer on this line. Start the search
    // one position back because with line-break: after-white-space, the start of the next line
    // could be the same offset with downstream affinity.
    auto end = visiblePosition;
    if (auto previous = visiblePosition.previous(); inSameLine(previous, visiblePosition))
        end = WTF::move(previous);
    while (end.isNotNull() && startOfLine(end) == start) {
        auto next = end.next();
        if (next == end) {
            // Without this break, we would loop infinitely.
            break;
        }

        if (!inSameBlock(next, visiblePosition)) {
            // A line that ends its block has no next line to run into, so this position is already in
            // whatever follows the block, and the newline between the two is synthesized to separate
            // them rather than being a line break that terminates this line. End the range at the
            // line. Reaching outside it would, for the last line of an editable element, hand out a
            // range that leaves the field and counts a character the field's text doesn't have.
            break;
        }

        if (stringForVisiblePositionRange({ end, next }).contains("\n"_s)) {
            // Return the range including the line break.
            return { start, next };
        }
        end = next;
    }

    if (end.isNotNull())
        return { start, end };

    // Fallback to the VisibleUnits endOfLine.
    return { start, endOfLine(visiblePosition) };
}

#if PLATFORM(MAC)
AXTextMarkerRange AccessibilityObject::selectedTextMarkerRange() const
{
    auto visibleRange = selectedVisiblePositionRange();
    if (visibleRange.isNull())
        return { };
    return { visibleRange };
}
#endif // PLATFORM(MAC)

bool AccessibilityObject::replacedNodeNeedsCharacter(Node& replacedNode)
{
    // we should always be given a rendered node and a replaced node, but be safe
    // replaced nodes are either attachments (widgets) or images
    if (!isRendererReplacedElement(protect(replacedNode.renderer())) || replacedNode.isTextNode())
        return false;

    // create an AX object, but skip it if it is not supposed to be seen
    if (CheckedPtr cache = protect(replacedNode.renderer()->document())->axObjectCache()) {
        if (RefPtr axObject = cache->getOrCreate(replacedNode))
            return !axObject->isIgnored();
    }

    return true;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
bool AccessibilityObject::isReplacedElementForTextEmission() const
{
    // This is the unignored half of replacedNodeNeedsCharacter, so that the AX-thread text walks
    // can apply the ignored check themselves: an ignored replaced element (e.g. a <legend>) emits
    // no U+FFFC, but its block boundaries still don't emit newlines.
    RefPtr node = this->node();
    return node && !node->isTextNode() && isRendererReplacedElement(protect(node->renderer()));
}

bool AccessibilityObject::isInUserAgentShadowTree() const
{
    RefPtr node = this->node();
    return node && node->isInUserAgentShadowTree();
}

bool AccessibilityObject::isInsideNativeTextControl() const
{
    RefPtr node = this->node();
    return node && is<HTMLTextFormControlElement>(node->shadowHost());
}
#endif // ENABLE(ACCESSIBILITY_ISOLATED_TREE)

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)

ModelPlayerAccessibilityChildren AccessibilityObject::modelElementChildren()
{
    RefPtr model = dynamicDowncast<HTMLModelElement>(node());
    if (!model)
        return { };

    return model->accessibilityChildren();
}

#endif

// Finds a RenderListItem parent given a node.
NODELETE static RenderListItem* renderListItemContainer(Node* node)
{
    for (; node; node = node->parentNode()) {
        if (auto* listItem = dynamicDowncast<RenderListItem>(node->renderer()))
            return listItem;
    }
    return nullptr;
}

// Returns the text representing a list marker taking into account the position of the text in the line of text.
static String lineStartListMarkerText(const RenderListItem* listItem, const VisiblePosition& startVisiblePosition, String&& markerText = { })
{
    if (!listItem)
        return { };

    if (markerText.isNull())
        markerText = listItem->markerText();
    if (markerText.isEmpty())
        return { };

    // Only include the list marker if the range includes the line start (where the marker would be), and is in the same line as the marker.
    if (!isStartOfLine(startVisiblePosition) || !inSameLine(startVisiblePosition, firstPositionInNode(protect(*listItem->element()))))
        return { };
    return WTF::move(markerText);
}

String AccessibilityObject::listMarkerTextForNodeAndPosition(Node* node, Position&& startPosition)
{
    CheckedPtr listItem = renderListItemContainer(node);
    if (!listItem)
        return { };
    // Creating a VisiblePosition and determining its relationship to a line of text can be expensive.
    // Thus perform that determination only if we have some text to return.
    auto markerText = listItem->markerText();
    if (markerText.isEmpty())
        return { };
    return lineStartListMarkerText(listItem.get(), startPosition, WTF::move(markerText));
}

String AccessibilityObject::textContentPrefixFromListMarker() const
{
    // The code below creates a VisiblePosition, which is very expensive. Only do this if there's
    // any chance we're actually associated with a list marker.
    if (!renderListItemContainer(node()))
        return { };

    // Get the attributed string for range (0, 1) and then delete the last character,
    // in order to extract the list marker that was added as a prefix to the text content.
    std::optional<SimpleRange> firstCharacterRange = rangeForCharacterRange({ 0, 1 });
    if (firstCharacterRange) {
        String firstCharacterText = AXTextMarkerRange { firstCharacterRange }.toString();
        if (firstCharacterText.length() > 1)
            return firstCharacterText.left(firstCharacterText.length() - 1);
    }
    return { };
}

bool AccessibilityObject::shouldCacheStringValue() const
{
    if (!isStaticText()) {
        // Quick non-virtual exit path (this only checks m_role — renderer() is virtual).
        return true;
    }

    CheckedPtr renderer = this->renderer();
    if (!renderer || !is<RenderText>(*renderer))
        return true;
    // Only consider RenderTexts for now.

    if (renderer->isAnonymous()) {
        auto* parent = renderer ? renderer->parent() : nullptr;
        if (is<PseudoElement>(parent ? parent->element() : nullptr)) {
            // RenderTexts descending from pseudo-elements (e.g. ::before) have no text runs,
            // and thus we must cache the string value.
            return true;
        }
    }

    if (CheckedPtr containingBlock = renderer->containingBlock()) {
        // Check for ::first-letter, which would require some special handling to serve off the main-thread
        // that we don't have right now.
        if (containingBlock->style().hasPseudoStyle(PseudoElementType::FirstLetter))
            return true;
        if (containingBlock->isAnonymous()) {
            containingBlock = containingBlock->containingBlock();
            return containingBlock && containingBlock->style().hasPseudoStyle(PseudoElementType::FirstLetter);
        }
    }
    // Getting to the end means we can avoid caching string value.
    return false;
}

String AccessibilityObject::stringForVisiblePositionRange(const VisiblePositionRange& visiblePositionRange)
{
    auto range = makeSimpleRange(visiblePositionRange);
    if (!range)
        return { };

    StringBuilder builder;
    TextIterator it = textIteratorIgnoringFullSizeKana(*range);
    for (; !it.atEnd(); it.advance()) {
        // non-zero length means textual node, zero length means replaced node (AKA "attachments" in AX)
        if (it.text().length()) {
            // Add a textual representation for list marker text.
            builder.append(lineStartListMarkerText(protect(renderListItemContainer(it.node())), visiblePositionRange.start));
            it.appendTextToStringBuilder(builder);
        } else {
            // locate the node and starting offset for this replaced range
            if (replacedNodeNeedsCharacter(protect(*it.node())))
                builder.append(objectReplacementCharacter);
        }
    }
    return builder.toString();
}

VisiblePosition AccessibilityObject::nextLineEndPosition(const VisiblePosition& startPosition) const
{
    if (startPosition.isNull())
        return { };

    // Move to the next position to ensure we move off a line end.
    auto nextPosition = startPosition.next();
    if (nextPosition.isNull())
        return { };

    auto lineEndPosition = endOfLine(nextPosition);
    // As long as the position hasn't reached the end of the document, keep searching for a valid line
    // end position. Skip past null positions, as there are cases like when the position is next to a
    // floating object that'll return null for end of line. Also, in certain scenarios, like when one
    // position is editable and the other isn't (e.g. in mixed-contenteditable-visible-character-range-hang.html),
    // we may end up back at the same position we started at. This is never valid, so keep moving forward
    // trying to find the next line end.
    while ((lineEndPosition.isNull() || lineEndPosition == startPosition) && nextPosition.isNotNull()) {
        auto previousPosition = nextPosition;
        nextPosition = nextPosition.next();
        if (nextPosition == previousPosition) {
            // Without this break, we would loop infinitely.
            break;
        }
        lineEndPosition = endOfLine(nextPosition);
    }
    return lineEndPosition;
}

std::optional<VisiblePosition> AccessibilityObject::previousLineStartPositionInternal(const VisiblePosition& visiblePosition) const
{
    if (visiblePosition.isNull())
        return std::nullopt;

    // Make sure we move off of a line start.
    auto previousVisiblePosition = visiblePosition.previous();
    if (previousVisiblePosition.isNull())
        return std::nullopt;

    auto startPosition = startOfLine(previousVisiblePosition);
    // As long as the position hasn't reached the beginning of the document, keep searching for a valid line start position.
    // Skip null positions (e.g. next to a floating object) and positions that aren't before the one we started from, which
    // startOfLine returns when a line's leftmost leaf box isn't its first content in DOM order (bidi text, or a line that
    // starts with ruby).
    auto isPreviousLineStart = [&](const VisiblePosition& position) {
        return position.isNotNull() && is_lt(position <=> visiblePosition);
    };
    if (!isPreviousLineStart(startPosition)) {
        while (!isPreviousLineStart(startPosition) && previousVisiblePosition.isNotNull()) {
            auto previousPosition = previousVisiblePosition;
            previousVisiblePosition = previousVisiblePosition.previous();
            if (previousVisiblePosition == previousPosition) {
                // Without this break, we would loop infinitely.
                break;
            }
            startPosition = startOfLine(previousVisiblePosition);
        }
        if (!isPreviousLineStart(startPosition))
            return std::nullopt;
    } else
        startPosition = updateAXLineStartForVisiblePosition(startPosition);

    return startPosition;
}

bool AccessibilityObject::isVisited() const
{
    if (!isLink()) {
        // Note that this isLink() check is necessary in addition to the Style::ComputedStyle::isLink() check below, as multiple
        // renderers can share the same style, e.g. RenderTexts within a link take their parent's (the link) style.
        return false;
    }

    CheckedPtr style = this->style();
    if (!style || !style->isLink())
        return false;
    return style->insideLink() == InsideLink::InsideVisited;
}

// If you call node->hasEditableStyle() since that will return true if an ancestor is editable.
// This only returns true if this is the element that actually has the contentEditable attribute set.
bool AccessibilityObject::hasContentEditableAttributeSet() const
{
    RefPtr element = this->element();
    return element && contentEditableAttributeIsEnabled(*element);
}

bool AccessibilityObject::dependsOnTextUnderElement() const
{
    switch (role()) {
    case AccessibilityRole::PopUpButton:
        // Native popup buttons should not use their descendant's text as a title. That value is retrieved through stringValue().
        if (hasElementName(ElementName::HTML_select))
            break;
        [[fallthrough]];
    case AccessibilityRole::Summary:
    case AccessibilityRole::Button:
    case AccessibilityRole::ToggleButton:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::ListBoxOption:
#if !PLATFORM(COCOA)
    // macOS does not expect native <li> elements to expose label information, it only expects leaf node elements to do that.
    case AccessibilityRole::ListItem:
#endif
    case AccessibilityRole::MenuItem:
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
    case AccessibilityRole::RadioButton:
    case AccessibilityRole::Switch:
    case AccessibilityRole::Tab:
        return true;
    default:
        break;
    }

    // If it's focusable but it's not content editable or a known control type, then it will appear to
    // the user as a single atomic object, so we should use its text as the default title.
    if (isHeading() || isLink())
        return true;

    return isOutput();
}

bool AccessibilityObject::supportsReadOnly() const
{
    auto role = this->role();
    return role == AccessibilityRole::Checkbox
        || role == AccessibilityRole::ComboBox
        || role == AccessibilityRole::Grid
        || role == AccessibilityRole::GridCell
        || role == AccessibilityRole::ListBox
        || role == AccessibilityRole::MenuItemCheckbox
        || role == AccessibilityRole::MenuItemRadio
        || role == AccessibilityRole::RadioGroup
        || role == AccessibilityRole::SearchField
        || role == AccessibilityRole::Slider
        || role == AccessibilityRole::SpinButton
        || role == AccessibilityRole::Switch
        || role == AccessibilityRole::TextField
        || role == AccessibilityRole::TreeGrid
        || isColumnHeader()
        || isRowHeader()
        || isSecureField();
}

String AccessibilityObject::readOnlyValue() const
{
    bool hasReadOnlyAttribute = hasAttribute(aria_readonlyAttr);
    if (!hasReadOnlyAttribute && isTableCell()) {
        // ARIA 1.1 requires user agents to propagate the grid's aria-readonly value to all
        // gridcell elements if the property is not present on the gridcell element itself.
        if (RefPtr parent = dynamicDowncast<AccessibilityObject>(parentTable()))
            return parent->readOnlyValue();
    }

    if (!hasReadOnlyAttribute)
        return ariaRoleAttribute() != AccessibilityRole::Unknown && supportsReadOnly() ? "false"_s : String();

    return getAttribute(aria_readonlyAttr).string().convertToASCIILowercase();
}

String AccessibilityObject::explicitAutoCompleteValue() const
{
    const AtomString& autoComplete = getAttribute(aria_autocompleteAttr);
    if (equalLettersIgnoringASCIICase(autoComplete, "inline"_s)
        || equalLettersIgnoringASCIICase(autoComplete, "list"_s)
        || equalLettersIgnoringASCIICase(autoComplete, "both"_s))
        return autoComplete;

    return { };
}

bool AccessibilityObject::contentEditableAttributeIsEnabled(Element& element)
{
    const AtomString& contentEditableValue = element.attributeWithoutSynchronization(contenteditableAttr);
    if (contentEditableValue.isNull())
        return false;

    if (auto* htmlElement = dynamicDowncast<HTMLElement>(&element)) {
        if (htmlElement->isTextControlInnerTextElement())
            return false;
    }

    // All of "true", "plaintext-only", (both case-insensitive) and the empty string count as true for accessibility.
    // This needs to be consistent with contentEditableType(const AtomString&) from HTMLElement.cpp.
    return contentEditableValue.isEmpty() || equalLettersIgnoringASCIICase(contentEditableValue, "true"_s) || equalLettersIgnoringASCIICase(contentEditableValue, "plaintext-only"_s);
}

// How many lines |laterPosition| sits below |earlierPosition|. Answers nothing when they are on
// lines of different blocks, whose line boxes can't be reached from one another.
static std::optional<int> lineCountBetween(const VisiblePosition& earlierPosition, const VisiblePosition& laterPosition)
{
    auto earlierLineBox = RenderedPosition(earlierPosition).lineBox();
    auto laterLineBox = RenderedPosition(laterPosition).lineBox();
    if (!earlierLineBox || !laterLineBox)
        return std::nullopt;
    if (earlierLineBox == laterLineBox)
        return 0;

    int lineCount = 0;
    for (auto lineBox = laterLineBox; lineBox; lineBox = lineBox->previous()) {
        ++lineCount;
        if (lineBox->previous() == earlierLineBox)
            return lineCount;
    }
    return std::nullopt;
}

int AccessibilityObject::lineForPosition(const VisiblePosition& visiblePos) const
{
    if (visiblePos.isNull() || !node())
        return -1;

    // If the position is not in the same editable region as this AX object, return -1.
    RefPtr containerNode = visiblePos.deepEquivalent().containerNode();
    if (!containerNode->isShadowIncludingInclusiveAncestorOf(node()) && !node()->isShadowIncludingInclusiveAncestorOf(containerNode.get()))
        return -1;

    int lineCount = 0;
    VisiblePosition currentVisiblePos = visiblePos;
    VisiblePosition savedVisiblePos;

    // move up until we get to the top
    // FIXME: This only takes us to the top of the rootEditableElement, not the top of the
    // top document.
    while (true) {
        savedVisiblePos = currentVisiblePos;
        currentVisiblePos = previousLinePosition(currentVisiblePos, 0, EditableType::AXRole);
        if (currentVisiblePos.isNull() || inSameLine(currentVisiblePos, savedVisiblePos))
            break;
        // Count lines rather than steps, because one step can cross more than one. The start of a
        // line following an inline replaced element is the very same VisiblePosition as the one
        // after that element, so it resolves onto the element's line:
        //   ABCDE
        //   [img]
        //   |FGHIJ
        // Stepping up from "FGHIJ" lands on the image's line, skipping the line "F" is on.
        // A step into another block counts as the one line it moved.
        lineCount += lineCountBetween(currentVisiblePos, savedVisiblePos).value_or(1);
    }

    return lineCount;
}

// NOTE: Consider providing this utility method as AX API
CharacterRange AccessibilityObject::plainTextRangeForVisiblePositionRange(const VisiblePositionRange& positionRange) const
{
    int index1 = index(positionRange.start);
    int index2 = index(positionRange.end);
    if (index1 < 0 || index2 < 0 || index1 > index2)
        return { };

    return CharacterRange(index1, index2 - index1);
}

// The composed character range in the text associated with this accessibility object that
// is specified by the given screen coordinates. This parameterized attribute returns the
// complete range of characters (including surrogate pairs of multi-byte glyphs) at the given
// screen coordinates.
// NOTE: This varies from AppKit when the point is below the last line. AppKit returns an
// an error in that case. We return textControl->text().length(), 1. Does this matter?
CharacterRange AccessibilityObject::characterRangeForPoint(const IntPoint& point) const
{
    int i = index(visiblePositionForPoint(point));
    if (i < 0)
        return { };
    return { static_cast<uint64_t>(i), 1 };
}

// Given a character index, the range of text associated with this accessibility object
// over which the style in effect at that character index applies.
CharacterRange AccessibilityObject::doAXStyleRangeForIndex(unsigned index) const
{
    VisiblePositionRange range = styleRangeForPosition(visiblePositionForIndex(index, false));
    return plainTextRangeForVisiblePositionRange(range);
}

// Given an indexed character, the line number of the text associated with this accessibility
// object that contains the character. The index one past the last character is accepted too: that
// is where the caret sits at the end of a field, and it is a position AXInsertionPointLineNumber
// already answers for.
unsigned AccessibilityObject::doAXLineForIndex(unsigned index)
{
    return lineForPosition(visiblePositionForIndex(index, /* lastIndexOK */ true));
}

void AccessibilityObject::updateBackingStore()
{
    if (!axObjectCache())
        return;

    // Updating the layout may delete this object.
    RefPtr<AccessibilityObject> protectedThis(this);
    if (RefPtr document = this->document()) {
        if (!Accessibility::inRenderTreeOrStyleUpdate(*document))
            document->updateLayoutIgnorePendingStylesheets();
    }

    if (CheckedPtr cache = axObjectCache())
        cache->performDeferredCacheUpdate(ForceLayout::Yes);

    updateChildrenIfNecessary();
}

const AccessibilityScrollView* AccessibilityObject::ancestorAccessibilityScrollView(bool includeSelf) const
{
    return downcast<AccessibilityScrollView>(Accessibility::findAncestor<AccessibilityObject>(*this, includeSelf, [] (const auto& object) {
        return is<AccessibilityScrollView>(object);
    }));
}

#if PLATFORM(COCOA)
RetainPtr<RemoteAXObjectRef> AccessibilityObject::remoteParent() const
{
    RefPtr document = this->document();
    RefPtr frame = document ? document->frame() : nullptr;
    return frame ? frame->loader().client().accessibilityRemoteObject() : nullptr;
}
#endif

IntPoint AccessibilityObject::remoteFrameOffset() const
{
#if PLATFORM(COCOA)
    RefPtr document = this->document();
    RefPtr frame = document ? document->frame() : nullptr;
    return frame ? frame->loader().client().accessibilityRemoteFrameOffset() : IntPoint();
#else
    return IntPoint();
#endif
}

Document* AccessibilityObject::document() const
{
    RefPtr frameView = documentFrameView();
    if (!frameView)
        return nullptr;

    return frameView->frame().document();
}

Page* AccessibilityObject::page() const
{
    RefPtr document = this->document();
    if (!document)
        return nullptr;
    return document->page();
}

LocalFrameView* AccessibilityObject::documentFrameView() const
{
    RefPtr<const AccessibilityObject> object = this;
    while (object) {
        // Ascend until we find an ancestor with a valid renderer or node, from which we can
        // actually get a frameview.
        if (RefPtr axRenderObject = dynamicDowncast<AccessibilityRenderObject>(*object)) {
            if (axRenderObject->renderer() || axRenderObject->node()) {
                object = axRenderObject;
                break;
            }
        } else if (RefPtr axNodeObject = dynamicDowncast<AccessibilityNodeObject>(*object); axNodeObject && axNodeObject->node()) {
            object = axNodeObject;
            break;
        }
        object = object->parentObject();
    }
    return object ? object->documentFrameView() : nullptr;
}

void AccessibilityObject::updateChildrenIfNecessary()
{
    if (!childrenInitialized()) {
        // Enable the cache in case we end up adding a lot of children, we don't want to recompute axIsIgnored each time.
        AXAttributeCacheScope enableCache(protect(axObjectCache()));

        // setIsIgnoredFromParentDataForChild() derives each child's data from ours when we have any.
        // Compute and set it now so each child doesn't repeat unnecessary work.
        bool didSetIsIgnoredFromParentData = m_isIgnoredFromParentData.isNull();
        if (didSetIsIgnoredFromParentData)
            setIsIgnoredFromParentData(computeIsIgnoredFromParentData());

        addChildren();

        if (didSetIsIgnoredFromParentData)
            clearIsIgnoredFromParentData();
    }
}

void AccessibilityObject::clearChildren()
{
    // Some objects have weak pointers to their parents and those associations need to be detached.
    auto children = std::exchange(m_children, { });
    for (Ref child : borrow(children))
        child->detachFromParent();

    m_childrenInitialized = false;
}

AccessibilityObject* AccessibilityObject::anchorElementForNode(Node& node)
{
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return nullptr;

    CheckedPtr cache = protect(renderer->document())->axObjectCache();
    RefPtr axObject = cache ? cache->getOrCreate(node) : nullptr;
    RefPtr anchor = axObject ? axObject->anchorElement() : nullptr;
    return anchor ? cache->getOrCreate(*anchor) : nullptr;
}

AccessibilityObject* AccessibilityObject::headingElementForNode(Node* node)
{
    if (!node)
        return nullptr;

    CheckedPtr renderObject = node->renderer();
    if (!renderObject)
        return nullptr;

    RefPtr axObject = protect(protect(renderObject->document())->axObjectCache())->getOrCreate(*node);

    return Accessibility::findAncestor<AccessibilityObject>(*axObject, true, [] (const AccessibilityObject& object) {
        return object.role() == AccessibilityRole::Heading;
    });
}

AXCoreObject::AccessibilityChildrenVector AccessibilityObject::disclosedRows()
{
    AccessibilityChildrenVector result;

    for (const auto& obj : unignoredChildren()) {
        // Add tree items as the rows.
        if (obj->role() == AccessibilityRole::TreeItem)
            result.append(obj);
        // If it's not a tree item, then descend into the group to find more tree items.
        else
            result.appendVector(obj->ariaTreeRows());
    }

    return result;
}

String AccessibilityObject::localizedActionVerb() const
{
#if !PLATFORM(IOS_FAMILY)
    // FIXME: Need to add verbs for select elements.
    static NeverDestroyed<const String> buttonAction(AXButtonActionVerb());
    static NeverDestroyed<const String> textFieldAction(AXTextFieldActionVerb());
    static NeverDestroyed<const String> radioButtonAction(AXRadioButtonActionVerb());
    static NeverDestroyed<const String> checkedCheckboxAction(AXCheckedCheckboxActionVerb());
    static NeverDestroyed<const String> uncheckedCheckboxAction(AXUncheckedCheckboxActionVerb());
    static NeverDestroyed<const String> linkAction(AXLinkActionVerb());
    static NeverDestroyed<const String> menuListAction(AXMenuListActionVerb());
    static NeverDestroyed<const String> menuListPopupAction(AXMenuListPopupActionVerb());
    static NeverDestroyed<const String> listItemAction(AXListItemActionVerb());

    switch (role()) {
    case AccessibilityRole::Button:
    case AccessibilityRole::ToggleButton:
        return buttonAction;
    case AccessibilityRole::TextField:
    case AccessibilityRole::TextArea:
        return textFieldAction;
    case AccessibilityRole::RadioButton:
        return radioButtonAction;
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::Switch:
        return isChecked() ? checkedCheckboxAction : uncheckedCheckboxAction;
    case AccessibilityRole::Link:
        return linkAction;
    case AccessibilityRole::PopUpButton:
        return menuListAction;
    case AccessibilityRole::MenuListPopup:
        return menuListPopupAction;
    case AccessibilityRole::ListItem:
        return listItemAction;
    default:
        return nullAtom();
    }
#else
    return nullAtom();
#endif
}

String AccessibilityObject::actionVerb() const
{
#if !PLATFORM(IOS_FAMILY)
    // FIXME: Need to add verbs for select elements.
    switch (role()) {
    case AccessibilityRole::Button:
    case AccessibilityRole::ToggleButton:
        return "press"_s;
    case AccessibilityRole::TextField:
    case AccessibilityRole::TextArea:
        return "activate"_s;
    case AccessibilityRole::RadioButton:
        return "select"_s;
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::Switch:
        return isChecked() ? "uncheck"_s : "check"_s;
    case AccessibilityRole::Link:
        return "jump"_s;
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::MenuListPopup:
    case AccessibilityRole::ListItem:
        return "select"_s;
    default:
        break;
    }
#endif
    return { };
}

RefPtr<AXCoreObject> AccessibilityObject::formOwnerObject() const
{
    if (CheckedPtr cache = axObjectCache()) {
        RefPtr element = this->element();
        return cache->formOwnerObject(element.get());
    }

    return nullptr;
}

// What an author explicitly noted is the invalid status of the element (e.g. via aria-invalid).
String AccessibilityObject::explicitInvalidStatus() const
{
    static NeverDestroyed<String> grammarValue = "grammar"_s;
    static NeverDestroyed<String> falseValue = "false"_s;
    static NeverDestroyed<String> spellingValue = "spelling"_s;
    static NeverDestroyed<String> trueValue = "true"_s;
    static NeverDestroyed<String> undefinedValue = "undefined"_s;

    // aria-invalid can return false (default), grammar, spelling, or true.
    auto ariaInvalid = getAttributeTrimmed(aria_invalidAttr);
    if (ariaInvalid.isEmpty())
        return { };

    // If "false" or "undefined" [sic, string value], return "false".
    if (ariaInvalid == falseValue || ariaInvalid == undefinedValue)
        return falseValue;
    // Besides true/false/undefined, the only tokens defined by WAI-ARIA 1.0...
    // ...for @aria-invalid are "grammar" and "spelling".
    if (ariaInvalid == grammarValue)
        return grammarValue;
    if (ariaInvalid == spellingValue)
        return spellingValue;
    // Any other non empty string should be treated as "true".
    return trueValue;
}

String AccessibilityObject::invalidStatusIncludingInferred() const
{
    static NeverDestroyed<String> falseValue = "false"_s;
    static NeverDestroyed<String> trueValue = "true"_s;

    auto explicitStatus = explicitInvalidStatus();
    if (!explicitStatus.isEmpty() && explicitStatus != falseValue)
        return explicitStatus;

    // HTML constraint validation, which the author opted into with required, type or pattern.
    if (explicitStatus.isEmpty()) {
        auto* htmlElement = dynamicDowncast<HTMLElement>(this->node());
        if (RefPtr validatedFormListedElement = htmlElement ? htmlElement->asValidatedFormListedElement() : nullptr) {
            // "willValidate" is true if the element is able to be validated.
            if (validatedFormListedElement->willValidate() && !validatedFormListedElement->isValidFormControlElement()) {
                // Being empty is the one kind of invalid that is not yet a statement about this page, since it
                // is true of every required field from first paint. A value that is present but wrong, or one
                // the page rejected itself through setCustomValidity, is the author saying something really is
                // wrong, so those count straight away. Waiting for the user to work on the form or try to
                // submit it is what :user-invalid does, and this is the same bit it is built on.
                bool invalidOnlyBecauseEmpty = validatedFormListedElement->valueMissing() && !validatedFormListedElement->customError();
                RefPtr document = this->document();
                if (!invalidOnlyBecauseEmpty || !document || !document->settings().accessibilityFormErrorDetectionEnabled()
                    || validatedFormListedElement->wasInteractedWithSinceLastFormSubmitEvent())
                    return trueValue;
            }
        }
    }

    if (RefPtr element = this->element()) {
        // Trust our field error-detection more than the author keeping their aria-invalid
        // state up-to-date (this staleness was observed on a popular flight booking webpage).
        if (CheckedPtr cache = axObjectCache(); cache && cache->fieldHasDetectedError(*element))
            return trueValue;
    }

    return falseValue;
}

AccessibilityCurrentState AccessibilityObject::currentState() const
{
    // aria-current can return false (default), true, page, step, location, date or time.
    auto currentStateValue = getAttributeTrimmed(aria_currentAttr);

    // If "false", empty, or missing, return false state.
    if (currentStateValue.isEmpty() || currentStateValue == "false"_s)
        return AccessibilityCurrentState::False;

    if (currentStateValue == "page"_s)
        return AccessibilityCurrentState::Page;
    if (currentStateValue == "step"_s)
        return AccessibilityCurrentState::Step;
    if (currentStateValue == "location"_s)
        return AccessibilityCurrentState::Location;
    if (currentStateValue == "date"_s)
        return AccessibilityCurrentState::Date;
    if (currentStateValue == "time"_s)
        return AccessibilityCurrentState::Time;

    // Any value not included in the list of allowed values should be treated as "true".
    return AccessibilityCurrentState::True;
}

bool AccessibilityObject::isModalDescendant(Node& modalNode) const
{
    auto* node = this->node();
    // ARIA 1.1 aria-modal, indicates whether an element is modal when displayed.
    // For the decendants of the modal object, they should also be considered as aria-modal=true.
    // Determine descendancy by iterating the composed tree which inherently accounts for shadow roots and slots.
    for (auto* ancestor = node; ancestor; ancestor = ancestor->parentInComposedTree()) {
        if (ancestor == &modalNode)
            return true;
    }
    return false;
}

bool AccessibilityObject::isModalNode() const
{
    if (CheckedPtr cache = axObjectCache())
        return node() && cache->modalNode() == node();

    return false;
}


static CheckedPtr<RenderObject> nearestRendererFromNode(Node& node)
{
    CheckedPtr renderer = node.renderer();
    for (RefPtr ancestor = &node; ancestor && !renderer; ancestor = composedParentIgnoringDocumentFragments(*ancestor))
        renderer = ancestor->renderer();

    return renderer;
}

NODELETE static int zIndexFromRenderer(RenderObject* renderer)
{
    for (auto* layer = renderer->enclosingLayer(); layer; layer = layer->parent()) {
        if (int zIndex = layer->zIndex())
            return zIndex;
    }

    return 0;
}

bool AccessibilityObject::ignoredFromModalPresence() const
{
    if (isMockObject()) {
        // Mock objects, like slider thumbs and spin buttons, have no node, so they're outside a modal when their parent is.
        RefPtr parent = parentObject();
        return parent && parent->ignoredFromModalPresence();
    }

    // We shouldn't ignore the top node.
    if (!node() || !node()->parentNode())
        return false;

    CheckedPtr cache = axObjectCache();
    if (!cache)
        return false;

    // modalNode is the current displayed modal dialog.
    RefPtr modalNode = cache->modalNode();
    if (!modalNode)
        return false;

    // We only want to ignore the objects within the same frame as the modal dialog.
    if (protect(modalNode->document())->frame() != this->frame())
        return false;

    // Some objects might be outside of a modal, but are linked to elements inside of it. Don't ignore those.
    for (RefPtr ancestor = this; ancestor; ancestor = ancestor->parentObject()) {
        for (auto& controller : ancestor->controllers()) {
            if (downcast<AccessibilityObject>(controller.get()).isModalDescendant(*modalNode))
                return false;
        }

        for (auto& activeDescendant : ancestor->activeDescendantOfObjects()) {
            if (downcast<AccessibilityObject>(activeDescendant.get()).isModalDescendant(*modalNode))
                return false;
        }
    }

    // If this element has a higher z-index than the active modal, also don't ignore it.
    if (CheckedPtr renderer = this->rendererOrNearestAncestor()) {
        if (CheckedPtr modalRenderer = nearestRendererFromNode(*modalNode)) {
            int thisZIndex = zIndexFromRenderer(renderer.get());
            int modalZIndex = zIndexFromRenderer(modalRenderer.get());
            if (thisZIndex > modalZIndex)
                return false;
        }
    }

    return !isModalDescendant(*modalNode);
}

bool AccessibilityObject::hasAttribute(const QualifiedName& attribute) const
{
    RefPtr element = this->element();
    if (!element)
        return false;

    if (element->hasAttributeWithoutSynchronization(attribute))
        return true;

    if (CheckedPtr defaultARIA = element->customElementDefaultARIAIfExists()) {
        // We do not want to use CustomElementDefaultARIA::hasAttribute here, as it returns true
        // even if the author has set the attribute to null (e.g. this.internals.ariaValueNow = null),
        // which should be treated the same as removing the attribute.
        return !defaultARIA->valueForAttribute(*element, attribute).isNull();
    }

    return false;
}

const AtomString& AccessibilityObject::getAttribute(const QualifiedName& attribute) const
{
    RefPtr element = this->element();
    return element ? element->attributeWithDefaultARIA(attribute) : nullAtom();
}

String AccessibilityObject::getAttributeTrimmed(const QualifiedName& attribute) const
{
    const auto& rawValue = getAttribute(attribute);
    if (rawValue.isEmpty())
        return { };
    auto value = rawValue.string();
    return value.trim(isASCIIWhitespace).simplifyWhiteSpace(isASCIIWhitespace);
}

bool AccessibilityObject::replaceTextInRange(const String& replacementString, const CharacterRange& range)
{
    // If this is being called on the web area, redirect it to be on the body, which will have a renderer associated with it.
    if (RefPtr document = dynamicDowncast<Document>(node())) {
        if (RefPtr bodyObject = protect(axObjectCache())->getOrCreate(protect(document->body())))
            return bodyObject->replaceTextInRange(replacementString, range);
        return false;
    }

    // FIXME: This checks node() is an Element, but below we assume that means renderer()->node() is an element.
    if (!renderer() || !is<Element>(node()))
        return false;

    Ref element = downcast<Element>(*renderer()->node());

    // We should use the editor's insertText to mimic typing into the field.
    // Also only do this when the field is in editing mode.
    Ref frame = renderer()->frame();
    if (element->shouldUseInputMethod()) {
        // Don't clamp to getLengthForTextRange() here. It reports the value of a text control, and
        // an editing host need not be one: a design-mode body carries no contenteditable attribute,
        // so it measures as empty and every index would collapse to 0. visiblePositionForIndex()
        // already lands an index past the end of the content at the end of it, so the only bound
        // needed is the one the call itself can represent.
        constexpr uint64_t maxIndex = std::numeric_limits<int>::max();
        uint64_t startIndex = std::min<uint64_t>(range.location, maxIndex);
        uint64_t endIndex = startIndex + std::min<uint64_t>(range.length, maxIndex - startIndex);

        auto start = visiblePositionForIndex(static_cast<int>(startIndex));
        std::optional insertionRange = makeSimpleRange(start, endIndex == startIndex ? start : visiblePositionForIndex(static_cast<int>(endIndex)));
        if (!insertionRange)
            return false;

        return replaceTextInRange(replacementString, *insertionRange);
    }

    // On Cocoa, text that AX clients insert in password fields reaches this code path, since password fields don't use input methods.
    if (RefPtr textControl = dynamicDowncast<HTMLTextFormControlElement>(element)) {
        // setRangeText() takes the end of the range, not its length. It clamps both to the length of the value.
        unsigned start = clampTo<unsigned>(range.location);
        unsigned end = clampTo<unsigned>(range.location + std::min(range.length, std::numeric_limits<uint64_t>::max() - range.location));
        return !textControl->setRangeText(replacementString, start, end, emptyString()).hasException();
    }

    return false;
}

bool AccessibilityObject::replaceTextInRange(const String& replacementString, const SimpleRange& range)
{
    if (!isEditablePosition(makeDeprecatedLegacyPosition(range.start)) || !isEditablePosition(makeDeprecatedLegacyPosition(range.end)))
        return false;

    RefPtr frame = range.start.document().frame();
    if (!frame)
        return false;

    // Fail if the selection can't be set, otherwise the wrong text would be replaced.
    if (!protect(frame->selection())->setSelectedRange(range, Affinity::Downstream, FrameSelection::ShouldCloseTyping::Yes))
        return false;

    protect(frame->editor())->replaceSelectionWithText(replacementString, Editor::SelectReplacement::No, Editor::SmartReplace::No);
    return true;
}

bool AccessibilityObject::insertText(const String& text)
{
    AXTRACE(makeString("AccessibilityObject::insertText text = "_s, text));

    if (!renderer())
        return false;

    RefPtr element = dynamicDowncast<Element>(node());
    if (!element)
        return false;

    // Only try to insert text if the field is in editing mode (excluding secure fields, which we do still want to try to insert into).
    if (!isSecureField() && !element->shouldUseInputMethod())
        return false;

    // Use Editor::insertText to mimic typing into the field.
    Ref editor = protect(protect(renderer())->frame())->editor();
    return editor->insertText(text, nullptr);
}

using ARIARoleMap = HashMap<String, AccessibilityRole, ASCIICaseInsensitiveHash>;
using ARIAReverseRoleMap = HashMap<int, String>;

static ARIARoleMap* gAriaRoleMap = nullptr;
static ARIAReverseRoleMap* gAriaReverseRoleMap = nullptr;

struct RoleEntry {
    String ariaRole;
    AccessibilityRole webcoreRole;
};

static void initializeAriaRoleMap()
{
    if (gAriaRoleMap)
        return;
    AX_ASSERT(!gAriaReverseRoleMap);

    const std::array roles {
        RoleEntry { "alert"_s, AccessibilityRole::ApplicationAlert },
        RoleEntry { "alertdialog"_s, AccessibilityRole::ApplicationAlertDialog },
        RoleEntry { "application"_s, AccessibilityRole::WebApplication },
        RoleEntry { "article"_s, AccessibilityRole::DocumentArticle },
        RoleEntry { "banner"_s, AccessibilityRole::LandmarkBanner },
        RoleEntry { "blockquote"_s, AccessibilityRole::Blockquote },
        RoleEntry { "button"_s, AccessibilityRole::Button },
        RoleEntry { "caption"_s, AccessibilityRole::Caption },
        RoleEntry { "code"_s, AccessibilityRole::Code },
        RoleEntry { "checkbox"_s, AccessibilityRole::Checkbox },
        RoleEntry { "complementary"_s, AccessibilityRole::LandmarkComplementary },
        RoleEntry { "contentinfo"_s, AccessibilityRole::LandmarkContentInfo },
        RoleEntry { "deletion"_s, AccessibilityRole::Deletion },
        RoleEntry { "dialog"_s, AccessibilityRole::ApplicationDialog },
        RoleEntry { "directory"_s, AccessibilityRole::Directory },
        // The 'doc-*' roles are defined the ARIA DPUB mobile: https://www.w3.org/TR/dpub-aam-1.0
        // Editor's draft is currently at https://w3c.github.io/dpub-aam
        RoleEntry { "doc-abstract"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-acknowledgments"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-afterword"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-appendix"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-backlink"_s, AccessibilityRole::Link },
        RoleEntry { "doc-biblioentry"_s, AccessibilityRole::ListItem },
        RoleEntry { "doc-bibliography"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-biblioref"_s, AccessibilityRole::Link },
        RoleEntry { "doc-chapter"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-colophon"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-conclusion"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-cover"_s, AccessibilityRole::Image },
        RoleEntry { "doc-credit"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-credits"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-dedication"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-endnote"_s, AccessibilityRole::ListItem },
        RoleEntry { "doc-endnotes"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-epigraph"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-epilogue"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-errata"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-example"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-footnote"_s, AccessibilityRole::Footnote },
        RoleEntry { "doc-foreword"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-glossary"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-glossref"_s, AccessibilityRole::Link },
        RoleEntry { "doc-index"_s, AccessibilityRole::LandmarkNavigation },
        RoleEntry { "doc-introduction"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-noteref"_s, AccessibilityRole::Link },
        RoleEntry { "doc-notice"_s, AccessibilityRole::DocumentNote },
        RoleEntry { "doc-pagebreak"_s, AccessibilityRole::Splitter },
        RoleEntry { "doc-pagelist"_s, AccessibilityRole::LandmarkNavigation },
        RoleEntry { "doc-part"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-preface"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-prologue"_s, AccessibilityRole::LandmarkDocRegion },
        RoleEntry { "doc-pullquote"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-qna"_s, AccessibilityRole::TextGroup },
        RoleEntry { "doc-subtitle"_s, AccessibilityRole::Heading },
        RoleEntry { "doc-tip"_s, AccessibilityRole::DocumentNote },
        RoleEntry { "doc-toc"_s, AccessibilityRole::LandmarkNavigation },
        RoleEntry { "emphasis"_s, AccessibilityRole::Emphasis },
        RoleEntry { "figure"_s, AccessibilityRole::Figure },
        RoleEntry { "generic"_s, AccessibilityRole::Generic },
        // The mappings for 'graphics-*' roles are defined in this spec: https://w3c.github.io/graphics-aam/
        RoleEntry { "graphics-document"_s, AccessibilityRole::GraphicsDocument },
        RoleEntry { "graphics-object"_s, AccessibilityRole::GraphicsObject },
        RoleEntry { "graphics-symbol"_s, AccessibilityRole::GraphicsSymbol },
        RoleEntry { "grid"_s, AccessibilityRole::Grid },
        RoleEntry { "gridcell"_s, AccessibilityRole::GridCell },
        RoleEntry { "table"_s, AccessibilityRole::Table },
        RoleEntry { "cell"_s, AccessibilityRole::Cell },
        RoleEntry { "columnheader"_s, AccessibilityRole::ColumnHeader },
        RoleEntry { "combobox"_s, AccessibilityRole::ComboBox },
        RoleEntry { "definition"_s, AccessibilityRole::Definition },
        RoleEntry { "document"_s, AccessibilityRole::Document },
        RoleEntry { "feed"_s, AccessibilityRole::Feed },
        RoleEntry { "form"_s, AccessibilityRole::Form },
        RoleEntry { "rowheader"_s, AccessibilityRole::RowHeader },
        RoleEntry { "group"_s, AccessibilityRole::Group },
        RoleEntry { "heading"_s, AccessibilityRole::Heading },
        // The "image" role is synonymous with the "img" role. https://w3c.github.io/aria/#image
        RoleEntry { "image"_s, AccessibilityRole::Image },
        RoleEntry { "img"_s, AccessibilityRole::Image },
        RoleEntry { "insertion"_s, AccessibilityRole::Insertion },
        RoleEntry { "link"_s, AccessibilityRole::Link },
        RoleEntry { "list"_s, AccessibilityRole::List },
        RoleEntry { "listitem"_s, AccessibilityRole::ListItem },
        RoleEntry { "listbox"_s, AccessibilityRole::ListBox },
        RoleEntry { "log"_s, AccessibilityRole::ApplicationLog },
        RoleEntry { "main"_s, AccessibilityRole::LandmarkMain },
        RoleEntry { "marquee"_s, AccessibilityRole::ApplicationMarquee },
        RoleEntry { "math"_s, AccessibilityRole::DocumentMath },
        RoleEntry { "mark"_s, AccessibilityRole::Mark },
        RoleEntry { "menu"_s, AccessibilityRole::Menu },
        RoleEntry { "menubar"_s, AccessibilityRole::MenuBar },
        RoleEntry { "menuitem"_s, AccessibilityRole::MenuItem },
        RoleEntry { "menuitemcheckbox"_s, AccessibilityRole::MenuItemCheckbox },
        RoleEntry { "menuitemradio"_s, AccessibilityRole::MenuItemRadio },
        RoleEntry { "meter"_s, AccessibilityRole::Meter },
        RoleEntry { "none"_s, AccessibilityRole::Presentational },
        RoleEntry { "note"_s, AccessibilityRole::DocumentNote },
        RoleEntry { "navigation"_s, AccessibilityRole::LandmarkNavigation },
        RoleEntry { "option"_s, AccessibilityRole::ListBoxOption },
        RoleEntry { "paragraph"_s, AccessibilityRole::Paragraph },
        RoleEntry { "presentation"_s, AccessibilityRole::Presentational },
        RoleEntry { "progressbar"_s, AccessibilityRole::ProgressIndicator },
        RoleEntry { "radio"_s, AccessibilityRole::RadioButton },
        RoleEntry { "radiogroup"_s, AccessibilityRole::RadioGroup },
        RoleEntry { "region"_s, AccessibilityRole::LandmarkRegion },
        RoleEntry { "row"_s, AccessibilityRole::Row },
        RoleEntry { "rowgroup"_s, AccessibilityRole::RowGroup },
        RoleEntry { "scrollbar"_s, AccessibilityRole::ScrollBar },
        RoleEntry { "search"_s, AccessibilityRole::LandmarkSearch },
        RoleEntry { "searchbox"_s, AccessibilityRole::SearchField },
        RoleEntry { "sectionfooter"_s, AccessibilityRole::SectionFooter },
        RoleEntry { "sectionheader"_s, AccessibilityRole::SectionHeader },
        RoleEntry { "separator"_s, AccessibilityRole::Splitter },
        RoleEntry { "slider"_s, AccessibilityRole::Slider },
        RoleEntry { "spinbutton"_s, AccessibilityRole::SpinButton },
        RoleEntry { "status"_s, AccessibilityRole::ApplicationStatus },
        RoleEntry { "subscript"_s, AccessibilityRole::Subscript },
        RoleEntry { "suggestion"_s, AccessibilityRole::Suggestion },
        RoleEntry { "superscript"_s, AccessibilityRole::Superscript },
        RoleEntry { "strong"_s, AccessibilityRole::Strong },
        RoleEntry { "switch"_s, AccessibilityRole::Switch },
        RoleEntry { "tab"_s, AccessibilityRole::Tab },
        RoleEntry { "tablist"_s, AccessibilityRole::TabList },
        RoleEntry { "tabpanel"_s, AccessibilityRole::TabPanel },
        RoleEntry { "text"_s, AccessibilityRole::StaticText },
        RoleEntry { "textbox"_s, AccessibilityRole::TextField },
        RoleEntry { "term"_s, AccessibilityRole::Term },
        RoleEntry { "time"_s, AccessibilityRole::Time },
        RoleEntry { "timer"_s, AccessibilityRole::ApplicationTimer },
        RoleEntry { "toolbar"_s, AccessibilityRole::Toolbar },
        RoleEntry { "tooltip"_s, AccessibilityRole::UserInterfaceTooltip },
        RoleEntry { "tree"_s, AccessibilityRole::Tree },
        RoleEntry { "treegrid"_s, AccessibilityRole::TreeGrid },
        RoleEntry { "treeitem"_s, AccessibilityRole::TreeItem }
    };

    gAriaRoleMap = new ARIARoleMap;
    gAriaReverseRoleMap = new ARIAReverseRoleMap;
    size_t roleLength = std::size(roles);
    for (size_t i = 0; i < roleLength; ++i) {
        gAriaRoleMap->set(roles[i].ariaRole, roles[i].webcoreRole);
        gAriaReverseRoleMap->set(std::to_underlying(roles[i].webcoreRole), roles[i].ariaRole);
    }

    // Create specific synonyms for the computedRole which is used in WPT tests and the accessibility inspector.
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::DateTime), "textbox"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::TextArea), "textbox"_s);

    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::DescriptionListDetail), "definition"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::DescriptionListTerm), "term"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::Details), "group"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::Image), "image"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::ListBoxOption), "option"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::MenuListOption), "option"_s);
    gAriaReverseRoleMap->set(std::to_underlying(AccessibilityRole::Presentational), "none"_s);
}

static ARIARoleMap& ariaRoleMap()
{
    initializeAriaRoleMap();
    return *gAriaRoleMap;
}

static ARIAReverseRoleMap& reverseAriaRoleMap()
{
    initializeAriaRoleMap();
    return *gAriaReverseRoleMap;
}

AccessibilityRole AccessibilityObject::ariaRoleToWebCoreRole(const String& value)
{
    return ariaRoleToWebCoreRole(value, [] (const AccessibilityRole&) {
        return false;
    });
}

AccessibilityRole AccessibilityObject::ariaRoleToWebCoreRole(const String& value, NOESCAPE const Function<bool(const AccessibilityRole&)>& skipRole)
{
    if (value.isNull() || value.isEmpty())
        return AccessibilityRole::Unknown;
    auto simplifiedValue = value.simplifyWhiteSpace(isASCIIWhitespace);
    for (auto roleName : StringView(simplifiedValue).split(' ')) {
        AccessibilityRole role = ariaRoleMap().get<ASCIICaseInsensitiveStringViewHashTranslator>(roleName);
        if (skipRole(role))
            continue;

        if (std::to_underlying(role))
            return role;
    }
    return AccessibilityRole::Unknown;
}

String AccessibilityObject::computedRoleString() const
{
    // Elements that aren't rendered (display: none, or inside display: none) or are visibility: hidden have no role.
    // Image map areas and the options of a select are never rendered but are exposed through their image or select.
    if (RefPtr element = this->element()) {
        CheckedPtr renderer = element->renderer();
        bool isExposedWithoutRenderer = is<HTMLAreaElement>(*element) || is<HTMLOptionElement>(*element) || is<HTMLOptGroupElement>(*element);
        bool isHidden = renderer ? isVisibilityHidden(*renderer) : !isExposedWithoutRenderer && !element->hasDisplayContents() && isIgnored();
        if (isHidden)
            return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::Presentational));
    }

    // We only finalize some roles, like a list without markers, after adding children, so add them now.
    const_cast<AccessibilityObject*>(this)->updateChildrenIfNecessary();

    // FIXME: Need a few special cases that aren't in the RoleMap: option, etc. http://webkit.org/b/128296
    auto role = this->role();

    if (role == AccessibilityRole::Image && isIgnored())
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::Presentational));

    // We do compute a role string for block elements with author-provided roles.
    if (ariaRoleAttribute() == AccessibilityRole::TextGroup || role == AccessibilityRole::Footnote)
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::Group));

    // We do not compute a role string for generic block elements with user-agent assigned roles.
    if (role == AccessibilityRole::TextGroup)
        return emptyString();

    if (role == AccessibilityRole::HorizontalRule)
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::Splitter));

    if (role == AccessibilityRole::PopUpButton || role == AccessibilityRole::ToggleButton)
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::Button));

    if (role == AccessibilityRole::LandmarkDocRegion)
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::LandmarkRegion));

    if (isColumnHeader())
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::ColumnHeader));

    if (isRowHeader())
        return reverseAriaRoleMap().get(std::to_underlying(AccessibilityRole::RowHeader));

    return reverseAriaRoleMap().get(std::to_underlying(role));
}

void AccessibilityObject::updateRole()
{
    auto previousRole = m_role;
    recomputeAriaRole();
    m_role = determineAccessibilityRole();
    if (previousRole != m_role) {
        if (CheckedPtr cache = axObjectCache())
            cache->handleRoleChanged(*this, previousRole);
    }
}

#if !PLATFORM(MAC)
String AccessibilityObject::subrolePlatformString() const
{
    return String();
}
#endif

String AccessibilityObject::embeddedImageDescription() const
{
    CheckedPtr renderImage = dynamicDowncast<RenderImage>(renderer());
    if (!renderImage)
        return { };

    return renderImage->accessibilityDescription();
}

FloatSize AccessibilityObject::imageDataSize() const
{
    CheckedPtr renderImage = dynamicDowncast<RenderImage>(renderer());
    if (!renderImage)
        return { };
    auto drawableImage = renderImage->drawableImageForAccessibility();
    if (!drawableImage)
        return { };
    return drawableImage->descriptor.concreteObjectSize.size();
}

RefPtr<SharedBuffer> AccessibilityObject::imageData(const AXImageDataParameters& parameters) const
{
    CheckedPtr renderImage = dynamicDowncast<RenderImage>(renderer());
    if (!renderImage)
        return nullptr;

    auto drawableImage = renderImage->drawableImageForAccessibility();
    if (!drawableImage || !protect(drawableImage->image)->hasSomethingToDraw())
        return nullptr;

    auto imageSize = drawableImage->descriptor.concreteObjectSize.size();
    if (imageSize.isEmpty())
        return nullptr;

    // Determine the resize dimensions.
    float targetWidth = parameters.resizeWidth ? parameters.resizeWidth : imageSize.width();
    float targetHeight = parameters.resizeHeight ? parameters.resizeHeight : imageSize.height();

    // Clamp to a maximum of maxDimension x maxDimension pixels, preserving aspect ratio.
    constexpr float maxPixelArea = AXImageDataParameters::maxDimension * AXImageDataParameters::maxDimension;
    float pixelArea = targetWidth * targetHeight;
    if (pixelArea > maxPixelArea) {
        float scale = std::sqrt(maxPixelArea / pixelArea);
        targetWidth = std::floor(targetWidth * scale);
        targetHeight = std::floor(targetHeight * scale);
    }

    FloatSize bufferSize(targetWidth, targetHeight);
    auto imageBuffer = ImageBuffer::create(bufferSize, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1.0f, ColorSpace::SRGB(), PixelFormat::BGRA8);
    if (!imageBuffer)
        return nullptr;

    // Draw the source image scaled into the buffer.
    protect(drawableImage->image)->draw(imageBuffer->context(), drawableImage->descriptor, FloatRect({ }, bufferSize), FloatRect({ }, imageSize));

    // Determine the extraction rect from subrect parameters or full image.
    IntRect extractionRect;
    if (parameters.width && parameters.height)
        extractionRect = IntRect(parameters.left, parameters.top, parameters.width, parameters.height);
    else
        extractionRect = IntRect(IntPoint(), IntSize(targetWidth, targetHeight));

    // Extract pixels as unpremultiplied RGBA8.
    PixelBufferFormat format { AlphaPremultiplication::Unpremultiplied, PixelFormat::RGBA8, ColorSpace::SRGB() };
    auto pixelBuffer = imageBuffer->getPixelBuffer(format, extractionRect);
    if (!pixelBuffer)
        return nullptr;

    std::span<const uint8_t> bytes = pixelBuffer->bytes();
    return SharedBuffer::create(bytes);
}

bool AccessibilityObject::isLoaded() const
{
    RefPtr document = this->document();
    return document && !document->parser();
}

CheckedPtr<RenderObject> AccessibilityObject::rendererOrNearestAncestor() const
{
    RefPtr node = this->node();
    return node ? nearestRendererFromNode(*node) : nullptr;
}

const Style::ComputedStyle* AccessibilityObject::style() const
{
    if (auto* renderer = this->renderer()) {
        if (auto* renderText = dynamicDowncast<RenderText>(*renderer)) {
            // Trying to get the style from a RenderText that has no parent (e.g. because it hasn't been
            // set yet, or it was destroyed as part of an in-progress render-tree update) will cause a
            // crash because RenderTexts get their style from their parent.
            // Non-inherited properties like the background color come from the parent.
            if (!renderText->parent())
                return nullptr;
            // Text in a display: contents element has inherited properties of its own and no parent box of its own.
            if (renderText->inheritsStyleFromDisplayContentsParent())
                return &renderText->style();
            return &renderText->parent()->style();
        }
        return &renderer->style();
    }

    RefPtr element = this->element();
    return element ? safeStyleFrom(*element) : nullptr;
}

bool AccessibilityObject::isValueAutofillAvailable() const
{
    if (!isNativeTextControl())
        return false;

    RefPtr input = dynamicDowncast<HTMLInputElement>(node());
    return input && (input->autofillAvailable() || input->autofillButtonType() != AutoFillButtonType::None);
}

AutoFillButtonType AccessibilityObject::valueAutofillButtonType() const
{
    if (!isValueAutofillAvailable())
        return AutoFillButtonType::None;

    return downcast<HTMLInputElement>(*this->node()).autofillButtonType();
}

bool AccessibilityObject::isSelected() const
{
    if (!renderer() && !node())
        return false;

    if (equalLettersIgnoringASCIICase(getAttribute(aria_selectedAttr), "true"_s))
        return true;

    if (isTabItem() && isTabItemSelected())
        return true;

    if (RefPtr option = dynamicDowncast<HTMLOptionElement>(node())) {
        // Non-base-appearance select options are handled by AccessibilityMenuListOption
        // or AccessibilityListBoxOption, so only base-appearance options reach here.
        return option->selected();
    }

#if USE(ATSPI)
    // ATSPI reports the focused or active menu item as selected, and announces it with a selected state change
    // when it gets focus. ARIA menu items have no selected state otherwise, so other platforms don't do this.
    if (isMenuItem()) {
        if (isFocused())
            return true;
        WeakPtr parent = parentObjectUnignored();
        return parent && parent->activeDescendant() == this;
    }
#endif // USE(ATSPI)

    return false;
}

String AccessibilityObject::selectedOptionCheckmark() const
{
    // Options in a base-appearance select render a ::checkmark, which the UA stylesheet hides unless the option is selected.
    RefPtr option = dynamicDowncast<HTMLOptionElement>(node());
    CheckedPtr renderer = option ? option->renderer() : nullptr;
    CheckedPtr checkmark = renderer ? renderer->pseudoElementRenderer(PseudoElementType::Checkmark).get() : nullptr;
    if (!checkmark || checkmark->usedStyle().visibility() != UsedVisibility::Visible || !option->selected())
        return { };

    StringBuilder glyph;
    for (CheckedRef text : descendantsOfType<RenderText>(*checkmark))
        glyph.append(text->text());
    String trimmedGlyph = glyph.toString().trim(isASCIIWhitespace);
    if (!trimmedGlyph.isEmpty())
        return trimmedGlyph;

    // A checkmark without text is drawn some other way, like with an image or borders.
    return String { span(checkMarkCharacter) };
}

bool AccessibilityObject::isTabItemSelected() const
{
    if (!isTabItem() || (!renderer() && !node()))
        return false;

    WeakPtr node = this->node();
    if (!node || !node->isElementNode())
        return false;

    // The ARIA spec says a tab item can also be selected if it is aria-labeled by a tabpanel
    // that has keyboard focus inside of it, or if a tabpanel in its aria-controls list has KB
    // focus inside of it.
    RefPtr focusedElement = focusedUIElement();
    if (!focusedElement)
        return false;

    CheckedPtr cache = axObjectCache();
    if (!cache)
        return false;

    auto elements = elementsFromAttribute(aria_controlsAttr);
    for (auto& element : borrow(elements)) {
        RefPtr tabPanel = cache->getOrCreate(element.get());

        // A tab item should only control tab panels.
        if (!tabPanel || tabPanel->role() != AccessibilityRole::TabPanel)
            continue;

        RefPtr checkFocusElement = focusedElement;
        // Check if the focused element is a descendant of the element controlled by the tab item.
        while (checkFocusElement) {
            if (tabPanel == checkFocusElement)
                return true;
            checkFocusElement = checkFocusElement->parentObject();
        }
    }
    return false;
}

unsigned AccessibilityObject::textLength() const
{
    AX_ASSERT(isTextControl());
    return text().length();
}

std::optional<String> AccessibilityObject::textContent() const
{
    if (!hasTextContent())
        return std::nullopt;

    std::optional<SimpleRange> range;
    if (isTextControl())
        range = rangeForCharacterRange({ 0, text().length() });
    else
        range = simpleRange();
    if (range)
        return AXTextMarkerRange { range }.toString();
    return std::nullopt;
}

const String AccessibilityObject::placeholderValue() const
{
    const AtomString& placeholder = getAttribute(placeholderAttr);
    if (!placeholder.isEmpty())
        return placeholder;

    const AtomString& ariaPlaceholder = getAttribute(aria_placeholderAttr);
    if (!ariaPlaceholder.isEmpty())
        return ariaPlaceholder;

    return nullAtom();
}

bool AccessibilityObject::supportsARIAAttributes() const
{
    // This returns whether the element supports any global ARIA attributes.
    return supportsLiveRegion()
        || supportsDragging()
        || supportsDropping()
        || supportsARIAOwns()
        || hasAttribute(aria_atomicAttr)
        || hasAttribute(aria_busyAttr)
        || hasAttribute(aria_controlsAttr)
        || hasAttribute(aria_currentAttr)
        || hasAttribute(aria_describedbyAttr)
        || hasAttribute(aria_detailsAttr)
        || hasAttribute(aria_disabledAttr)
        || hasAttribute(aria_errormessageAttr)
        || hasAttribute(aria_flowtoAttr)
        || hasAttribute(aria_haspopupAttr)
        || hasAttribute(aria_invalidAttr)
        || hasAttribute(aria_labelAttr)
        || hasAttribute(aria_labelledbyAttr)
        || hasAttribute(aria_relevantAttr);
}

RefPtr<AccessibilityObject> AccessibilityObject::elementAccessibilityHitTest(const IntPoint& point) const
{
    // Send the hit test back into the sub-frame if necessary.
    if (isAttachment()) {
        RefPtr widget = widgetForAttachmentView();
        // Normalize the point for the widget's bounds.
        if (widget && widget->isLocalFrameView()) {
            RefPtr widgetScrollView = dynamicDowncast<ScrollView>(widget);
            if (CheckedPtr cache = widgetScrollView ? axObjectCache() : nullptr) {
                IntPoint adjustedPoint = IntPoint(point - widget->frameRect().location()) + widgetScrollView->scrollPosition();
                return downcast<AccessibilityObject>(protect(cache->getOrCreate(*widget))->accessibilityHitTest(adjustedPoint).get());
            }
        }

        if (widget && widget->isRemoteFrameView()) {
            if (CheckedPtr cache = axObjectCache()) {
                if (RefPtr remoteHostWidget = cache->getOrCreate(*widget)) {
                    remoteHostWidget->updateChildrenIfNecessary();
                    RefPtr scrollView = dynamicDowncast<AccessibilityScrollView>(*remoteHostWidget);
                    return scrollView ? scrollView->remoteFrame() : nullptr;
                }
            }
        }
    }

    // Check if there are any mock elements that need to be handled.
    for (const auto& child : const_cast<AccessibilityObject*>(this)->unignoredChildren(/* updateChildrenIfNeeded */ false)) {
        if (RefPtr mockChild = dynamicDowncast<AccessibilityMockObject>(child.get()); mockChild && mockChild->elementRect().contains(point))
            return mockChild->elementAccessibilityHitTest(point);
    }

    return const_cast<AccessibilityObject*>(this);
}

RefPtr<AXCoreObject> AccessibilityObject::focusedUIElement() const
{
    CheckedPtr cache = axObjectCache();
    return cache ? cache->focusedObjectForLocalFrame() : nullptr;
}

RefPtr<AXCoreObject> AccessibilityObject::focusedUIElementInAnyLocalFrame() const
{
    RefPtr page = this->page();
    if (!page)
        return nullptr;

    RefPtr focusedOrMainFrame = page->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return nullptr;

    RefPtr focusedDocument = focusedOrMainFrame->document();
    if (!focusedDocument)
        return nullptr;

    CheckedPtr axObjectCache = focusedDocument->axObjectCache();
    if (!axObjectCache)
        return nullptr;
    return axObjectCache->focusedObjectForPage(page.get());
}

void AccessibilityObject::setSelectedRows(AccessibilityChildrenVector&& selectedRows)
{
    // Setting selected only makes sense in trees and tables (and tree-tables).
    auto role = this->role();
    if (role != AccessibilityRole::Tree && role != AccessibilityRole::TreeGrid && role != AccessibilityRole::Table && role != AccessibilityRole::Grid)
        return;

    bool isMulti = isMultiSelectable();
    for (Ref selectedRow : borrow(selectedRows)) {
        // FIXME: At the time of writing, setSelected is only implemented for AccessibilityListBoxOption and AccessibilityMenuListOption which are unlikely to be "rows", so this function probably isn't doing anything useful.
        selectedRow->setSelected(true);
        if (isMulti)
            break;
    }
}

void AccessibilityObject::setFocused(bool focus)
{
    if (focus) {
        // Ensure that the view is focused and active, otherwise, any attempt to set focus to an object inside it will fail.
        RefPtr frame = document() ? protect(document())->frame() : nullptr;
        if (frame && frame->selection().isFocusedAndActive())
            return; // Nothing to do, already focused and active.

        RefPtr page = document() ? document()->page() : nullptr;
        if (!page)
            return;

        page->chrome().client().focus();
        // Reset the page pointer in case ChromeClient::focus() caused a side effect that invalidated our old one.
        page = document() ? document()->page() : nullptr;
        if (!page)
            return;

#if PLATFORM(IOS_FAMILY)
        // Mark the page as focused so the focus ring can be drawn immediately. The page is also marked
        // as focused as part assistiveTechnologyMakeFirstResponder, but that requires some back-and-forth
        // IPC between the web and UI processes, during which we can miss the drawing of the focus ring for the
        // first focused element. Making the page focused is a requirement for making the page selection focused.
        // This is iOS only until there's a demonstrated need for this preemptive focus on other platforms.
        if (!page->focusController().isFocused())
            page->focusController().setFocused(true);

        // Reset the page pointer in case FocusController::setFocused(true) caused a side effect that invalidated our old one.
        page = document() ? document()->page() : nullptr;
        if (!page)
            return;
#endif

#if PLATFORM(COCOA)
        RefPtr frameView = documentFrameView();
        if (!frameView)
            return;

        // Legacy WebKit1 case.
        if (frameView->platformWidget())
            makeFirstResponderForPlatformWidget(page->chrome().client(), *frameView);
#endif
#if PLATFORM(MAC)
        else
            page->chrome().client().assistiveTechnologyMakeFirstResponder();
        // WebChromeClient::assistiveTechnologyMakeFirstResponder (the WebKit2 codepath) is intentionally
        // not called on iOS because stealing first-respondership causes issues such as:
        //   1. VoiceOver Speak Screen focus erroneously jumping to the top of the page when encountering an embedded WKWebView
        //   2. Third-party apps relying on WebKit to not steal first-respondership (https://bugs.webkit.org/show_bug.cgi?id=249976)
#endif
    }
}

AccessibilitySortDirection AccessibilityObject::sortDirection() const
{
    // Only row and column headers are allowed to have aria-sort.
    // https://w3c.github.io/aria/#aria-sort
    if (!isColumnHeader() && !isRowHeader())
        return AccessibilitySortDirection::Invalid;

    auto& sortAttribute = getAttribute(aria_sortAttr);
    if (sortAttribute.isNull())
        return AccessibilitySortDirection::None;

    if (equalLettersIgnoringASCIICase(sortAttribute, "ascending"_s))
        return AccessibilitySortDirection::Ascending;
    if (equalLettersIgnoringASCIICase(sortAttribute, "descending"_s))
        return AccessibilitySortDirection::Descending;
    if (equalLettersIgnoringASCIICase(sortAttribute, "other"_s))
        return AccessibilitySortDirection::Other;

    return AccessibilitySortDirection::None;
}

bool AccessibilityObject::supportsHasPopup() const
{
    return hasAttribute(aria_haspopupAttr) || isComboBox();
}

AccessibilityPopupValue AccessibilityObject::popupValue() const
{
    auto& hasPopup = getAttribute(aria_haspopupAttr);
    if (hasPopup.isEmpty()) {
        if (hasDatalist())
            return AccessibilityPopupValue::Listbox;
        if (isComboBox())
            return AccessibilityPopupValue::Listbox;
        return AccessibilityPopupValue::False;
    }

    if (equalLettersIgnoringASCIICase(hasPopup, "menu"_s))
        return AccessibilityPopupValue::Menu;
    if (equalLettersIgnoringASCIICase(hasPopup, "listbox"_s))
        return AccessibilityPopupValue::Listbox;
    if (equalLettersIgnoringASCIICase(hasPopup, "tree"_s))
        return AccessibilityPopupValue::Tree;
    if (equalLettersIgnoringASCIICase(hasPopup, "grid"_s))
        return AccessibilityPopupValue::Grid;
    if (equalLettersIgnoringASCIICase(hasPopup, "dialog"_s))
        return AccessibilityPopupValue::Dialog;
    if (equalLettersIgnoringASCIICase(hasPopup, "true"_s))
        return AccessibilityPopupValue::Menu;

    return AccessibilityPopupValue::False;
}

bool AccessibilityObject::supportsSetSize() const
{
    return hasAttribute(aria_setsizeAttr) || implicitSetPosition();
}

bool AccessibilityObject::supportsPosInSet() const
{
    return hasAttribute(aria_posinsetAttr) || implicitSetPosition();
}

int AccessibilityObject::setSize() const
{
    if (!hasAttribute(aria_setsizeAttr)) {
        if (auto position = implicitSetPosition())
            return position->size;
    }

    // https://github.com/w3c/aria/pull/2341
    // When aria-setsize isn't a positive integer (greater than or equal to 1), its value should be indeterminate, i.e., -1.
    int setSize = integralAttribute(aria_setsizeAttr);
    return setSize >= 1 ? setSize : -1;
}

int AccessibilityObject::posInSet() const
{
    if (!hasAttribute(aria_posinsetAttr)) {
        if (auto position = implicitSetPosition())
            return position->position;
    }

    // https://github.com/w3c/aria/pull/2341
    // When aria-posinset isn't a positive integer (greater than or equal to 1), its value should be 1.
    return std::max(1, integralAttribute(aria_posinsetAttr));
}

String AccessibilityObject::identifierAttribute() const
{
    return getAttribute(idAttr);
}

Vector<String> AccessibilityObject::classList() const
{
    RefPtr element = this->element();
    if (!element)
        return { };

    Ref domClassList = element->classList();
    unsigned length = domClassList->length();
    Vector<String> classList(ReserveCapacityTag { }, length);
    for (unsigned k = 0; k < length; k++)
        classList.append(domClassList->item(k).string());
    return classList;
}

String AccessibilityObject::extendedDescription() const
{
    auto describedBy = ariaDescribedByAttribute();
    if (!describedBy.isEmpty())
        return describedBy;

    const auto& description = getAttribute(HTMLNames::aria_descriptionAttr);
    if (!description.isEmpty() || role() != AccessibilityRole::ListBoxOption)
        return description;

    // The options of a list box are a flat list, so expose the label of the group an option belongs to.
    RefPtr option = dynamicDowncast<HTMLOptionElement>(node());
    RefPtr group = option ? dynamicDowncast<HTMLOptGroupElement>(option->parentNode()) : nullptr;
    return group ? group->groupLabelText() : String();
}

bool AccessibilityObject::supportsPressed() const
{
    const AtomString& expanded = getAttribute(aria_pressedAttr);
    return equalLettersIgnoringASCIICase(expanded, "true"_s) || equalLettersIgnoringASCIICase(expanded, "false"_s);
}

bool AccessibilityObject::supportsExpanded() const
{
    // commandfor attribute takes precedence over popovertarget attribute.
    if (RefPtr targetElement = commandForElement()) {
        // If the target element is a popover then check command is popover related.
        if (targetElement->popoverState() != PopoverState::None) {
            switch (commandType()) {
            // Expose an expanded state if the command is valid for a popover.
            case CommandType::ShowPopover:
            case CommandType::HidePopover:
            case CommandType::TogglePopover:
                return true;
            case CommandType::Invalid:
            case CommandType::Custom:
            case CommandType::ShowModal:
            case CommandType::Close:
            case CommandType::RequestClose:
                break;
            default:
                AX_ASSERT_NOT_REACHED();
                break;
            }
        }
    } else if (popoverTargetElement())
        return true;

    if (is<HTMLDetailsElement>(node()))
        return true;

    auto hasValidAriaExpandedValue = [this] () -> bool {
        // Undefined values should not result in this attribute being exposed to ATs according to ARIA.
        const AtomString& expanded = getAttribute(aria_expandedAttr);
        return equalLettersIgnoringASCIICase(expanded, "true"_s) || equalLettersIgnoringASCIICase(expanded, "false"_s);
    };

    if (isColumnHeader() || isRowHeader())
        return hasValidAriaExpandedValue();

    if (RefPtr select = dynamicDowncast<HTMLSelectElement>(node()); select && select->isDropdownBox())
        return true;

    switch (role()) {
    case AccessibilityRole::Details:
        return true;
    case AccessibilityRole::Button:
    case AccessibilityRole::Checkbox:
    case AccessibilityRole::ComboBox:
    case AccessibilityRole::GridCell:
    case AccessibilityRole::Link:
    case AccessibilityRole::MenuItem:
    case AccessibilityRole::MenuItemCheckbox:
    case AccessibilityRole::MenuItemRadio:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::Row:
    case AccessibilityRole::Switch:
    case AccessibilityRole::Tab:
    case AccessibilityRole::TreeItem:
    case AccessibilityRole::WebApplication:
        return hasValidAriaExpandedValue();
    default:
        return false;
    }
}

double AccessibilityObject::loadingProgress() const
{
    if (isLoaded())
        return 1.0;

    RefPtr page = this->page();
    if (!page)
        return 0.0;

    return page->progress().estimatedProgress();
}

bool AccessibilityObject::isExpanded() const
{
    if (RefPtr details = dynamicDowncast<HTMLDetailsElement>(node()))
        return details->hasAttribute(openAttr);

    // Summary element should use its details parent's expanded status.
    if (isSummary()) {
        if (RefPtr parent = Accessibility::findAncestor<AccessibilityObject>(*this, false, [] (const AccessibilityObject& object) {
            return is<HTMLDetailsElement>(object.node());
        }))
            return parent->isExpanded();
    }

    if (supportsExpanded()) {
        if (RefPtr select = dynamicDowncast<HTMLSelectElement>(node()); select && select->isDropdownBox())
            return select->isOpen();
        if (RefPtr commandForElement = this->commandForElement())
            return commandForElement->isPopoverShowing();
        if (RefPtr popoverTargetElement = this->popoverTargetElement())
            return popoverTargetElement->isPopoverShowing();
        return equalLettersIgnoringASCIICase(getAttribute(aria_expandedAttr), "true"_s);
    }

    return false;
}

AccessibilityButtonState AccessibilityObject::checkboxOrRadioValue() const
{
    // If this is a real checkbox or radio button, AccessibilityNodeObject will handle.
    // If it's an ARIA checkbox, radio, or switch the aria-checked attribute should be used.
    // If it's a toggle button, the aria-pressed attribute is consulted.

    if (isToggleButton()) {
        const AtomString& ariaPressed = getAttribute(aria_pressedAttr);
        if (equalLettersIgnoringASCIICase(ariaPressed, "true"_s))
            return AccessibilityButtonState::On;
        if (equalLettersIgnoringASCIICase(ariaPressed, "mixed"_s))
            return AccessibilityButtonState::Mixed;
        return AccessibilityButtonState::Off;
    }

    const AtomString& result = getAttribute(aria_checkedAttr);
    if (equalLettersIgnoringASCIICase(result, "true"_s))
        return AccessibilityButtonState::On;
    if (equalLettersIgnoringASCIICase(result, "mixed"_s)) {
        // ARIA says that radio, menuitemradio, and switch elements must NOT expose button state mixed.
        AccessibilityRole ariaRole = ariaRoleAttribute();
        if (ariaRole == AccessibilityRole::RadioButton || ariaRole == AccessibilityRole::MenuItemRadio || ariaRole == AccessibilityRole::Switch)
            return AccessibilityButtonState::Off;
        return AccessibilityButtonState::Mixed;
    }

    return AccessibilityButtonState::Off;
}

HashMap<String, AXEditingStyleValueVariant> AccessibilityObject::resolvedEditingStyles() const
{
    RefPtr document = this->document();
    if (!document)
        return { };

    auto selectionStyle = EditingStyle::styleAtSelectionStart(document->selection().selection());
    if (!selectionStyle)
        return { };

    HashMap<String, AXEditingStyleValueVariant> styles;
    styles.add("bold"_s, selectionStyle->hasStyle(CSSPropertyID::FontWeight, "bold"_s));
    styles.add("italic"_s, selectionStyle->hasStyle(CSSPropertyID::FontStyle, "italic"_s));
    styles.add("underline"_s, selectionStyle->hasStyle(CSSPropertyID::WebkitTextDecorationsInEffect, "underline"_s));
    styles.add("fontsize"_s, selectionStyle->legacyFontSize(*document));
    return styles;
}

// This is a 1-dimensional scroll offset helper function that's applied
// separately in the horizontal and vertical directions, because the
// logic is the same. The goal is to compute the best scroll offset
// in order to make an object visible within a viewport.
//
// If the object is already fully visible, returns the same scroll
// offset.
//
// In case the whole object cannot fit, you can specify a
// subfocus - a smaller region within the object that should
// be prioritized. If the whole object can fit, the subfocus is
// ignored.
//
// If possible, the object and subfocus are centered within the
// viewport.
//
// Example 1: the object is already visible, so nothing happens.
//   +----------Viewport---------+
//                 +---Object---+
//                 +--SubFocus--+
//
// Example 2: the object is not fully visible, so it's centered
// within the viewport.
//   Before:
//   +----------Viewport---------+
//                         +---Object---+
//                         +--SubFocus--+
//
//   After:
//                 +----------Viewport---------+
//                         +---Object---+
//                         +--SubFocus--+
//
// Example 3: the object is larger than the viewport, so the
// viewport moves to show as much of the object as possible,
// while also trying to center the subfocus.
//   Before:
//   +----------Viewport---------+
//     +---------------Object--------------+
//                         +-SubFocus-+
//
//   After:
//             +----------Viewport---------+
//     +---------------Object--------------+
//                         +-SubFocus-+
//
// When constraints cannot be fully satisfied, the min
// (left/top) position takes precedence over the max (right/bottom).
//
// Note that the return value represents the ideal new scroll offset.
// This may be out of range - the calling function should clip this
// to the available range.
NODELETE static int computeBestScrollOffset(int currentScrollOffset, int subfocusMin, int subfocusMax, int objectMin, int objectMax, int viewportMin, int viewportMax)
{
    int viewportSize = viewportMax - viewportMin;

    // If the object size is larger than the viewport size, consider
    // only a portion that's as large as the viewport, centering on
    // the subfocus as much as possible.
    if (objectMax - objectMin > viewportSize) {
        // Since it's impossible to fit the whole object in the
        // viewport, exit now if the subfocus is already within the viewport.
        if (subfocusMin - currentScrollOffset >= viewportMin && subfocusMax - currentScrollOffset <= viewportMax)
            return currentScrollOffset;

        // Subfocus must be within focus.
        subfocusMin = std::max(subfocusMin, objectMin);
        subfocusMax = std::min(subfocusMax, objectMax);

        // Subfocus must be no larger than the viewport size; favor top/left.
        if (subfocusMax - subfocusMin > viewportSize)
            subfocusMax = subfocusMin + viewportSize;

        // Compute the size of an object centered on the subfocus, the size of the viewport.
        int centeredObjectMin = (subfocusMin + subfocusMax - viewportSize) / 2;
        int centeredObjectMax = centeredObjectMin + viewportSize;

        objectMin = std::max(objectMin, centeredObjectMin);
        objectMax = std::min(objectMax, centeredObjectMax);
    }

    // Exit now if the focus is already within the viewport.
    if (objectMin - currentScrollOffset >= viewportMin
        && objectMax - currentScrollOffset <= viewportMax)
        return currentScrollOffset;

    // Center the object in the viewport.
    return (objectMin + objectMax - viewportMin - viewportMax) / 2;
}

bool AccessibilityObject::isOnScreen() const
{
    // To figure out if the element is onscreen, we start by building of a stack starting with the
    // element, and then include every scrollable parent in the hierarchy.
    Vector<Ref<const AccessibilityObject>> objects;

    objects.append(*this);
    for (RefPtr ancestor = parentObject(); ancestor; ancestor = ancestor->parentObject()) {
        if (ancestor->getScrollableAreaIfScrollable())
            objects.append(*ancestor);
    }

    // Now, go back through that chain and make sure each inner object is within the
    // visible bounds of the outer object.
    size_t levels = objects.size() - 1;
    for (size_t i = levels; i >= 1; i--) {
        Ref outer = objects[i];
        Ref inner = objects[i - 1];
        // FIXME: unclear if we need LegacyIOSDocumentVisibleRect.
        const IntRect outerRect = i < levels ? snappedIntRect(outer->boundingBoxRect()) : protect(outer->getScrollableAreaIfScrollable())->visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect);

        IntRect innerRect = snappedIntRect(inner->boundingBoxRect());
        if (RefPtr scrollView = !outer->isRoot() ? outer->scrollView() : nullptr)
            innerRect = scrollView->contentsToRootView(innerRect);

        if (!outerRect.intersects(innerRect))
            return false;
    }
    return true;
}

void AccessibilityObject::scrollToMakeVisible(const ScrollRectToVisibleOptions& options) const
{
    if (isScrollArea() && parentObject())
        parentObject()->scrollToMakeVisible();

    if (auto* renderer = this->renderer())
        LocalFrameView::scrollRectToVisible(boundingBoxRect(), *renderer, false, options);
}

void AccessibilityObject::scrollToMakeVisibleWithSubFocus(IntRect&& subfocus) const
{
    // Search up the parent chain until we find the first one that's scrollable.
    AccessibilityObject* scrollParent = parentObject();
    CheckedPtr<ScrollableArea> scrollableArea;
    while (scrollParent) {
        scrollableArea = scrollParent->getScrollableAreaIfScrollable();
        if (scrollableArea)
            break;
        scrollParent = scrollParent->parentObject();
    }
    if (!scrollableArea)
        return;

    LayoutRect objectRect = boundingBoxRect();
    IntPoint scrollPosition = scrollableArea->scrollPosition();
    // FIXME: unclear if we need LegacyIOSDocumentVisibleRect.
    IntRect scrollVisibleRect = scrollableArea->visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect);

    if (!scrollParent->isScrollArea()) {
        objectRect.moveBy(scrollPosition);
        objectRect.moveBy(-snappedIntRect(scrollParent->elementRect()).location());
    }

    int desiredX = computeBestScrollOffset(
        scrollPosition.x(),
        objectRect.x() + subfocus.x(), objectRect.x() + subfocus.maxX(),
        objectRect.x(), objectRect.maxX(),
        0, scrollVisibleRect.width());
    int desiredY = computeBestScrollOffset(
        scrollPosition.y(),
        objectRect.y() + subfocus.y(), objectRect.y() + subfocus.maxY(),
        objectRect.y(), objectRect.maxY(),
        0, scrollVisibleRect.height());

    scrollParent->scrollTo(IntPoint(desiredX, desiredY));

    // Convert the subfocus into the coordinates of the scroll parent.
    IntRect newElementRect = snappedIntRect(elementRect());
    IntRect scrollParentRect = snappedIntRect(scrollParent->elementRect());
    subfocus.move(newElementRect.x(), newElementRect.y());
    subfocus.move(-scrollParentRect.x(), -scrollParentRect.y());

    // Recursively make sure the scroll parent itself is visible.
    if (scrollParent->parentObject())
        scrollParent->scrollToMakeVisibleWithSubFocus(WTF::move(subfocus));
}

FloatRect AccessibilityObject::unobscuredContentRect() const
{
    RefPtr document = this->document();
    if (!document || !document->view())
        return { };
    return FloatRect(snappedIntRect(protect(document->view())->unobscuredContentRect()));
}

void AccessibilityObject::scrollToGlobalPoint(IntPoint&& point) const
{
    // Search up the parent chain and create a vector of all scrollable parent objects
    // and ending with this object itself.
    Vector<Ref<const AccessibilityObject>> objects;

    objects.append(*this);
    for (AccessibilityObject* parentObject = this->parentObject(); parentObject; parentObject = parentObject->parentObject()) {
        if (parentObject->getScrollableAreaIfScrollable())
            objects.append(*parentObject);
    }

    objects.reverse();

    // Start with the outermost scrollable (the main window) and try to scroll the
    // next innermost object to the given point.
    int offsetX = 0, offsetY = 0;
    size_t levels = objects.size() - 1;
    for (size_t i = 0; i < levels; i++) {
        Ref outer = objects[i];
        Ref inner = objects[i + 1];

        CheckedPtr scrollableArea = outer->getScrollableAreaIfScrollable();

        LayoutRect innerRect = inner->isScrollArea() ? inner->parentObject()->boundingBoxRect() : inner->boundingBoxRect();
        LayoutRect objectRect = innerRect;
        IntPoint scrollPosition = scrollableArea->scrollPosition();

        // Convert the object rect into local coordinates.
        objectRect.move(offsetX, offsetY);
        if (!outer->isScrollArea())
            objectRect.move(scrollPosition.x(), scrollPosition.y());

        int desiredX = computeBestScrollOffset(
            0,
            objectRect.x(), objectRect.maxX(),
            objectRect.x(), objectRect.maxX(),
            point.x(), point.x());
        int desiredY = computeBestScrollOffset(
            0,
            objectRect.y(), objectRect.maxY(),
            objectRect.y(), objectRect.maxY(),
            point.y(), point.y());
        outer->scrollTo(IntPoint(desiredX, desiredY));

        if (outer->isScrollArea() && !inner->isScrollArea()) {
            // If outer object we just scrolled is a scroll view (main window or iframe) but the
            // inner object is not, keep track of the coordinate transformation to apply to
            // future nested calculations.
            scrollPosition = scrollableArea->scrollPosition();
            offsetX -= (scrollPosition.x() + point.x());
            offsetY -= (scrollPosition.y() + point.y());
            point.move(
                scrollPosition.x() - innerRect.x(),
                scrollPosition.y() - innerRect.y());
        } else if (inner->isScrollArea()) {
            // Otherwise, if the inner object is a scroll view, reset the coordinate transformation.
            offsetX = 0;
            offsetY = 0;
        }
    }
}

void AccessibilityObject::scrollAreaAndAncestor(std::pair<ScrollableArea*, AccessibilityObject*>& scrollers) const
{
    // Search up the parent chain until we find the first one that's scrollable.
    scrollers.first = nullptr;
    for (scrollers.second = parentObject(); scrollers.second; ) {
        Ref current = *scrollers.second;
        if ((scrollers.first = current->getScrollableAreaIfScrollable()))
            break;
        scrollers.second = current->parentObject();
    }
}

ScrollableArea* AccessibilityObject::scrollableAreaAncestor() const
{
    std::pair<ScrollableArea*, AccessibilityObject*> scrollers;
    scrollAreaAndAncestor(scrollers);
    return scrollers.first;
}

IntPoint AccessibilityObject::scrollPosition() const
{
    if (CheckedPtr scroller = scrollableAreaAncestor())
        return scroller->scrollPosition();

    return IntPoint();
}

IntRect AccessibilityObject::scrollVisibleContentRect() const
{
    if (CheckedPtr scroller = scrollableAreaAncestor())
        return scroller->visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect);

    return IntRect();
}

IntSize AccessibilityObject::scrollContentsSize() const
{
    if (CheckedPtr scroller = scrollableAreaAncestor())
        return scroller->contentsSize();

    return IntSize();
}

bool AccessibilityObject::scrollByPage(ScrollByPageDirection direction) const
{
    std::pair<ScrollableArea*, AccessibilityObject*> scrollers;
    scrollAreaAndAncestor(scrollers);
    CheckedPtr scrollableArea = scrollers.first;
    RefPtr scrollParent = scrollers.second;

    if (!scrollableArea)
        return false;

    IntPoint scrollPosition = scrollableArea->scrollPosition();
    IntPoint newScrollPosition = scrollPosition;
    IntSize scrollSize = scrollableArea->contentsSize();
    IntRect scrollVisibleRect = scrollableArea->visibleContentRect(ScrollableArea::LegacyIOSDocumentVisibleRect);
    switch (direction) {
    case ScrollByPageDirection::Right: {
        int scrollAmount = scrollVisibleRect.size().width();
        int newX = scrollPosition.x() - scrollAmount;
        newScrollPosition.setX(std::max(newX, 0));
        break;
    }
    case ScrollByPageDirection::Left: {
        int scrollAmount = scrollVisibleRect.size().width();
        int newX = scrollAmount + scrollPosition.x();
        int maxX = scrollSize.width() - scrollAmount;
        newScrollPosition.setX(std::min(newX, maxX));
        break;
    }
    case ScrollByPageDirection::Up: {
        int scrollAmount = scrollVisibleRect.size().height();
        int newY = scrollPosition.y() - scrollAmount;
        newScrollPosition.setY(std::max(newY, 0));
        break;
    }
    case ScrollByPageDirection::Down: {
        int scrollAmount = scrollVisibleRect.size().height();
        int newY = scrollAmount + scrollPosition.y();
        int maxY = scrollSize.height() - scrollAmount;
        newScrollPosition.setY(std::min(newY, maxY));
        break;
    }
    }

    if (newScrollPosition != scrollPosition) {
        scrollParent->scrollTo(newScrollPosition);
        protect(document())->updateLayoutIgnorePendingStylesheets();
        return true;
    }

    return false;
}

bool AccessibilityObject::includeIgnoredInCoreTree() const
{
#if ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    RefPtr document = this->document();
    return document ? document->settings().includeIgnoredInCoreAXTree() : false;
#else
    return false;
#endif // ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
}

bool AccessibilityObject::pressedIsPresent() const
{
    return !getAttribute(aria_pressedAttr).isEmpty();
}

TextIteratorBehaviors AccessibilityObject::textIteratorBehaviorForTextRange() const
{
    TextIteratorBehaviors behaviors { TextIteratorBehavior::IgnoresStyleVisibility, TextIteratorBehavior::IgnoresFullSizeKana };

#if USE(ATSPI)
    // We need to emit replaced elements for ATSPI, and present
    // them with the 'object replacement character' (0xFFFC).
    behaviors.add(TextIteratorBehavior::EmitsObjectReplacementCharacters);
#endif

    return behaviors;
}

AccessibilityRole AccessibilityObject::buttonRoleType() const
{
    // If aria-pressed is present, then it should be exposed as a toggle button.
    // https://www.w3.org/TR/wai-aria#aria-pressed
    if (pressedIsPresent())
        return AccessibilityRole::ToggleButton;
    if (selfOrAncestorLinkHasPopup())
        return AccessibilityRole::PopUpButton;
    // We don't contemplate AccessibilityRole::RadioButton, as it depends on the input type.

    return AccessibilityRole::Button;
}

std::optional<InputType::Type> AccessibilityObject::inputType() const
{
    RefPtr input = dynamicDowncast<HTMLInputElement>(node());
    RefPtr inputType = input ? input->inputType() : nullptr;
    return inputType ? std::optional(inputType->type()) : std::nullopt;
}

bool AccessibilityObject::isARIAHidden() const
{
    if (shouldIgnoreARIAHidden())
        return false;

    RefPtr node = this->node();
    RefPtr element = dynamicDowncast<Element>(node);

    // Check whether aria-hidden="true" is specified before doing anything else. Every remaining condition
    // below can only turn a true result into false, so the vast majority of objects, which don't
    // specify aria-hidden at all, can bail out here without paying for the focus and tag name checks.
    bool isHiddenByAssignedSlot = false;
    if (RefPtr assignedSlot = node ? node->assignedSlot() : nullptr)
        isHiddenByAssignedSlot = equalLettersIgnoringASCIICase(assignedSlot->attributeWithDefaultARIA(aria_hiddenAttr), "true"_s);
    if (!isHiddenByAssignedSlot && !(element && equalLettersIgnoringASCIICase(element->attributeWithDefaultARIA(aria_hiddenAttr), "true"_s)))
        return false;

    if (isFocused())
        return false;

    AtomString tag = element ? element->localName() : nullAtom();
    // https://github.com/w3c/aria/pull/1880
    // To prevent authors from hiding all content from assistive technology users, do not respect
    // aria-hidden on html, body, or document-root svg elements.
    // FIXME: Should these be hasTagName() checks to also enforce the namespace?
    if (bodyTag->hasLocalName(tag) || htmlTag->hasLocalName(tag) || (SVGNames::svgTag->hasLocalName(tag) && !element->parentNode()))
        return false;

    return true;
}

bool AccessibilityObject::isShowingValidationMessage() const
{
    if (RefPtr element = this->element()) {
        if (RefPtr listedElement = element->asValidatedFormListedElement())
            return listedElement->isShowingValidationMessage();
    }
    return false;
}

String AccessibilityObject::validationMessage() const
{
    if (RefPtr element = this->element()) {
        if (RefPtr listedElement = element->asValidatedFormListedElement())
            return listedElement->validationMessage();
    }
    return String();
}

AccessibilityObjectInclusion AccessibilityObject::defaultObjectInclusion() const
{
    bool isHiddenUntilFound = false;
    if (CheckedPtr style = this->style()) {
        if (style->effectiveInert())
            return AccessibilityObjectInclusion::IgnoreObject;
        if (renderer() ? isVisibilityHidden(*renderer()) : isVisibilityHidden(*style)) {
            isHiddenUntilFound = isHiddenUntilFoundContainer();
            if (!isHiddenUntilFound)
                return AccessibilityObjectInclusion::IgnoreObject;
            // We handle the `isHiddenUntilFound == true` case below.
        }
    }

    if (CheckedPtr style = this->style()) {
        if (style->display() == Style::DisplayType::None && !isImageMapLink())
            return AccessibilityObjectInclusion::IgnoreObject;
    }

    bool useParentData = !m_isIgnoredFromParentData.isNull();
    if (useParentData && (m_isIgnoredFromParentData.isAXHidden || m_isIgnoredFromParentData.isPresentationalChildOfAriaRole))
        return AccessibilityObjectInclusion::IgnoreObject;

    if (isARIAHidden() || isWithinHiddenWebArea())
        return AccessibilityObjectInclusion::IgnoreObject;

    bool ignoreARIAHidden = isFocused();
    if (Accessibility::findAncestor<AccessibilityObject>(*this, false, [&] (const auto& object) {
        CheckedPtr style = object.style();
        if (style && style->display() == Style::DisplayType::None) {
            // We don't want to use AccessibilityObject::isRenderHidden(), as that also checks and returns true
            // for visibility:hidden, which would be wrong if |this| has a visibility:visible ancestor before
            // this visibility:hidden ancestor (visibility:visible cancels out visibility:hidden).
            //
            // We check the isVisibilityHidden at the top of this method, so that covers us as far as visibility goes.
            return true;
        }

        return (!ignoreARIAHidden && object.isARIAHidden()) || object.ariaRoleHasPresentationalChildren() || !object.canHaveChildren();
    }))
        return AccessibilityObjectInclusion::IgnoreObject;

    // Include <dialog> elements and elements with role="dialog".
    if (role() == AccessibilityRole::ApplicationDialog)
        return AccessibilityObjectInclusion::IncludeObject;

    if (isHiddenUntilFound) {
        // We don't want to ignore hidden-until-found containers because we
        // want AXSearchManager::findMatchingObjects to walk over them in order
        // to search within them for revealable text matching the search query string.
        return AccessibilityObjectInclusion::IncludeObject;
    }
    return accessibilityPlatformIncludesObject();
}

bool AccessibilityObject::isWithinHiddenWebArea() const
{
    RefPtr webArea = this->containingWebArea();
    if (!webArea)
        return false;

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    if (RefPtr parentScrollView = dynamicDowncast<AccessibilityScrollView>(webArea->parentObject())) {
        if (parentScrollView->isHostingFrameInert() || parentScrollView->isHostingFrameRenderHidden()) {
            // The frame that hosts this web area is inert or render-hidden, so this entire frame should be hidden as well.
            return true;
        }
    }
#endif

    // Fallback for same-process visibility/inert check.
    CheckedPtr renderView = webArea ? dynamicDowncast<RenderView>(webArea->renderer()) : nullptr;
    CheckedPtr frameRenderer = renderView ? renderView->frameView().frame().ownerRenderer() : nullptr;
    while (frameRenderer) {
        const CheckedRef style = frameRenderer->style();
        if (isVisibilityHidden(*frameRenderer) || style->effectiveInert())
            return true;

        renderView = frameRenderer->document().renderView();
        frameRenderer = renderView ? renderView->frameView().frame().ownerRenderer() : nullptr;
    }
    return false;
}

bool AccessibilityObject::isIgnored() const
{
    AXComputedObjectAttributeCache* attributeCache = nullptr;
    CheckedPtr axObjectCache = this->axObjectCache();
    if (axObjectCache)
        attributeCache = axObjectCache->computedObjectAttributeCache();

    if (attributeCache) {
        AccessibilityObjectInclusion ignored = attributeCache->getIgnored(objectID());
        switch (ignored) {
        case AccessibilityObjectInclusion::IgnoreObject:
            return true;
        case AccessibilityObjectInclusion::IncludeObject:
            return false;
        case AccessibilityObjectInclusion::DefaultBehavior:
            break;
        }
    }

    bool ignored = isIgnoredWithoutCache(axObjectCache);

    // Refetch the attribute cache in case it was enabled as part of computing isIgnored.
    if (axObjectCache && (attributeCache = axObjectCache->computedObjectAttributeCache()))
        attributeCache->setIgnored(objectID(), ignored ? AccessibilityObjectInclusion::IgnoreObject : AccessibilityObjectInclusion::IncludeObject);

    return ignored;
}

std::optional<bool> AccessibilityObject::cachedIsIgnored() const
{
    switch (m_lastKnownIsIgnoredValue) {
    case AccessibilityObjectInclusion::IgnoreObject:
        return true;
    case AccessibilityObjectInclusion::IncludeObject:
        return false;
    case AccessibilityObjectInclusion::DefaultBehavior:
        return std::nullopt;
    }
    return std::nullopt;
}

bool AccessibilityObject::isIgnoredWithoutCache(AXObjectCache* cache) const
{
    // If we are in the midst of retrieving the current modal node, we only need to consider whether the object
    // is inherently ignored via computeIsIgnored. Also, calling ignoredFromModalPresence
    // in this state would cause infinite recursion.
    bool ignored = cache && cache->isRetrievingCurrentModalNode() ? false : ignoredFromModalPresence();
    if (!ignored)
        ignored = computeIsIgnored();

    auto previousLastKnownIsIgnoredValue = m_lastKnownIsIgnoredValue;
    bool wasCounted = cache && cache->isCounted(*this);
    const_cast<AccessibilityObject*>(this)->setLastKnownIsIgnoredValue(ignored);

    if (cache) {
        cache->reconcileCount(*this, wasCounted);

        bool becameUnignored = previousLastKnownIsIgnoredValue == AccessibilityObjectInclusion::IgnoreObject && !ignored;
        bool becameIgnored = !becameUnignored && previousLastKnownIsIgnoredValue == AccessibilityObjectInclusion::IncludeObject && ignored;

        if (becameIgnored) {
            // If a menu became ignored, e.g. because it became display:none, ATs need to be informed.
            postMenuClosedNotificationIfNecessary();
            cache->objectBecameIgnored(*this);
        } else if (becameUnignored)
            cache->objectBecameUnignored(*this);

        if (becameUnignored || becameIgnored) {
            // FIXME: We should not have to submit a children-changed when ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE), but that causes a few failing
            // tests. We should fix that or remove this comment before enabling ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE) by default for any port.
            cache->childrenChanged(parentObject());
            markPlatformWrapperIgnoredStateDirty();
        }
    }
    return ignored;
}

void AccessibilityObject::recomputeIsIgnoredForDescendants(bool includeSelf)
{
    Accessibility::enumerateDescendantsIncludingIgnored<AXCoreObject>(*this, includeSelf, [] (auto& descendant) {
        downcast<AccessibilityObject>(descendant).recomputeIsIgnored();
    });
}

Vector<Ref<Element>> AccessibilityObject::elementsFromAttribute(const QualifiedName& attribute) const
{
    RefPtr element = dynamicDowncast<Element>(node());
    if (!element)
        return { };

    if (auto elementsFromAttribute = element->elementsArrayForAttributeInternal(attribute))
        return elementsFromAttribute.value();

    if (CheckedPtr defaultARIA = element->customElementDefaultARIAIfExists()) {
        if (std::optional elements = defaultARIA->elementsForAttribute(*element, attribute))
            return *elements;
    }

    return { };
}

#if PLATFORM(COCOA)
bool AccessibilityObject::preventKeyboardDOMEventDispatch() const
{
    auto* frame = this->frame();
    return frame && frame->settings().preventKeyboardDOMEventDispatch();
}

void AccessibilityObject::setPreventKeyboardDOMEventDispatch(bool on)
{
    auto* frame = this->frame();
    if (!frame)
        return;
    frame->settings().setPreventKeyboardDOMEventDispatch(on);
}
#endif

AccessibilityObject* AccessibilityObject::radioGroupAncestor() const
{
    return Accessibility::findAncestor<AccessibilityObject>(*this, false, [] (const AccessibilityObject& object) {
        return object.isRadioGroup();
    });
}

bool AccessibilityObject::isStyleFormatGroup() const
{
    if (isCode())
        return true;

    auto elementName = this->elementName();
    return elementName == ElementName::HTML_kbd || elementName == ElementName::HTML_code
    || elementName == ElementName::HTML_pre || elementName == ElementName::HTML_samp
    || elementName == ElementName::HTML_var || elementName == ElementName::HTML_cite
    || elementName == ElementName::HTML_ins || elementName == ElementName::HTML_del
    || elementName == ElementName::HTML_sup || elementName == ElementName::HTML_sub;
}

bool AccessibilityObject::isKeyboardFocusable() const
{
    RefPtr element = this->element();
    return element && element->isFocusable();
}

bool AccessibilityObject::isContainedBySecureField() const
{
    Node* node = this->node();
    if (!node)
        return false;

    if (ariaRoleAttribute() != AccessibilityRole::Unknown)
        return false;

    RefPtr input = dynamicDowncast<HTMLInputElement>(node->shadowHost());
    return input && input->isSecureField();
}

AXCoreObject::AccessibilityChildrenVector AccessibilityObject::relatedObjects(AXRelation relation) const
{
    CheckedPtr cache = axObjectCache();
    if (!cache)
        return { };

    auto relatedObjectIDs = cache->relatedObjectIDsFor(*this, relation);
    if (!relatedObjectIDs)
        return { };
    return cache->objectsForIDs(*relatedObjectIDs);
}

bool AccessibilityObject::shouldFocusActiveDescendant() const
{
    // A text field inside an ARIA 1.1 combobox is a combobox without having the role itself.
    if (role() == AccessibilityRole::ComboBox)
        return true;

    switch (ariaRoleAttribute()) {
    case AccessibilityRole::ComboBox:
    case AccessibilityRole::Group:
    case AccessibilityRole::ListBox:
    case AccessibilityRole::Menu:
    case AccessibilityRole::MenuBar:
    case AccessibilityRole::RadioGroup:
    case AccessibilityRole::Row:
    case AccessibilityRole::PopUpButton:
    case AccessibilityRole::Meter:
    case AccessibilityRole::ProgressIndicator:
    case AccessibilityRole::Toolbar:
    case AccessibilityRole::Tree:
    case AccessibilityRole::Grid:
    /* FIXME: replace these with actual roles when they are added to AccessibilityRole
    composite
    alert
    alertdialog
    status
    timer
    */
        return true;
    default:
        return false;
    }
}

static bool isInteractiveContent(const Element& element)
{
    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element))
        return !input->isInputTypeHidden();
    if (is<HTMLButtonElement>(element) || is<HTMLSelectElement>(element) || is<HTMLTextAreaElement>(element))
        return true;
    if (is<HTMLAnchorElement>(element) && element.hasAttributeWithoutSynchronization(hrefAttr))
        return true;
    auto tabIndex = element.tabIndexSetExplicitly();
    return tabIndex && *tabIndex >= 0;
}

bool AccessibilityObject::exposesInteractiveDescendants() const
{
    auto role = this->role();
    bool canExposeInteractiveDescendants = role == AccessibilityRole::ListBoxOption;
#if PLATFORM(IOS_FAMILY)
    // On iOS a button is otherwise a leaf, so its focusable content would be unreachable.
    canExposeInteractiveDescendants = canExposeInteractiveDescendants || role == AccessibilityRole::Button || role == AccessibilityRole::ToggleButton;
#endif
    if (!canExposeInteractiveDescendants)
        return false;

    RefPtr element = this->element();
    if (!element || is<HTMLOptionElement>(*element))
        return false;

    for (Ref descendant : descendantsOfType<Element>(*element)) {
        if (isInteractiveContent(descendant))
            return true;
    }
    return false;
}

bool AccessibilityObject::ariaRoleHasPresentationalChildren() const
{
    switch (ariaRoleAttribute()) {
    case AccessibilityRole::Button:
#if PLATFORM(IOS_FAMILY)
        return !exposesInteractiveDescendants();
#endif
    case AccessibilityRole::Slider:
    case AccessibilityRole::Image:
    case AccessibilityRole::ProgressIndicator:
    case AccessibilityRole::SpinButton:
        return true;
    default:
        return false;
    }
}

AccessibilityIsIgnoredFromParentData AccessibilityObject::computeIsIgnoredFromParentData()
{
    AccessibilityIsIgnoredFromParentData result = AccessibilityIsIgnoredFromParentData(this);

    if (isARIAHidden())
        result.isAXHidden = true;

    bool ignoreARIAHidden = isFocused();
    for (RefPtr object = parentObject(); object; object = object->parentObject()) {
        if (!result.isAXHidden && !ignoreARIAHidden && object->isARIAHidden())
            result.isAXHidden = true;

        if (!result.isPresentationalChildOfAriaRole && object->ariaRoleHasPresentationalChildren())
            result.isPresentationalChildOfAriaRole = true;

        if (!result.isDescendantOfBarrenParent && !object->canHaveChildren())
            result.isDescendantOfBarrenParent = true;

        if (result.isAXHidden && result.isPresentationalChildOfAriaRole && result.isDescendantOfBarrenParent) {
            // Every field is set, and none of them can be un-set by an ancestor further up.
            break;
        }
    }

    return result;
}

void AccessibilityObject::setIsIgnoredFromParentDataForChild(AccessibilityObject& child)
{
    AccessibilityIsIgnoredFromParentData result = AccessibilityIsIgnoredFromParentData(this);
    if (!m_isIgnoredFromParentData.isNull()) {
        result.isAXHidden = (m_isIgnoredFromParentData.isAXHidden || child.isARIAHidden()) && !child.isFocused();
        result.isPresentationalChildOfAriaRole = m_isIgnoredFromParentData.isPresentationalChildOfAriaRole || ariaRoleHasPresentationalChildren();
        result.isDescendantOfBarrenParent = m_isIgnoredFromParentData.isDescendantOfBarrenParent || !canHaveChildren();
    } else {
        // We have nothing to inherit from, so |child| has to compute its own data.
        result = child.computeIsIgnoredFromParentData();
    }

    child.setIsIgnoredFromParentData(result);
}

String AccessibilityObject::innerHTML() const
{
    RefPtr element = this->element();
    return element ? element->innerHTML() : String();
}

String AccessibilityObject::outerHTML() const
{
    RefPtr element = this->element();
    return element ? element->outerHTML() : String();
}

bool AccessibilityObject::ignoredByRowAncestor() const
{
    bool wasExposedRow = false;
    RefPtr ancestor = Accessibility::findAncestor<AccessibilityObject>(*this, false, [&wasExposedRow] (const AccessibilityObject& ancestor) {
        // If an object has a table cell ancestor (before a table row), that is a cell's contents, so don't ignore it.
        // Similarly, if an object has a table ancestor (before a row), that could be a row, row group or other container, so don't ignore it.
        if (ancestor.isTableCell() || ancestor.isTable())
            return true;

        if (ancestor.isExposedTableRow())
            wasExposedRow = true;

        return wasExposedRow;
    });

    return ancestor && wasExposedRow;
}

AccessibilityObject* AccessibilityObject::containingWebArea() const
{
    CheckedPtr frameView = documentFrameView();
    CheckedPtr cache = axObjectCache();
    RefPtr root = cache ? dynamicDowncast<AccessibilityScrollView>(cache->getOrCreate(frameView.get())) : nullptr;
    return root ? root->webAreaObject() : nullptr;
}

} // namespace WebCore
