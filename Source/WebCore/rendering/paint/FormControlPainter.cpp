/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
 * Copyright (C) 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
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
#include "FormControlPainter.h"

#include "PaintInfo.h"
#include "RenderElementStyleInlines.h"
#include "RenderFileUploadControl.h"
#include "RenderListBox.h"
#include "Scrollbar.h"

namespace WebCore {
namespace Paint {

bool FormControlPainter::paintsPartsAroundBlock(const RenderBlock& block)
{
    return is<RenderListBox>(block) || is<RenderFileUploadControl>(block);
}

bool FormControlPainter::paintBeforeBlock(RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (block.usedStyle().visibility() != UsedVisibility::Visible)
        return false;

    if (CheckedPtr listBox = dynamicDowncast<RenderListBox>(block)) {
        if (paintInfo.phase == PaintPhase::Foreground) {
            listBox->paintItem(paintInfo, paintOffset, [&](PaintInfo& paintInfo, const LayoutPoint& paintOffset, int listItemIndex) {
                listBox->paintItemForeground(paintInfo, paintOffset, listItemIndex);
            });
        }
        return true;
    }

    if (!paintInfo.context().paintingDisabled())
        downcast<RenderFileUploadControl>(block).paintControl(paintInfo, paintOffset);
    return true;
}

void FormControlPainter::paintAfterBlock(RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    CheckedPtr listBox = dynamicDowncast<RenderListBox>(block);
    if (!listBox)
        return;

    switch (paintInfo.phase) {
    // Depending on whether we have overlay scrollbars they
    // get rendered in the foreground or background phases
    case PaintPhase::Foreground:
        if (protect(listBox->m_scrollbar)->isOverlayScrollbar())
            listBox->paintScrollbar(paintInfo, paintOffset, protect(*listBox->m_scrollbar));
        break;
    case PaintPhase::BlockBackground:
        if (!protect(listBox->m_scrollbar)->isOverlayScrollbar())
            listBox->paintScrollbar(paintInfo, paintOffset, protect(*listBox->m_scrollbar));
        break;
    case PaintPhase::ChildBlockBackground:
    case PaintPhase::ChildBlockBackgrounds:
        listBox->paintItem(paintInfo, paintOffset, [&](PaintInfo& paintInfo, const LayoutPoint& paintOffset, int listItemIndex) {
            listBox->paintItemBackground(paintInfo, paintOffset, listItemIndex);
        });
        break;
    default:
        break;
    }
}

} // namespace Paint
} // namespace WebCore
