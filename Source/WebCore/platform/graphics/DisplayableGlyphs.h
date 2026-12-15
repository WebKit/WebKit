/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/DisplayList.h>
#include <WebCore/FontCascade.h>
#include <WebCore/TextShapingResult.h>
#include <wtf/RefPtr.h>

namespace WebCore {

// A DisplayableGlyphs lives as long as its shaped-text cache entry, and so do its display lists. The entry goes
// away when the cache evicts it or is cleared: when the main frame navigates (Page::didCommitLoad()), when
// GlyphDisplayListCache is cleared, and when FontCache purges or releases memory.
struct DisplayableGlyphs {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(DisplayableGlyphs);
public:
    TextShapingResult textShapingResult;

    // Recorded and replayed by CanvasRenderingContext2DBase::drawTextUnchecked(). Canvas records with
    // CustomFontNotReadyAction::UseFallbackIfFontNotReady and keeps lists that change the fill or stroke
    // color, so text boxes can't use it.
    RefPtr<const DisplayList::DisplayList> canvasDisplayList;
    GlyphDisplayListParameters canvasDisplayListParameters;

    // Recorded by FontCascade::displayListForTextRunReusingShapedText() for GlyphDisplayListCache, and reused
    // by every text box that paints this text. It only ever holds plain glyph drawing.
    RefPtr<const DisplayList::DisplayList> textBoxDisplayList;
    GlyphDisplayListParameters textBoxDisplayListParameters;
};

} // namespace WebCore
