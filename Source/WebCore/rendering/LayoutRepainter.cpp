/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 *           (C) 2004 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2003, 2004, 2005, 2006, 2007, 2008, 2009 Apple Inc. All rights reserved.
 * Copyright (C) 2009 Google Inc. All rights reserved.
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
#include "LayoutRepainter.h"

#include "LocalFrameViewLayoutContext.h"
#include "RenderBox.h"
#include "RenderElement.h"
#include "RenderLayer.h"
#include "RenderLayerModelObject.h"
#include "RenderObjectInlines.h"

namespace WebCore {

LayoutRepainter::LayoutRepainter(RenderElement& renderer, std::optional<CheckForRepaint> checkForRepaintOverride, std::optional<ShouldAlwaysIssueFullRepaint> shouldAlwaysIssueFullRepaint, RepaintOutlineBounds repaintOutlineBounds)
    : m_renderer(renderer)
    , m_checkForRepaint(checkForRepaintOverride ? *checkForRepaintOverride == CheckForRepaint::Yes : m_renderer->checkForRepaintDuringLayout())
    , m_forceFullRepaint(shouldAlwaysIssueFullRepaint && *shouldAlwaysIssueFullRepaint == ShouldAlwaysIssueFullRepaint::Yes)
    , m_repaintOutlineBounds(repaintOutlineBounds)
{
    CheckedRef layoutContext = m_renderer->layoutContext();
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    auto defersRepaintsOfContent = box && box->isWritingModeRoot() && box->writingMode().isBlockFlipped() && !layoutContext->needsFullRepaint();
    if (!m_checkForRepaint && !defersRepaintsOfContent)
        return;

    CheckedPtr repaintContainer = m_renderer->containerForRepaint().renderer;
    if (CheckedPtr deferredRepaintContainer = layoutContext->deferredRepaintContainer(m_renderer, repaintContainer.get()))
        m_repaintContainer = deferredRepaintContainer.get();
    else
        m_repaintContainer = repaintContainer;

    if (m_checkForRepaint)
        m_oldRects = m_renderer->rectsForRepaintingAfterLayout(protect(m_repaintContainer).get(), m_repaintOutlineBounds);

    if (defersRepaintsOfContent && layoutContext->startDeferringRepaints(*box, repaintContainer.get())) {
        m_defersRepaintsOfContent = true;
        m_borderBoxSizeBeforeLayout = box->borderBoxSize();
    }
}

LayoutRepainter::LayoutRepainter(LayoutRepainter&& other)
    : m_renderer(other.m_renderer)
    , m_repaintContainer(WTF::move(other.m_repaintContainer))
    , m_oldRects(other.m_oldRects)
    , m_checkForRepaint(other.m_checkForRepaint)
    , m_forceFullRepaint(other.m_forceFullRepaint)
    , m_defersRepaintsOfContent(std::exchange(other.m_defersRepaintsOfContent, false))
    , m_borderBoxSizeBeforeLayout(other.m_borderBoxSizeBeforeLayout)
    , m_repaintOutlineBounds(other.m_repaintOutlineBounds)
{
}

LayoutRepainter::~LayoutRepainter()
{
    issueDeferredRepaints();
}

auto LayoutRepainter::issueDeferredRepaints() -> ContentMoved
{
    if (!std::exchange(m_defersRepaintsOfContent, false))
        return ContentMoved::No;

    CheckedRef root = downcast<RenderBox>(m_renderer);
    const auto deferredRepaints = protect(root->layoutContext())->stopDeferringRepaints(root);
    // The content is placed from the right or bottom edge, so a size change moves all of it.
    if (root->borderBoxSize() != m_borderBoxSizeBeforeLayout) {
        if (root->hasSelfPaintingLayer())
            protect(root->layer())->setRepaintStatus(RepaintStatus::NeedsFullRepaint);
        return ContentMoved::Yes;
    }

    CheckedPtr repaintContainer = m_repaintContainer ? m_repaintContainer.get() : &root->view();
    for (auto& deferredRepaint : deferredRepaints)
        root->repaintDeferredRect(repaintContainer.get(), deferredRepaint.rect, deferredRepaint.clipRepaintToLayer);
    return ContentMoved::No;
}

bool LayoutRepainter::repaintAfterLayout()
{
    auto contentMoved = issueDeferredRepaints();
    if (!m_checkForRepaint)
        return false;

    auto requiresFullRepaint = m_forceFullRepaint || contentMoved == ContentMoved::Yes || m_renderer->selfNeedsLayout() ? RequiresFullRepaint::Yes : RequiresFullRepaint::No;
    // Outline bounds are not used if we're doing a full repaint.
    auto newRects = m_renderer->rectsForRepaintingAfterLayout(protect(m_repaintContainer).get(), (requiresFullRepaint == RequiresFullRepaint::Yes) ? RepaintOutlineBounds::No : m_repaintOutlineBounds);
    return m_renderer->repaintAfterLayoutIfNeeded(m_repaintContainer.get(), requiresFullRepaint, m_oldRects, newRects);
}

} // namespace WebCore
