/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "RenderTreeUpdaterElementState.h"

#include "ElementInlines.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLNames.h"
#include "HTMLProgressElement.h"
#include "HTMLTableCellElement.h"
#include "HTMLTableColElement.h"
#include "RenderImage.h"
#include "RenderProgress.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "StyleComputedStyle+GettersInlines.h"

#if ENABLE(MATHML)
#include "MathMLElement.h"
#endif

namespace WebCore {

void RenderTreeUpdater::ElementState::update(const Element& element, RenderElement& renderer)
{
    if (CheckedPtr tableCell = dynamicDowncast<RenderTableCell>(renderer)) {
        updateTableCell(element, *tableCell);
        return;
    }
    if (CheckedPtr tableCol = dynamicDowncast<RenderTableCol>(renderer)) {
        updateTableCol(element, *tableCol);
        return;
    }
    if (CheckedPtr progress = dynamicDowncast<RenderProgress>(renderer)) {
        updateProgress(element, *progress);
        return;
    }
    if (CheckedPtr image = dynamicDowncast<RenderImage>(renderer)) {
        updateImage(element, *image);
        return;
    }
}

void RenderTreeUpdater::ElementState::updateImage(const Element& element, RenderImage& image)
{
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element)) {
        image.setAltText(imageElement->altText(), imageElement->hasAttributeWithoutSynchronization(HTMLNames::altAttr));
        return;
    }
    if (RefPtr inputElement = dynamicDowncast<HTMLInputElement>(element)) {
        image.setAltText(inputElement->altText(), false);
        return;
    }
    image.setAltText({ }, false);
}

void RenderTreeUpdater::ElementState::updateProgress(const Element& element, RenderProgress& progress)
{
    if (RefPtr progressElement = dynamicDowncast<HTMLProgressElement>(element))
        progress.setPosition(progressElement->position());
}

void RenderTreeUpdater::ElementState::updateTableCell(const Element& element, RenderTableCell& tableCell)
{
    if (RefPtr cellElement = dynamicDowncast<HTMLTableCellElement>(element)) {
        tableCell.setSpans(cellElement->colSpan(), cellElement->rowSpan());
        tableCell.setHasNowrapAttribute(cellElement->hasAttributeWithoutSynchronization(HTMLNames::nowrapAttr));
        return;
    }
#if ENABLE(MATHML)
    if (RefPtr mathMLElement = dynamicDowncast<MathMLElement>(element)) {
        tableCell.setSpans(mathMLElement->colSpan(), mathMLElement->rowSpan());
        return;
    }
#endif
}

void RenderTreeUpdater::ElementState::updateTableCol(const Element& element, RenderTableCol& tableCol)
{
    RefPtr colElement = dynamicDowncast<HTMLTableColElement>(element);
    tableCol.setSpan(colElement ? colElement->span() : 1);
}

} // namespace WebCore
