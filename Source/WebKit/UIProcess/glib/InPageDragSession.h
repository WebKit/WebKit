/*
 * Copyright (C) 2014, 2026 Igalia S.L.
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

#pragma once

#if ENABLE(DRAG_SUPPORT)

#include <WebCore/DragActions.h>
#include <WebCore/IntPoint.h>
#include <WebCore/SelectionData.h>
#include <memory>
#include <wtf/OptionSet.h>

namespace WebKit {

class NativeWebMouseEvent;
class WebPageProxy;

class InPageDragSession {
public:
    void begin(WebPageProxy&, WebCore::SelectionData&&, OptionSet<WebCore::DragOperation>);
    void cancel(WebPageProxy&);
    bool handleMouseEvent(WebPageProxy&, const NativeWebMouseEvent&);

private:
    void drop(WebPageProxy&);

    std::unique_ptr<WebCore::SelectionData> m_selectionData;
    OptionSet<WebCore::DragOperation> m_operationMask;
    WebCore::IntPoint m_clientPosition;
    WebCore::IntPoint m_globalPosition;
    bool m_didMove { false };
};

} // namespace WebKit

#endif // ENABLE(DRAG_SUPPORT)
