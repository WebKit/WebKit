/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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
#include "RenderAttachment.h"

#if ENABLE(ATTACHMENT_ELEMENT)

#include "ContainerNodeInlines.h"
#include "DisplayIteratorBox.h"
#include "FloatRect.h"
#include "FloatRoundedRect.h"
#include "FrameSelection.h"
#include "HTMLAttachmentElement.h"
#include "NaturalDimensions.h"
#include "PaintDispatcher.h"
#include "RenderBoxInlines.h"
#include "RenderChildIterator.h"
#include "RenderObjectInlines.h"
#include "RenderTheme.h"
#include "StyleComputedStyle+SettersInlines.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderAttachment);

RenderAttachment::RenderAttachment(HTMLAttachmentElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderReplaced(Type::Attachment, element, WTF::move(style), LayoutSize())
    , m_isWideLayout(element.isWideLayout())
{
    ASSERT(isRenderAttachment());
#if ENABLE(SERVICE_CONTROLS)
    m_hasShadowControls = element.isImageMenuEnabled();
#endif
}

RenderAttachment::~RenderAttachment() = default;

NODELETE HTMLAttachmentElement& RenderAttachment::attachmentElement() const
{
    return downcast<HTMLAttachmentElement>(nodeForNonAnonymous());
}

LayoutSize RenderAttachment::layoutWideLayoutAttachmentOnly()
{
    if (auto* wideLayoutShadowElement = attachmentElement().wideLayoutShadowContainer()) {
        if (CheckedPtr wideLayoutShadowRenderer = downcast<RenderBox>(wideLayoutShadowElement->renderer())) {
            if (wideLayoutShadowRenderer->needsLayout())
                wideLayoutShadowRenderer->layout();
            ASSERT(!wideLayoutShadowRenderer->needsLayout());
            return wideLayoutShadowRenderer->borderBoxSize();
        }
    }
    return { };
}

void RenderAttachment::layout()
{
    if (auto size = layoutWideLayoutAttachmentOnly(); !size.isEmpty()) {
        setNaturalSize(size);
        RenderReplaced::layout();
        if (hasShadowContent())
            layoutShadowContent(naturalSizeWithDefaultObjectSizeFallback());
        return;
    }

    LayoutSize newNaturalSize = theme().attachmentIntrinsicSize(*this);

    if (!theme().attachmentShouldAllowWidthToShrink(*this)) {
        m_minimumIntrinsicWidth = std::max(m_minimumIntrinsicWidth, newNaturalSize.width());
        newNaturalSize.setWidth(m_minimumIntrinsicWidth);
    }

    setNaturalSize(newNaturalSize);

    RenderReplaced::layout();
    
    if (hasShadowContent())
        layoutShadowContent(newNaturalSize);
}

bool RenderAttachment::shouldDrawBorder() const
{
    if (style().usedAppearance() == StyleAppearance::BorderlessAttachment)
        return false;
    return m_shouldDrawBorder;
}

void RenderAttachment::setSelectionState(HighlightState state)
{
    RenderReplaced::setSelectionState(state);

    // HTMLAttachmentElement::HighlightState is duck-typed to match these RenderObject::HighlightState underlying values.
    static_assert(uint8_t(HTMLAttachmentElement::HighlightState::None) == uint8_t(RenderObject::HighlightState::None));
    static_assert(uint8_t(HTMLAttachmentElement::HighlightState::Start) == uint8_t(RenderObject::HighlightState::Start));
    static_assert(uint8_t(HTMLAttachmentElement::HighlightState::Inside) == uint8_t(RenderObject::HighlightState::Inside));
    static_assert(uint8_t(HTMLAttachmentElement::HighlightState::End) == uint8_t(RenderObject::HighlightState::End));
    static_assert(uint8_t(HTMLAttachmentElement::HighlightState::Both) == uint8_t(RenderObject::HighlightState::Both));
    protect(attachmentElement())->addSelectionClasses(HTMLAttachmentElement::HighlightState(uint8_t(state)));
}

void RenderAttachment::paintReplaced(PaintInfo& paintInfo, const LayoutPoint& offset) const
{
    ASSERT(!isSkippedContentRoot(*this));

    if (paintInfo.phase != PaintPhase::Selection || !hasVisibleBoxDecorations() || !style().hasUsedAppearance())
        return;

    auto paintRect = borderBoxRect();
    paintRect.moveBy(offset);

    theme().paint(*this, paintInfo, paintRect);
}

void RenderAttachment::layoutShadowContent(const LayoutSize& size)
{
    for (CheckedRef renderBox : childrenOfType<RenderBox>(*this)) {
        CheckedRef style = renderBox->mutableStyle();
        style->setHeight(Style::PreferredSize::Fixed { size.height() });
        style->setWidth(Style::PreferredSize::Fixed { size.width() });
        renderBox->setNeedsLayout(MarkingBehavior::OnlyThis);
        renderBox->layout();
    }
}

bool RenderAttachment::paintWideLayoutAttachmentOnly(const PaintInfo& paintInfo, const LayoutPoint& offset) const
{
    if (paintInfo.phase != PaintPhase::Foreground && paintInfo.phase != PaintPhase::Selection)
        return false;

    if (auto* wideLayoutShadowElement = attachmentElement().wideLayoutShadowContainer()) {
        if (CheckedPtr wideLayoutShadowRenderer = wideLayoutShadowElement->renderer()) {
            auto shadowBox = DisplayIterator::boxFor(downcast<RenderBox>(*wideLayoutShadowRenderer));
            auto shadowPaintInfo = paintInfo;
            shadowPaintInfo.updateSubtreePaintRootForChildren(this);
            for (PaintPhase phase : { PaintPhase::BlockBackground, PaintPhase::ChildBlockBackgrounds, PaintPhase::Float, PaintPhase::Foreground, PaintPhase::Outline }) {
                shadowPaintInfo.phase = phase;
                Paint::paint(*shadowBox, shadowPaintInfo, offset + shadowBox->offsetInParent());
            }
        }

        protect(attachmentElement())->requestWideLayoutIconIfNeeded();
        return true;
    }
    return false;
}

NaturalDimensions RenderAttachment::zoomedNaturalDimensions() const
{
    return NaturalDimensions::fixed(FloatSize { naturalSizeWithDefaultObjectSizeFallback() });
}

} // namespace WebCore

#endif
