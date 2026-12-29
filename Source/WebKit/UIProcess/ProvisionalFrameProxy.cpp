/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "ProvisionalFrameProxy.h"

#include "FrameProcess.h"
#include "ProvisionalFrameCreationParameters.h"
#include "VisitedLinkStore.h"
#include "WebFrameMessages.h"
#include "WebFrameProxy.h"
#include "WebPageInspectorController.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ProvisionalFrameProxy);

ProvisionalFrameProxy::ProvisionalFrameProxy(WebFrameProxy& frame, Ref<FrameProcess>&& frameProcess, CommitTiming commitTiming, WebCore::NavigationIdentifier navigationID)
    : m_frame(frame)
    , m_frameProcess(WTF::move(frameProcess))
    , m_visitedLinkStore(frame.page()->visitedLinkStore())
    , m_navigationID(navigationID)
{
    Ref process = this->process();
    auto parameters = frame.provisionalFrameCreationParameters(std::nullopt, frame.layerHostingContextIdentifier(), commitTiming);
    process->send(Messages::WebFrame::CreateProvisionalFrame(parameters), frame.frameID());

    // While a child still lives in its parent's process, the parent holds a LocalFrame (not a
    // RemoteFrame) for it, so ask the parent process to sync FrameRectAndZoom during the load.
    if (!frame.isMainFrame()) {
        if (RefPtr parent = frame.parentFrame(); parent && &parent->process() == &frame.process()) {
            Ref parentProcess = parent->process();
            m_rectSyncProcess = parentProcess.get();
            parentProcess->send(Messages::WebFrame::SetShouldSyncFrameRectAndZoom(true), frame.frameID());
        }
    }
}

ProvisionalFrameProxy::~ProvisionalFrameProxy()
{
    if (RefPtr rectSyncProcess = std::exchange(m_rectSyncProcess, nullptr))
        rectSyncProcess->send(Messages::WebFrame::SetShouldSyncFrameRectAndZoom(false), m_frame->frameID());

    if (!m_frameProcess)
        return;

    if (RefPtr page = m_frame->page())
        page->inspectorController().willDestroyProvisionalFrame(*this);

    Ref frame = m_frame;
    Ref process = this->process();
    process->send(Messages::WebFrame::DestroyProvisionalFrame(), frame->frameID());
}

RefPtr<FrameProcess> ProvisionalFrameProxy::takeFrameProcess()
{
    ASSERT(m_frameProcess);
    return std::exchange(m_frameProcess, nullptr).releaseNonNull();
}

WebProcessProxy& ProvisionalFrameProxy::process() const LIFETIME_BOUND
{
    ASSERT(m_frameProcess);
    return m_frameProcess->process();
}

} // namespace WebKit
