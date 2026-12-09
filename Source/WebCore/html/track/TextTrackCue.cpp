/*
 * Copyright (C) 2011-2018 Google Inc. All rights reserved.
 * Copyright (C) 2011-2020 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TextTrackCue.h"

#if ENABLE(VIDEO)

#include "CSSPropertyNames.h"
#include "CSSValueKeywords.h"
#include "ContextDestructionObserverInlines.h"
#include "DOMRect.h"
#include "DocumentPage.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventNames.h"
#include "HTMLDivElement.h"
#include "HTMLStyleElement.h"
#include "JSHTMLDivElement.h"
#include "JSHTMLElement.h"
#include "JSTextTrackCue.h"
#include "Logging.h"
#include "NodeTraversal.h"
#include "ScriptDisallowedScope.h"
#include "Text.h"
#include "TextTrack.h"
#include "TextTrackCueList.h"
#include "UserAgentParts.h"
#include "VTTCue.h"
#include "VTTRegionList.h"
#include "WebCoreOpaqueRootInlines.h"
#include <limits.h>
#include <wtf/HexNumber.h>
#include <wtf/MainThread.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/OptionSet.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(TextTrackCue);
// An HTMLDivElement (TextTrackCueBox): wrapped as one in both modes.
WEBCORE_MAKE_NODE_ALLOCATED_IMPL_WITH_WRAPPER(TextTrackCueBox, HTMLDivElement);

TextTrackCueBox& TextTrackCueBox::create(Document& document, TextTrackCue& cue)
{
    GCKeepAliveRef box = *new TextTrackCueBox(document, cue);
    box->initialize();
    return box;
}

TextTrackCueBox::TextTrackCueBox(Document& document, TextTrackCue& cue)
    : HTMLDivElement(document, TypeFlag::HasCustomStyleResolveCallbacks)
    , m_cue(cue)
{
}

TextTrackCueBox::~TextTrackCueBox() = default;

void TextTrackCueBox::initialize()
{
    setUserAgentPart(UserAgentParts::webkitMediaTextTrackDisplay());
}

TextTrackCue* TextTrackCueBox::getCue() const
{
    return m_cue.get();
}

NODELETE static inline bool isLegalNode(Node& node)
{
    return node.hasTagName(HTMLNames::bTag)
        || node.hasTagName(HTMLNames::brTag)
        || node.hasTagName(HTMLNames::divTag)
        || node.hasTagName(HTMLNames::iTag)
        || node.hasTagName(HTMLNames::pTag)
        || node.hasTagName(HTMLNames::rbTag)
        || node.hasTagName(HTMLNames::rtcTag)
        || node.hasTagName(HTMLNames::rtTag)
        || node.hasTagName(HTMLNames::rubyTag)
        || node.hasTagName(HTMLNames::spanTag)
        || node.nodeType() == NodeType::Text;
}

static Exception invalidNodeException(Node& node)
{
    return Exception { ExceptionCode::InvalidNodeTypeError, makeString("Invalid node type: "_s, node.nodeName()) };
}

static ExceptionOr<void> checkForInvalidNodeTypes(Node& root)
{
    if (!isLegalNode(root))
        return invalidNodeException(root);

    for (auto* child = root.firstChild(); child; child = child->nextSibling()) {
        if (!isLegalNode(*child))
            return invalidNodeException(*child);

        if (is<ContainerNode>(*child)) {
            auto result = checkForInvalidNodeTypes(*child);
            if (result.hasException())
                return result.releaseException();
        }
    }

    return { };
}

static bool isAllowedAttribute(const QualifiedName& name)
{
    return name.matches(HTMLNames::classAttr)
        || name.matches(HTMLNames::cueAttr)
        || name.matches(HTMLNames::cuebackgroundAttr)
        || name.matches(HTMLNames::dirAttr)
        || name.matches(HTMLNames::idAttr)
        || name.matches(HTMLNames::langAttr)
        || name.matches(HTMLNames::styleAttr);
}

static void removeDisallowedAttributes(Node& node)
{
    RefPtr element = dynamicDowncast<Element>(node);
    if (!element)
        return;

    if (element->hasAttributes()) {
        Vector<QualifiedName> disallowedAttributes;
        for (auto& attribute : element->attributes()) {
            if (!isAllowedAttribute(attribute.name()))
                disallowedAttributes.append(attribute.name());
        }
        for (const auto& name : disallowedAttributes)
            element->removeAttribute(name);
    }

    for (RefPtr child = element->firstChild(); child; child = child->nextSibling())
        removeDisallowedAttributes(*child);
}

enum RequiredNodes {
    Cue = 1 << 0,
    CueBackground = 1 << 1,
};

static ExceptionOr<void> tagPseudoObjects(Node& node, OptionSet<RequiredNodes>& nodeTypes)
{
    auto* element = dynamicDowncast<Element>(node);
    if (!element)
        return { };

    if (element->hasAttributeWithoutSynchronization(HTMLNames::cuebackgroundAttr)) {
        element->setUserAgentPart(UserAgentParts::webkitMediaTextTrackDisplayBackdrop());
        nodeTypes.add(RequiredNodes::CueBackground);
    }

    if (element->hasAttributeWithoutSynchronization(HTMLNames::cueAttr)) {
        if (!nodeTypes.contains(RequiredNodes::CueBackground) || !element->closest("[cuebackground]"_s).returnValue())
            return Exception { ExceptionCode::HierarchyRequestError, "Found cue attribute but no cuebackground attribute in hierarchy "_s };

        element->setUserAgentPart(UserAgentParts::cue());
        nodeTypes.add(RequiredNodes::Cue);
    }

    if (nodeTypes.contains(RequiredNodes::CueBackground) && nodeTypes.contains(RequiredNodes::Cue))
        return { };

    for (auto* child = element->firstChild(); child; child = child->nextSibling())
        tagPseudoObjects(*child, nodeTypes);
    return { };
}

static void removeUserAgentPartAttributes(Node& node)
{
    auto* element = dynamicDowncast<Element>(node);
    if (!element)
        return;

    if (element->hasAttributeWithoutSynchronization(HTMLNames::cueAttr) || element->hasAttributeWithoutSynchronization(HTMLNames::cuebackgroundAttr))
        element->removeAttribute(HTMLNames::useragentpartAttr);

    for (auto* child = element->firstChild(); child; child = child->nextSibling())
        removeUserAgentPartAttributes(*child);
}

ExceptionOr<Ref<TextTrackCue>> TextTrackCue::create(Document& document, double start, double end, DocumentFragment& cueFragment)
{
    if (!cueFragment.firstChild())
        return Exception { ExceptionCode::InvalidNodeTypeError, "Empty cue fragment"_s };

    if (cueFragment.firstChild()->nodeType() == NodeType::Text)
        return Exception { ExceptionCode::InvalidNodeTypeError, "Invalid first child"_s };

    for (auto* node = cueFragment.firstChild(); node; node = node->nextSibling()) {
        auto result = checkForInvalidNodeTypes(*node);
        if (result.hasException())
            return result.releaseException();
    }

    Ref fragment = DocumentFragment::create(document);
    for (auto* node = cueFragment.firstChild(); node; node = node->nextSibling()) {
        auto result = fragment->ensurePreInsertionValidity(*node, nullptr);
        if (result.hasException())
            return result.releaseException();
    }
    cueFragment.cloneChildNodes(document, nullptr, fragment);

    for (RefPtr node = fragment->firstChild(); node; node = node->nextSibling())
        removeDisallowedAttributes(*node);

    OptionSet<RequiredNodes> nodeTypes = { };
    for (auto* node = fragment->firstChild(); node; node = node->nextSibling()) {
        auto result = tagPseudoObjects(*node, nodeTypes);
        if (result.hasException())
            return result.releaseException();
    }

    if (!nodeTypes.contains(RequiredNodes::Cue))
        return Exception { ExceptionCode::InvalidNodeTypeError, "Missing required attribute: cue"_s };
    if (!nodeTypes.contains(RequiredNodes::CueBackground))
        return Exception { ExceptionCode::InvalidNodeTypeError, "Missing required attribute: cuebackground"_s };

    Ref textTrackCue = adoptRef(*new TextTrackCue(document, MediaTime::createWithDouble(start), MediaTime::createWithDouble(end), WTF::move(fragment)));
    textTrackCue->suspendIfNeeded();
    return textTrackCue;
}

TextTrackCue::TextTrackCue(Document& document, const MediaTime& start, const MediaTime& end, Ref<DocumentFragment>&& cueFragment)
    : TextTrackCue(document, start, end)
{
    m_cueNode.set(*this, WTF::move(cueFragment));
}

TextTrackCue::TextTrackCue(Document& document, const MediaTime& start, const MediaTime& end)
    : ActiveDOMObject(document)
    , m_startTime(start)
    , m_endTime(end)
{
    // GCMemberTraits<EventTarget> finds the cell at (EventTarget*) - 16.
    RELEASE_ASSERT(std::bit_cast<uintptr_t>(static_cast<EventTarget*>(this)) == std::bit_cast<uintptr_t>(this));
    setEventTargetFlag(EventTargetFlag::IsGCAllocatedNonNode);
    didConstructGCRoot(this);
}

TextTrackCue::~TextTrackCue() = default;

void TextTrackCue::didMoveToNewDocument(Document& newDocument)
{
    ActiveDOMObject::didMoveToNewDocument(newDocument);
    if (auto* cueNode = m_cueNode.get())
        cueNode->setTreeScopeRecursively(newDocument);
    if (auto* displayTree = m_displayTree.get(); displayTree && !displayTree->parentNode())
        displayTree->setTreeScopeRecursively(newDocument);
}

ScriptExecutionContext* TextTrackCue::scriptExecutionContext() const
{
    return ActiveDOMObject::scriptExecutionContext();
}

Document* TextTrackCue::document() const
{
    return downcast<Document>(scriptExecutionContext());
}

void TextTrackCue::willChange()
{
    if (++m_processingCueChanges > 1)
        return;

    if (RefPtr track = this->track())
        track->cueWillChange(*this);
}

void TextTrackCue::didChange(bool affectOrder)
{
    ASSERT(m_processingCueChanges);
    if (--m_processingCueChanges)
        return;

    m_displayTreeNeedsUpdate = true;

    if (RefPtr track = this->track())
        track->cueDidChange(*this, affectOrder);
}

TextTrack* TextTrackCue::track() const
{
    return m_track.get();
}

void TextTrackCue::setTrack(TextTrack* track)
{
    m_track.set(*this, track);
}

static_assert(GCMemberTraits<TextTrack>::kind == GCMemberKind::GC, "TextTrackCue::visitGCMembers() must trace its track");

template<typename Visitor>
void TextTrackCue::visitGCMembers(Visitor& visitor) const
{
    // The cue's nodes (m_cueNode, m_displayTree here; VTTCue's m_webVTTNodeTree, m_cueHighlightBox,
    // m_cueBackdropBox and m_displayTree) are traced edges (owned memory of the cue): nothing else keeps a
    // display tree that is not attached. They are never exposed to script (getCueAsHTML() returns clones).
    m_cueNode.visit(visitor, *this);
    m_displayTree.visit(visitor, *this);
    // The track (TextTrack.h).
    m_track.visit(visitor, *this);
}

template void TextTrackCue::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void TextTrackCue::visitGCMembers(JSC::SlotVisitor&) const;

void TextTrackCue::setId(const AtomString& id)
{
    if (m_id == id)
        return;

    willChange();
    m_id = id;
    didChange();
}

void TextTrackCue::setStartTime(double value)
{
    if (m_startTime.toDouble() == value)
        return;

    setStartTime(MediaTime::createWithDouble(value));
}

void TextTrackCue::setStartTime(const MediaTime& value)
{
    willChange();
    m_startTime = value;
    didChange(true);
}

ExceptionOr<void> TextTrackCue::setEndTime(double value)
{
    if (std::isnan(value) || value == -std::numeric_limits<double>::infinity())
        return Exception { ExceptionCode::TypeError, "The provided value is NaN or negative Infinity"_s };

    if (m_endTime.toDouble() == value)
        return { };

    setEndTime(MediaTime::createWithDouble(value));
    return { };
}

void TextTrackCue::setEndTime(const MediaTime& value)
{
    willChange();
    m_endTime = value;
    didChange(true);
}

void TextTrackCue::setPauseOnExit(bool value)
{
    if (m_pauseOnExit == value)
        return;

    m_pauseOnExit = value;
}

bool TextTrackCue::isActive() const
{
    return m_isActive && track() && track()->mode() != TextTrack::Mode::Disabled;
}

void TextTrackCue::setIsActive(bool active)
{
    m_isActive = active;

    if (m_isActive || !m_displayTree)
        return;

    // The display tree is never exposed to author scripts so it's safe to dispatch events here.
    ScriptDisallowedScope::EventAllowedScope allowedScope(*m_displayTree);
    m_displayTree->remove();
}

unsigned TextTrackCue::cueIndex() const
{
    RefPtr track = this->track();
    ASSERT(track && track->cuesInternal());
    if (!track)
        return std::numeric_limits<unsigned>::max();
    RefPtr cuesInternal = track->cuesInternal();
    if (!cuesInternal)
        return std::numeric_limits<unsigned>::max();

    return cuesInternal->cueIndex(*this);
}

bool TextTrackCue::isOrderedBefore(const TextTrackCue* other) const
{
    // ... cues must be sorted by their start time, earliest first;
    if (startMediaTime() != other->startMediaTime())
        return startMediaTime() < other->startMediaTime();

    // then, any cues with the same start time must be sorted by their end time, latest first;
    if (endMediaTime() != other->endMediaTime())
        return endMediaTime() > other->endMediaTime();

    // and finally, any cues with identical end times must be sorted in the order they were last added to
    // their respective text track list of cues, oldest first (so e.g. for cues from a WebVTT file, that
    // would initially be the order in which the cues were listed in the file)
    return cueIndex() < other->cueIndex();
}

bool TextTrackCue::cueContentsMatch(const TextTrackCue& other) const
{
    return m_id == other.m_id;
}

bool TextTrackCue::isEqual(const TextTrackCue& other, TextTrackCue::CueMatchRules match) const
{
    if (match != IgnoreDuration && endMediaTime() != other.endMediaTime())
        return false;
    return cueType() == other.cueType() && hasEquivalentStartTime(other) && cueContentsMatch(other);
}

bool TextTrackCue::hasEquivalentStartTime(const TextTrackCue& cue) const
{
    MediaTime startTimeVariance = MediaTime::zeroTime();
    if (RefPtr track = this->track())
        startTimeVariance = track->startTimeVariance();
    else if (RefPtr track = cue.track())
        startTimeVariance = track->startTimeVariance();

    return abs(abs(startMediaTime()) - abs(cue.startMediaTime())) <= startTimeVariance;
}

void TextTrackCue::toJSON(JSON::Object& value) const
{
    ASCIILiteral type = "Generic"_s;
    switch (cueType()) {
    case TextTrackCue::ConvertedToWebVTT:
        type = "ConvertedToWebVTT"_s;
        break;
    case TextTrackCue::WebVTT:
        type = "WebVTT"_s;
        break;
    case TextTrackCue::Data:
        type = "Data"_s;
        break;
    case TextTrackCue::Generic:
        type = "Generic"_s;
        break;
    }

    value.setString("type"_s, type);
    value.setDouble("startTime"_s, startTime());
    value.setDouble("endTime"_s, endTime());
}

String TextTrackCue::toJSONString() const
{
    auto object = JSON::Object::create();
    toJSON(object.get());
    return object->toJSONString();
}

#ifndef NDEBUG

TextStream& operator<<(TextStream& stream, const TextTrackCue& cue)
{
    return stream << &cue << " id=" << cue.id() << " interval=" << cue.startTime() << "-->" << cue.endTime() << " cue=" << cue.text() << ')';
}

#endif

RefPtr<DocumentFragment> TextTrackCue::getCueAsHTML()
{
    if (!m_cueNode)
        return nullptr;

    GCKeepAlivePtr document = this->document();
    if (!document)
        return nullptr;

    Ref clonedFragment = DocumentFragment::create(*document);
    m_cueNode->cloneChildNodes(*document, nullptr, clonedFragment);

    for (auto* node = clonedFragment->firstChild(); node; node = node->nextSibling())
        removeUserAgentPartAttributes(*node);

    return clonedFragment;
}

bool TextTrackCue::isRenderable() const
{
    return m_cueNode && m_cueNode->firstChild();
}

RefPtr<TextTrackCueBox> TextTrackCue::getDisplayTree()
{
    if (m_displayTree && !m_displayTreeNeedsUpdate)
        return m_displayTree.get();

    rebuildDisplayTree();

    return m_displayTree.get();
}

void TextTrackCue::removeDisplayTree()
{
    if (!m_displayTree)
        return;

    // The display tree is never exposed to author scripts so it's safe to dispatch events here.
    ScriptDisallowedScope::EventAllowedScope allowedScope(*m_displayTree);
    m_displayTree->remove();
}

void TextTrackCue::setFontSize(int fontSize, bool important)
{
    if (fontSize == m_fontSize && important == m_fontSizeIsImportant)
        return;

    m_displayTreeNeedsUpdate = true;
    m_fontSizeIsImportant = important;
    m_fontSize = fontSize;
}

void TextTrackCue::rebuildDisplayTree()
{
    if (!m_cueNode)
        return;

    GCKeepAlivePtr document = this->document();
    if (!document)
        return;

    ScriptDisallowedScope::EventAllowedScope allowedScopeForReferenceTree(*m_cueNode);

    if (!m_displayTree) {
        m_displayTree.set(*this, &TextTrackCueBox::create(*document, *this));
        m_displayTree->setUserAgentPart(UserAgentParts::webkitGenericCueRoot());
    }

    m_displayTree->removeChildren();
    GCKeepAliveRef clonedFragment = DocumentFragment::create(*document);
    m_cueNode->cloneChildNodes(*document, nullptr, clonedFragment);
    m_displayTree->appendChild(clonedFragment);

    if (m_fontSize) {
        if (RefPtr page = document->page()) {
            GCKeepAliveRef style = HTMLStyleElement::create(HTMLNames::styleTag, *document, false);
            style->setTextContent(makeString(page->captionUserPreferencesStyleSheet(),
                " ::"_s, UserAgentParts::cue(), "{font-size:"_s, m_fontSize, m_fontSizeIsImportant ? "px !important}"_s : "px}"_s));
            m_displayTree->appendChild(style);
        }
    }

    m_displayTreeNeedsUpdate = false;
}

} // namespace WebCore

#endif
