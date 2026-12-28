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

#include "config.h"
#include "InPageDragSession.h"

#if ENABLE(DRAG_SUPPORT)

#include "NativeWebMouseEvent.h"
#include "SandboxExtension.h"
#include "WebPageProxy.h"
#include <WebCore/DoublePoint.h>
#include <WebCore/DragData.h>
#include <WebCore/ShareableBitmap.h>
#include <wtf/StdLibExtras.h>

namespace WebKit {
using namespace WebCore;

void InPageDragSession::begin(WebPageProxy& page, SelectionData&& selectionData, OptionSet<DragOperation> operationMask)
{
    cancel(page);

    if (RefPtr image = selectionData.image()) {
        // A ShareableBitmap received over IPC can't be sent again, so a copy is needed to resend with each drag update.
        // FIXME: Consider not sending the image back to the WebProcess.
        RefPtr copy = ShareableBitmap::create({ image->size(), image->colorSpace(), image->pixelFormat() });
        if (copy && copy->sizeInBytes() == image->sizeInBytes())
            memcpySpan(copy->mutableSpan(), image->span());
        else
            copy = nullptr;
        selectionData.setImage(WTF::move(copy));
    }

    selectionData.clearFilenames();

    m_selectionData = makeUnique<SelectionData>(WTF::move(selectionData));
    m_operationMask = operationMask;
    m_didMove = false;
    page.resetCurrentDragInformation();

    auto& mouseEventQueue = page.mouseEventQueue();
    auto release = mouseEventQueue.findIf([](auto& event) {
        return event->type() == WebEventType::MouseUp;
    });
    bool isReleased = release != mouseEventQueue.end();
    if (isReleased) {
        m_clientPosition = roundedIntPoint((*release)->position());
        m_globalPosition = roundedIntPoint((*release)->globalPosition());
    }

    // The first update only dispatches dragenter, so a second one is needed for dragover.
    DragData dragData(m_selectionData.get(), m_clientPosition, m_globalPosition, m_operationMask);
    page.dragEntered(dragData);
    page.dragUpdated(dragData);

    if (isReleased)
        drop(page);
}

void InPageDragSession::cancel(WebPageProxy& page)
{
    if (!m_selectionData)
        return;

    page.doAfterProcessingAllPendingDragUpdates([selectionData = std::exchange(m_selectionData, nullptr)] { });
}

bool InPageDragSession::handleMouseEvent(WebPageProxy& page, const NativeWebMouseEvent& event)
{
    auto type = event.type();
    if (type != WebEventType::MouseMove && type != WebEventType::MouseUp)
        return false;

    auto clientPosition = roundedIntPoint(event.position());
    if (type == WebEventType::MouseMove || clientPosition != m_clientPosition)
        m_didMove = true;
    m_clientPosition = clientPosition;
    m_globalPosition = roundedIntPoint(event.globalPosition());

    if (!m_selectionData)
        return false;

    if (m_didMove) {
        DragData dragData(m_selectionData.get(), m_clientPosition, m_globalPosition, m_operationMask);
        page.dragUpdated(dragData);
    }

    if (type == WebEventType::MouseUp)
        drop(page);
    return true;
}

void InPageDragSession::drop(WebPageProxy& page)
{
    // Pending updates still point to the selection data, so it is moved to the callback and not copied.
    page.doAfterProcessingAllPendingDragUpdates([page = Ref { page }, selectionData = std::exchange(m_selectionData, nullptr), operationMask = m_operationMask, clientPosition = m_clientPosition, globalPosition = m_globalPosition] {
        DragData dragData(selectionData.get(), clientPosition, globalPosition, operationMask);
        OptionSet<DragOperation> operation;
        if (auto currentOperation = page->currentDragOperation()) {
            operation.add(*currentOperation);
            page->performDragOperation(dragData, { }, { }, { });
        } else
            page->dragExited(dragData);
        page->dragEnded(clientPosition, globalPosition, operation);
    });
}

} // namespace WebKit

#endif // ENABLE(DRAG_SUPPORT)
