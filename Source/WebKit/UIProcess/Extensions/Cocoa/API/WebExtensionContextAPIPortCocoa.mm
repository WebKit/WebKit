/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#import "config.h"
#import "WebExtensionContext.h"
#import <wtf/Borrow.h>

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "Logging.h"
#import "WKWebViewInternal.h"
#import "WebExtensionContentWorldType.h"
#import "WebExtensionContextProxyMessages.h"
#import "WebPageProxy.h"

namespace WebKit {

void WebExtensionContext::firePortMessageEventsIfNeeded(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, std::optional<WebPageProxyIdentifier> sendingPageProxyIdentifier, WebExtensionPortChannelIdentifier channelIdentifier, const WebExtensionMessage& message, bool userGesture)
{
    RELEASE_LOG_DEBUG(Extensions, "Sending message to port channel " PUBLIC_LOG_STRING "%llu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(targetContentWorldType));

    constexpr auto type = WebExtensionEventListenerType::PortOnMessage;

    switch (targetContentWorldType) {
    case WebExtensionContentWorldType::Main:
#if ENABLE(INSPECTOR_EXTENSIONS)
    case WebExtensionContentWorldType::Inspector:
#endif
        sendToProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchPortMessageEvent(sourceContentWorldType, targetContentWorldType, sendingPageProxyIdentifier, channelIdentifier, message, userGesture));
        return;

    case WebExtensionContentWorldType::ContentScript:
        sendToContentScriptProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchPortMessageEvent(sourceContentWorldType, targetContentWorldType, sendingPageProxyIdentifier, channelIdentifier, message, userGesture));
        return;

    case WebExtensionContentWorldType::Native: {
        // Ports with a native target always carry JSON.
        auto json = message.json();
        if (!json) {
            ASSERT_NOT_REACHED();
            return;
        }

        if (RefPtr nativePort = m_nativePortMap.get(channelIdentifier))
            nativePort->receiveMessage(parseJSON(json->createNSString().get(), JSONOptions::FragmentsAllowed), std::nullopt);
        return;
    }

    case WebExtensionContentWorldType::WebPage:
        sendToProcesses(processes(type, WebExtensionContentWorldType::WebPage), Messages::WebExtensionContextProxy::DispatchPortMessageEvent(sourceContentWorldType, targetContentWorldType, sendingPageProxyIdentifier, channelIdentifier, message, userGesture));
        return;
    }
}

void WebExtensionContext::sendQueuedNativePortMessagesIfNeeded(WebExtensionPortChannelIdentifier channelIdentifier)
{
    constexpr auto targetContentWorldType = WebExtensionContentWorldType::Native;
    const Vector messages = portQueuedMessages(targetContentWorldType, channelIdentifier);
    if (messages.isEmpty())
        return;

    RefPtr nativePort = m_nativePortMap.get(channelIdentifier);
    if (!nativePort)
        return;

    RELEASE_LOG_DEBUG(Extensions, "Sending " PUBLIC_LOG_STRING "%zu queued message(s) to port channel " PUBLIC_LOG_STRING "%llu in native world", messages.size(), channelIdentifier.toUInt64());

    for (auto& entry : messages) {
        // Ports with a native target always carry JSON.
        auto json = entry.message.json();
        if (!json) {
            ASSERT_NOT_REACHED();
            continue;
        }

        id message = parseJSON(json->createNSString().get(), JSONOptions::FragmentsAllowed);

        nativePort->sendMessage(message, [=](WebExtensionMessagePort::Error error) {
            if (error)
                nativePort->disconnect(error);
        });
    }
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
