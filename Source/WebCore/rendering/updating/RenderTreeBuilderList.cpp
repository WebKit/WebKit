/**
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2003-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Andrew Wellington (proton@wiretapped.net)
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

#include "config.h"
#include "RenderTreeBuilderList.h"

#include "LayoutInlineTextBox.h"
#include "RenderBlockFlow.h"
#include "RenderChildIterator.h"
#include "RenderElementInlines.h"
#include "RenderListItem.h"
#include "RenderListMarkerImage.h"
#include "RenderMenuList.h"
#include "RenderObjectDocument.h"
#include "RenderObjectStyle.h"
#include "RenderTable.h"
#include "RenderText.h"
#include "RenderTreeUpdaterGeneratedContent.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleComputedStyle.h"
#include "StyleContent.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTreeBuilder::List);

NODELETE static RenderObject* firstNonMarkerChild(RenderBlock& parent)
{
    RenderObject* child = parent.firstChild();
    while (child && child->isOutsideListMarker())
        child = child->nextSibling();
    return child;
}

RenderTreeBuilder::List::List(RenderTreeBuilder& builder)
    : m_builder(builder)
{
}

static void setListMarkerInlineMargins(Style::ComputedStyle& style, WritingMode listItemWritingMode, LayoutUnit marginStart, LayoutUnit marginEnd)
{
    auto zoom = style.usedZoomForLength().value;
    auto startEdge = Style::MarginEdge::Fixed { marginStart / zoom };
    auto endEdge = Style::MarginEdge::Fixed { marginEnd / zoom };
    if (listItemWritingMode.isHorizontal()) {
        auto startIsLeft = listItemWritingMode.isInlineLeftToRight();
        style.setMarginLeft(startIsLeft ? startEdge : endEdge);
        style.setMarginRight(startIsLeft ? endEdge : startEdge);
        return;
    }
    auto startIsTop = listItemWritingMode.isInlineTopToBottom();
    style.setMarginTop(startIsTop ? startEdge : endEdge);
    style.setMarginBottom(startIsTop ? endEdge : startEdge);
}

// An inside marker among the list item's own inline content is not a box of its own: it is an anonymous inline box
// holding the marker's content renderers, so that they are inline content of the list item's formatting context and are
// laid out, reordered and painted with the rest of the line.
static void adjustStyleForInlineMarker(Style::ComputedStyle& markerStyle, const RenderListItem& listItemRenderer)
{
    markerStyle.setDisplay(Style::DisplayType::InlineFlow);

    if (!listMarkerSynthesizesGlyph(markerStyle, listItemRenderer.pageSettings()))
        return;

    // The glyph stands alone and the room after it is a margin rather than the suffix space, so that word-spacing and
    // letter-spacing leave it be. TextBoxPainter draws it at a size the font metrics give it rather than at the counter
    // style character's, so the room after it is measured from that same size (see Layout::TextUtil::width).
    CheckedRef fontMetrics = markerStyle.metricsOfPrimaryFont();
    auto glyphWidth = LayoutUnit { std::floor(Layout::InlineTextBox::listBulletSize(fontMetrics->intAscent())) + 2 };
    setListMarkerInlineMargins(markerStyle, listItemRenderer.writingMode(), -1_lu, fontMetrics->intAscent() - glyphWidth + 1);
}

static UniqueRef<Style::ComputedStyle> createStyleForInlineMarkerImage(const Style::ComputedStyle& markerStyle, const RenderListItem& listItemRenderer)
{
    auto imageStyle = Style::ComputedStyle::createStyleInheritingFromPseudoStyle(markerStyle);
    // The image is a renderer of its own; all the marker owes the line is the room after it, which the image keeps
    // on its own end edge so that the inline formatting context puts it on the side the line runs towards.
    setListMarkerInlineMargins(imageStyle, listItemRenderer.writingMode(), { }, listMarkerPadding);
    return imageStyle;
}

// css-lists-3 §3.3 generates the marker contents "exactly as for ::before". An outside marker is an anonymous
// inline-block holding them, which the list item keeps out of its in-flow layout and places against its first
// formatted line.
static void adjustStyleForOutsideMarker(Style::ComputedStyle& markerStyle)
{
    markerStyle.setDisplay(Style::DisplayType::InlineFlowRoot);
    // The marker hangs outside the list item's content box, so the content box's size does not constrain it.
    if (markerStyle.writingMode().isHorizontal())
        markerStyle.setWidth(Style::PreferredSize { CSS::Keyword::MaxContent { } });
    else
        markerStyle.setHeight(Style::PreferredSize { CSS::Keyword::MaxContent { } });
}

void RenderTreeBuilder::List::updateItemMarker(RenderListItem& listItemRenderer)
{
    CheckedRef style = listItemRenderer.style();

    auto destroyExistingMarker = [&] {
        if (listItemRenderer.outsideMarker()) {
            // destroy() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG m_builder.destroy(*listItemRenderer.outsideMarker());
        } else if (listItemRenderer.markerRenderer()) {
            // destroyAndCleanUpAnonymousWrappers() deletes the renderer, so it cannot be protected.
            SUPPRESS_UNCHECKED_ARG m_builder.destroyAndCleanUpAnonymousWrappers(*listItemRenderer.markerRenderer(), nullptr);
        }
    };

    if (listItemRenderer.element() && listItemRenderer.element()->hasTagName(HTMLNames::fieldsetTag)) {
        destroyExistingMarker();
        return;
    }

    RefPtr styleImage = style->listStyleImage().tryStyleImage();
    auto hasListStyle = !style->listStyleType().isNone() || (styleImage && !styleImage->errorOccurred());

    // Without a ::marker style, and always for a ::before or ::after list item, computeMarkerStyle() builds one with
    // 'content: normal', which shows nothing without a list style.
    if (!hasListStyle && (is<PseudoElement>(listItemRenderer.element()) || !style->pseudoElementStyle({ PseudoElementType::Marker }))) {
        destroyExistingMarker();
        return;
    }

    auto newStyle = listItemRenderer.computeMarkerStyle();
    auto markerContentEnabled = listItemRenderer.pageSettings().cssMarkerContentEnabled;
    auto markerUsesContentProperty = listMarkerUsesContentProperty(newStyle, listItemRenderer.pageSettings());

    // css-content-3: `content: none` on the ::marker suppresses the marker box entirely, regardless
    // of list-style-type/image. Otherwise (css-lists-3 §3.3) a non-normal `content` generates the
    // marker box even without a list-style-image/type; only suppress when there is nothing to show.
    // (Gated on the CSSMarkerContent feature; when disabled, `content` on ::marker is ignored.)
    if ((markerContentEnabled && newStyle->content().isNone()) || (!markerUsesContentProperty && !hasListStyle)) {
        destroyExistingMarker();
        return;
    }

    // A list-style-position change moves the marker between two structurally different placements: an outside marker is
    // excluded and attaches directly to the list item, while an inside one is ordinary inline content that needs an
    // anonymous block when the list item's other children are block level. Only attach() makes that call, and it is not
    // consulted when the marker's parent happens to be unchanged, so rebuild rather than patch the placement in place.
    auto shouldBuildInlineMarker = newStyle->listStylePosition() == ListStylePosition::Inside;

    if (WeakPtr inlineMarker = listItemRenderer.markerRenderer(); inlineMarker && !listItemRenderer.outsideMarker()) {
        auto contentChanged = inlineMarker->style().content() != newStyle->content() || inlineMarker->style().listStyleImage() != newStyle->listStyleImage();
        if (shouldBuildInlineMarker && !contentChanged) {
            CheckedRef inlineMarkerRenderer = *inlineMarker;
            adjustStyleForInlineMarker(newStyle, listItemRenderer);
            inlineMarkerRenderer->setStyle(WTF::move(newStyle));
            if (CheckedPtr imageRenderer = dynamicDowncast<RenderListMarkerImage>(inlineMarkerRenderer->firstChild()))
                imageRenderer->setStyle(createStyleForInlineMarkerImage(protect(inlineMarkerRenderer->style()), listItemRenderer));
            else
                RenderTreeUpdater::GeneratedContent::updateStyleForContentRenderers(inlineMarkerRenderer, protect(inlineMarkerRenderer->style()));
            m_builder.addListItemNeedingMarkerUpdate(listItemRenderer);
            return;
        }
        // The renderer is destroyed by this call, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_builder.destroyAndCleanUpAnonymousWrappers(*inlineMarker, nullptr);
    }

    if (CheckedPtr markerRenderer = listItemRenderer.outsideMarker(); markerRenderer && markerRenderer->style().listStylePosition() != newStyle->listStylePosition()) {
        markerRenderer = nullptr;
        // destroyAndCleanUpAnonymousWrappers() deletes the renderer, so it cannot be protected.
        SUPPRESS_UNCHECKED_ARG m_builder.destroyAndCleanUpAnonymousWrappers(*listItemRenderer.outsideMarker(), nullptr);
    }

    if (CheckedPtr markerRenderer = listItemRenderer.outsideMarker()) {
        auto contentChanged = markerRenderer->style().content() != newStyle->content() || markerRenderer->style().unicodeBidi() != newStyle->unicodeBidi()
            || markerRenderer->style().listStyleType() != newStyle->listStyleType() || markerRenderer->style().listStyleImage() != newStyle->listStyleImage();
        adjustStyleForOutsideMarker(newStyle);
        markerRenderer->setStyle(WTF::move(newStyle));
        // list-style-type, the counter style it resolves to and the writing mode all decide the marker's text.
        m_builder.addListItemNeedingMarkerUpdate(listItemRenderer);

        if (contentChanged) {
            while (markerRenderer->firstChild()) {
                // destroy() deletes the renderer, so it cannot be protected.
                SUPPRESS_UNCHECKED_ARG m_builder.destroy(*markerRenderer->firstChild());
            }
            buildMarkerContentRenderers(*markerRenderer);
        } else {
            // Content unchanged but other style changed: refresh the generated image/quote children.
            RenderTreeUpdater::GeneratedContent::updateStyleForContentRenderers(*markerRenderer, protect(markerRenderer->style()));
        }
        // The outside marker never leaves the list item it was attached to.
        ASSERT(markerRenderer->parent() == &listItemRenderer);
        return;
    }

    if (shouldBuildInlineMarker) {
        buildInlineMarker(listItemRenderer, WTF::move(newStyle));
        return;
    }

    adjustStyleForOutsideMarker(newStyle);
    auto newMarkerRenderer = WebCore::createRenderer<RenderBlockFlow>(RenderObject::Type::BlockFlow, protect(listItemRenderer.document()), WTF::move(newStyle));
    newMarkerRenderer->initializeStyle();
    m_builder.addListItemNeedingMarkerUpdate(listItemRenderer);
    listItemRenderer.setMarkerRenderer(*newMarkerRenderer);
    // The outside marker is always the list item's first child and it takes no part in in-flow layout.
    m_builder.attach(listItemRenderer, WTF::move(newMarkerRenderer), protect(firstNonMarkerChild(listItemRenderer)));

    buildMarkerContentRenderers(*protect(listItemRenderer.outsideMarker()));
}

static RenderPtr<RenderText> createMarkerTextRenderer(Document& document)
{
    return WebCore::createRenderer<RenderText>(RenderObject::Type::Text, document, emptyString());
}

static CheckedRef<RenderBlock> parentForInlineMarker(RenderListItem& listItemRenderer, const RenderBoxModelObject& marker)
{
    if (auto* firstChild = dynamicDowncast<RenderBlock>(firstNonMarkerChild(listItemRenderer)); firstChild && !firstChild->isAnonymous())
        return listItemRenderer;
    auto firstFormattedLineRoot = RenderListItem::firstFormattedLineRootFor(listItemRenderer, marker);
    if (firstFormattedLineRoot.parent)
        return *firstFormattedLineRoot.parent;
    return listItemRenderer;
}

void RenderTreeBuilder::List::buildInlineMarker(RenderListItem& listItemRenderer, UniqueRef<Style::ComputedStyle>&& markerStyle)
{
    adjustStyleForInlineMarker(markerStyle, listItemRenderer);
    Ref document = listItemRenderer.document();
    auto newMarker = WebCore::createRenderer<RenderBoxModelObject>(RenderObject::Type::Inline, document, WTF::move(markerStyle));
    newMarker->initializeStyle();
    CheckedRef marker = *newMarker;
    CheckedRef markerParent = parentForInlineMarker(listItemRenderer, marker.get());
    m_builder.attach(markerParent.get(), WTF::move(newMarker), protect(firstNonMarkerChild(markerParent.get())));
    listItemRenderer.setMarkerRenderer(marker.get());
    // What the marker shows is only known once counter values resolve, so leave it to the builder to fill in when the
    // tree is done changing, the same way the marker box's content is filled in.
    m_builder.addListItemNeedingMarkerUpdate(listItemRenderer);

    if (marker->style().content().isData()) {
        RenderTreeUpdater::GeneratedContent::createContentRenderers(m_builder, marker.get(), protect(marker->style()), PseudoElementType::Marker);
        return;
    }

    // css-lists-3 §3.3: a list-style-image draws in place of the counter style's text, as an image of its own.
    if (RefPtr styleImage = marker->style().listStyleImage().tryStyleImage(); styleImage && !styleImage->errorOccurred()) {
        auto imageStyle = createStyleForInlineMarkerImage(protect(marker->style()), listItemRenderer);
        auto imageRenderer = WebCore::createRenderer<RenderListMarkerImage>(document, WTF::move(imageStyle), *styleImage);
        imageRenderer->initializeStyle();
        m_builder.attach(marker.get(), WTF::move(imageRenderer));
        return;
    }

    m_builder.attach(marker.get(), createMarkerTextRenderer(document));
}

void RenderTreeBuilder::List::buildMarkerContentRenderers(RenderBlockFlow& marker)
{
    ASSERT(!marker.firstChild());

    CheckedRef markerStyle = marker.style();
    Ref document = marker.document();

    if (!listMarkerUsesContentProperty(marker.style(), marker.pageSettings())) {
        // css-lists-3 §3.3: a list-style-image draws in place of the counter style's text, as an image of its own.
        if (RefPtr styleImage = markerStyle->listStyleImage().tryStyleImage(); styleImage && !styleImage->errorOccurred()) {
            auto imageStyle = Style::ComputedStyle::createStyleInheritingFromPseudoStyle(markerStyle);
            auto imageRenderer = WebCore::createRenderer<RenderListMarkerImage>(document, WTF::move(imageStyle), *styleImage);
            imageRenderer->initializeStyle();
            m_builder.attach(marker, WTF::move(imageRenderer));
            return;
        }

        // list-style-type text that needs renderers of its own, so inline layout can bidi-resolve it.
        // The text itself is only known once counter values resolve, so start empty and let
        // RenderListItem::updateMarkerContent() fill it in.
        m_builder.attach(marker, createMarkerTextRenderer(document));
        return;
    }

    RenderTreeUpdater::GeneratedContent::createContentRenderers(m_builder, marker, markerStyle, PseudoElementType::Marker);
}

}
