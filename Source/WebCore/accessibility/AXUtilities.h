/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/AXObjectCache.h>
#include <WebCore/AffineTransform.h>
#include <WebCore/Element.h>
#include <WebCore/Node.h>
#include <WebCore/RenderImage.h>
#include <wtf/OptionSet.h>

namespace WebCore {

enum class AXNotification : uint8_t;
enum class AccessibilityRole : uint8_t;
enum class NodeName : uint16_t;
class ContainerNode;
class Document;
class Element;
class Node;
class RenderImage;
class RenderObject;
class RenderText;
class StyleProperties;

namespace Style {
class ComputedStyle;
}

// The [start, end) offsets of the paragraphs of preformatted text, separated by blank lines.
// Empty unless the text has at least two paragraphs.
Vector<std::pair<unsigned, unsigned>> preformattedParagraphOffsets(StringView);
Vector<std::pair<unsigned, unsigned>> preformattedParagraphOffsets(const RenderText&);

bool hasRole(Element&, StringView role);
bool hasAnyRole(Element&, std::initializer_list<StringView> roles);
bool hasAnyRole(Element*, std::initializer_list<StringView> roles);
bool hasCellARIARole(Element&);
bool hasPresentationRole(Element&);
bool hasTableRole(Element&);
bool isRowGroup(Element&);
bool isRowGroup(Node*);
NODELETE RefPtr<ContainerNode> composedParentIgnoringDocumentFragments(const Node&);
RefPtr<ContainerNode> composedParentIgnoringDocumentFragments(const Node*);

// Returns NodeName and not ElementName because it's impossible to forward declare ElementName.
NODELETE NodeName elementName(Node*);
NODELETE NodeName elementName(Node&);

CheckedPtr<RenderImage> toSimpleImage(RenderObject&);

// Returns true if the element has an attribute that will result in an accname being computed.
// https://www.w3.org/TR/accname-1.2/
bool hasAccNameAttribute(Element&);
// Like hasAccNameAttribute, but only checks ARIA attributes (aria-label, aria-labelledby,
// aria-describedby, aria-description), not the HTML title attribute.
bool hasARIAAccNameAttribute(Element&);

NODELETE bool isNodeFocused(Node&);

enum class DocumentNeeds : uint8_t {
    Layout = 1 << 0,
    StyleRecalc = 1 << 1,
};
// Whether the document needs some action before being considered clean enough to update the
// accessibility tree from. Returns an empty set if the document is clean.
OptionSet<DocumentNeeds> needsLayoutOrStyleRecalc(const Document&);

NODELETE bool isRenderHidden(const Style::ComputedStyle*);
// Checks both CSS display properties, and CSS visibility properties.
NODELETE bool isRenderHidden(const RenderObject&);
// For elements without a renderer, and for comparing styles.
NODELETE bool isRenderHidden(const Style::ComputedStyle&);
// Only checks CSS visibility properties.
NODELETE bool isVisibilityHidden(const RenderObject&);
// For elements without a renderer, and for comparing styles.
NODELETE bool isVisibilityHidden(const Style::ComputedStyle&);
const Style::ComputedStyle* safeStyleFrom(Element&);

// The part of the mapping from the renderer's local coordinates to absolute document coordinates that scales,
// rotates or skews, without the translation. For example, for a renderer inside a container with transform:
// scale(0.5), this scales by 0.5. Paths computed in local coordinates need this to match their bounding boxes.
AffineTransform localToAbsoluteLinearTransform(const RenderObject&);

WTF::TextStream& operator<<(WTF::TextStream&, AXNotification);
WTF::TextStream& operator<<(WTF::TextStream&, const AXNotificationWithData&);

void dumpAccessibilityTreeToStderr(Document&);

String roleToString(AccessibilityRole);

std::optional<CursorType> cursorTypeFrom(const StyleProperties&);

RefPtr<Node> lastNonAriaHiddenNode(const FixedVector<AXID>&, AXObjectCache&);

} // WebCore
