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
#include "FrameGeometrySyncData.h"

#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FrameGeometrySyncData);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(FrameViewportInfo);

bool operator==(const FrameGeometrySyncData& a, const FrameGeometrySyncData& b)
{
    if (a.contentsSize != b.contentsSize)
        return false;

    if (a.childrenFrameLayoutInfo.size() != b.childrenFrameLayoutInfo.size())
        return false;

    for (auto& [frameID, layoutInfo] : borrow(a.childrenFrameLayoutInfo)) {
        RefPtr otherLayoutInfo = b.childrenFrameLayoutInfo.get(frameID);
        if (!otherLayoutInfo || *otherLayoutInfo != layoutInfo.get())
            return false;
    }

    return true;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, const FrameRectAndZoom& data)
{
    WTF::TextStream::GroupScope scope(ts);
    ts << "FrameRectAndZoom"_s;
    ts.dumpProperty("rect"_s, data.rect);
    ts.dumpProperty("ownerZoom"_s, data.ownerZoom);
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, const FrameGeometrySyncData& data)
{
    WTF::TextStream::GroupScope scope(ts);
    ts << "FrameGeometrySyncData"_s;
    ts.dumpProperty("contentsSize"_s, data.contentsSize);
    ts.dumpProperty("childrenFrameLayoutInfo"_s, data.childrenFrameLayoutInfo);
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, const FrameViewportInfo& data)
{
    WTF::TextStream::GroupScope scope(ts);
    ts << "FrameViewportInfo"_s;
    ts.dumpProperty("layoutViewportRect"_s, data.layoutViewportRect);
    ts.dumpProperty("scrollPosition"_s, data.scrollPosition);
    return ts;
}

} // namespace WebCore
