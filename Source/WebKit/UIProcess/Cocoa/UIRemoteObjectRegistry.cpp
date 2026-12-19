/*
* Copyright (C) 2013-2019 Apple Inc. All rights reserved.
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
#include "UIRemoteObjectRegistry.h"

#include "RemoteObjectInvocation.h"
#include "RemoteObjectRegistryMessages.h"
#include "UserData.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(UIRemoteObjectRegistry);

RefPtr<ProcessThrottler::BackgroundActivity> UIRemoteObjectRegistry::backgroundActivity(ASCIILiteral name)
{
    if (RefPtr page = m_page.get())
        return protect(protect(page->legacyMainFrameProcess())->throttler())->backgroundActivity(name);
    return nullptr;
}

UIRemoteObjectRegistry::UIRemoteObjectRegistry(_WKRemoteObjectRegistry *remoteObjectRegistry, WebPageProxy& page)
    : RemoteObjectRegistry(remoteObjectRegistry)
    , m_page(page)
{
}

UIRemoteObjectRegistry::~UIRemoteObjectRegistry() = default;

void UIRemoteObjectRegistry::sendInvocation(const RemoteObjectInvocation& invocation)
{
    RefPtr page = m_page.get();
    if (!page)
        return;

    // For backward-compatibility, support invoking injected bundle methods before having done any load in the WebView.
    page->launchInitialProcessIfNecessary();

    RemoteObjectRegistry::sendInvocation(invocation);
}

template<typename M> void UIRemoteObjectRegistry::sendMessage(M&& message)
{
    if (RefPtr page = m_page.get())
        protect(page->legacyMainFrameProcess())->send(WTF::move(message), page->webPageIDInMainFrameProcess().toUInt64());
}

void UIRemoteObjectRegistry::send(Messages::RemoteObjectRegistry::InvokeMethod&& message)
{
    sendMessage(WTF::move(message));
}

void UIRemoteObjectRegistry::send(Messages::RemoteObjectRegistry::CallReplyBlock&& message)
{
    sendMessage(WTF::move(message));
}

void UIRemoteObjectRegistry::send(Messages::RemoteObjectRegistry::ReleaseUnusedReplyBlock&& message)
{
    sendMessage(WTF::move(message));
}

void UIRemoteObjectRegistry::addPendingReply(uint64_t replyID)
{
    ASSERT(!m_pendingReplies.contains(replyID));
    m_pendingReplies.add(replyID, backgroundActivity("RemoteObjectRegistry invocation"_s));
}

void UIRemoteObjectRegistry::removePendingReply(uint64_t replyID)
{
    bool wasRemoved = m_pendingReplies.remove(replyID);
    ASSERT_UNUSED(wasRemoved, wasRemoved);
}

} // namespace WebKit
