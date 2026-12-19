/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CanvasFilterContextSwitcher.h"

#include "CanvasLayerContextSwitcher.h"
#include "CanvasRenderingContext2DBase.h"
#include "FloatRect.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CanvasFilterContextSwitcher);

std::unique_ptr<CanvasFilterContextSwitcher> CanvasFilterContextSwitcher::create(CanvasRenderingContext2DBase& context, const FloatRect& bounds)
{
    if (context.state().filter.isNone())
        return nullptr;

    auto filter = context.createFilter(bounds);
    if (!filter)
        return nullptr;

    return makeUnique<CanvasFilterContextSwitcher>(context, bounds, WTF::move(filter));
}

CanvasFilterContextSwitcher::CanvasFilterContextSwitcher(CanvasRenderingContext2DBase& context, const FloatRect& bounds, RefPtr<Filter>&& filter)
    : m_context(context)
    , m_contextOldTargetSwitcher(context.state().targetSwitcher)
{
    // Only use the new target switcher if it's non-null. Otherwise keep using the old one.
    if (auto targetSwitcher = CanvasLayerContextSwitcher::create(context, bounds, WTF::move(filter)))
        protect(m_context)->setTargetSwitcherForDraw(WTF::move(targetSwitcher));
}

CanvasFilterContextSwitcher::~CanvasFilterContextSwitcher()
{
<<<<<<< HEAD
    protect(m_context)->setTargetSwitcherForDraw(WTF::move(m_contextOldTargetSwitcher));
=======
    if (RefPtr targetSwitcher = std::exchange(m_context->modifiableState().targetSwitcher, WTF::move(m_contextOldTargetSwitcher)))
        context()->checkOrigin(targetSwitcher->filter());
>>>>>>> b0d7ffb5e1db (Canvas should be tainted after drawing a filter which has cross domain <feimage> effect)
}

FloatRect CanvasFilterContextSwitcher::expandedBounds() const
{
    return protect(protect(m_context)->state().targetSwitcher)->expandedBounds();
}

} // namespace WebCore
