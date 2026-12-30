/*
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (c) 2023, 2024 Igalia S.L.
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
#include "RenderSVGResourceContainer.h"

#include "ContainerNodeInlines.h"
#include "RenderLayer.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderSVGModelObjectInlines.h"
#include "RenderSVGRoot.h"
#include "SVGElement.h"
#include "SVGElementTypeHelpers.h"
#include "SVGResourceElementClient.h"
#include "SVGVisitedElementTracking.h"
#include <wtf/Borrow.h>
#include <wtf/SetForScope.h>
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSVGResourceContainer);

RenderSVGResourceContainer::RenderSVGResourceContainer(Type type, SVGElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderSVGHiddenContainer(type, element, WTF::move(style), SVGModelObjectFlag::IsResourceContainer)
    , m_id(element.getIdAttribute())
{
    ASSERT(isRenderSVGResourceContainer());
    ASSERT(SVGElement::isResourceContainerTagName(element.tagQName()));
}

RenderSVGResourceContainer::~RenderSVGResourceContainer() = default;

void RenderSVGResourceContainer::layout()
{
    invalidateCache();
    RenderSVGHiddenContainer::layout();
    repaintAllClients();
}

void RenderSVGResourceContainer::willBeDestroyed()
{
    m_registered = false;
    if (!renderTreeBeingDestroyed())
        repaintAllClients();
    RenderSVGHiddenContainer::willBeDestroyed();
}

void RenderSVGResourceContainer::insertedIntoTree()
{
    RenderSVGHiddenContainer::insertedIntoTree();

    if (!m_registered) {
        m_registered = true;
        registerResource();
    }
}

void RenderSVGResourceContainer::idChanged()
{
    // Clients resolved this resource under the old id and may now resolve elsewhere or to nothing.
    // Notify them to drop any cached resolution and repaint.
    repaintAllClients();

    // Remove old id, that is guaranteed to be present in cache.
    m_id = element().getIdAttribute();

    registerResource();
}

static inline void notifyResourceChanged(SVGElement& element)
{
    static NeverDestroyed<SVGVisitedElementTracking::VisitedSet> s_visitedSet;

    SVGVisitedElementTracking recursionTracking(s_visitedSet, SVGVisitedElementTracking::ForgetVisitedElement::WhenOutermostScopeEnds);
    if (recursionTracking.isVisiting(element))
        return;

    SVGVisitedElementTracking::Scope recursionScope(recursionTracking, element);

    for (CheckedPtr cssClient : element.referencingCSSClients()) {
        if (!cssClient)
            continue;
        cssClient->resourceChanged(element);
    }
}

void RenderSVGResourceContainer::registerResource()
{
    Ref treeScope = this->treeScopeForSVGReferences();
    if (!treeScope->isIdOfPendingSVGResource(m_id))
        return;

    bool needsRepaintAllClients = false;
    auto elements = copyToVectorOf<Ref<SVGElement>>(treeScope->removePendingSVGResource(m_id));
    for (auto& element : borrow(elements)) {
        ASSERT(element->hasPendingResources());
        if (CheckedPtr clientRenderer = element->renderer()) {
            Ref svgElement = this->element();
            needsRepaintAllClients |= clientRenderer->addReferencedSVGResourceIfNeeded(svgElement.get(), m_id);
        }
        treeScope->clearHasPendingSVGResourcesIfPossible(element);
        notifyResourceChanged(element.get());
    }
    // If we were appended after the render tree was created and we had pending clients then repaint them.
    if (needsRepaintAllClients)
        repaintAllClients();
}

void RenderSVGResourceContainer::repaintAllClients() const
{
    Ref svgElement = element();
    notifyResourceChanged(svgElement.get());
}

}
