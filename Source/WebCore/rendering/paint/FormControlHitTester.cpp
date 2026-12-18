/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2008-2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2010-2014 Google Inc. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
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
#include "FormControlHitTester.h"

#include "BlockHitTester.h"
#include "HTMLInputElement.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "HTMLTextAreaElement.h"
#include "HitTestLocation.h"
#include "HitTestResult.h"
#include "RenderBoxInlines.h"
#include "RenderListBox.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "Scrollbar.h"
#include "TextControlInnerElements.h"

namespace WebCore {
namespace Paint {

bool FormControlHitTester::hitTestListBox(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction hitTestAction)
{
    CheckedRef listBox = downcast<RenderListBox>(box.renderer());
    if (!BlockHitTester::hitTestAtOrigin(downcast<DisplayIterator::BlockBox>(box), request, result, locationInContainer, origin, hitTestAction))
        return false;
    ASSERT(listBox->selectStateIsCurrent());
    auto& items = listBox->selectState().items;
    int size = listBox->numItems();

    for (int i = 0; i < size; ++i) {
        if (!listBox->itemBoundingBoxRect(origin, i).contains(locationInContainer.point()))
            continue;
        if (RefPtr node = items[i].element) {
            result.setInnerNode(node.get());
            if (!result.innerNonSharedNode())
                result.setInnerNonSharedNode(node.get());
            result.setLocalPoint(locationInContainer.point() - toLayoutSize(origin));
            break;
        }
    }

    return true;
}

bool FormControlHitTester::hitTestTextControlMultiLine(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction hitTestAction)
{
    CheckedRef textControl = downcast<RenderTextControlMultiLine>(box.renderer());
    if (!BlockHitTester::hitTestAtOrigin(downcast<DisplayIterator::BlockBox>(box), request, result, locationInContainer, origin, hitTestAction))
        return false;

    if (BlockHitTester::isPointInOverflowControl(textControl, result, locationInContainer.point(), origin))
        return true;

    CheckedPtr innerTextRenderer = textControl->innerTextRenderer();
    if (result.innerNode() == &textControl->textAreaElement() || (innerTextRenderer && result.innerNode() == innerTextRenderer->element()))
        textControl->hitInnerTextElement(result, locationInContainer.point(), origin);

    return true;
}

bool FormControlHitTester::hitTestTextControlSingleLine(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction hitTestAction)
{
    CheckedRef textControl = downcast<RenderTextControlSingleLine>(box.renderer());
    if (!BlockHitTester::hitTestAtOrigin(downcast<DisplayIterator::BlockBox>(box), request, result, locationInContainer, origin, hitTestAction))
        return false;

    // Say that we hit the inner text element if
    //  - we hit a node inside the inner text element,
    //  - we hit the <input> element (e.g. we're over the border or padding), or
    //  - we hit regions not in any decoration buttons.
    CheckedPtr containerRenderer = textControl->containerRenderer();
    CheckedPtr innerTextRenderer = textControl->innerTextRenderer();
    RefPtr innerText = innerTextRenderer ? innerTextRenderer->element() : nullptr;
    if (result.innerNode()->isDescendantOf(innerText.get()) || result.innerNode() == &textControl->inputElement() || (containerRenderer && containerRenderer->element() == result.innerNode())) {
        LayoutPoint pointInParent = locationInContainer.point();
        if (CheckedPtr innerBlockRenderer = textControl->innerBlockRenderer(); containerRenderer && innerBlockRenderer) {
            pointInParent -= toLayoutSize(innerBlockRenderer->location());
            pointInParent -= toLayoutSize(containerRenderer->location());
        }
        textControl->hitInnerTextElement(result, pointInParent, origin);
    }
    return true;
}

bool FormControlHitTester::isPointInListBoxScrollbar(const RenderListBox& listBox, HitTestResult& result, const LayoutPoint& locationInContainer, const LayoutPoint& accumulatedOffset)
{
    RefPtr activeScrollbar = listBox.verticalScrollbar();
    if (!activeScrollbar)
        activeScrollbar = listBox.horizontalScrollbar();

    if (!activeScrollbar || !activeScrollbar->shouldParticipateInHitTesting())
        return false;

    auto scrollbarRect = listBox.rectForScrollbar(*activeScrollbar);
    scrollbarRect.moveBy(accumulatedOffset);

    if (!scrollbarRect.contains(locationInContainer))
        return false;

    result.setScrollbar(WTF::move(activeScrollbar));
    return true;
}

} // namespace Paint
} // namespace WebCore
