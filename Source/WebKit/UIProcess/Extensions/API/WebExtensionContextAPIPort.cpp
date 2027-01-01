/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Igalia, S.L. All rights reserved.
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
#include "WebExtensionContext.h"

#include <wtf/Borrow.h>

#if ENABLE(WK_WEB_EXTENSIONS)

#include "Logging.h"
#include "WebExtensionContentWorldType.h"
#include "WebExtensionContextProxyMessages.h"
#include "WebPageProxy.h"

namespace WebKit {

void WebExtensionContext::portPostMessage(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, std::optional<WebPageProxyIdentifier> sendingPageProxyIdentifier, WebExtensionPortChannelIdentifier channelIdentifier, const WebExtensionMessage& message, bool userGesture)
{
    if (sendingPageProxyIdentifier && isBackgroundPage(sendingPageProxyIdentifier.value()))
        m_lastBackgroundPortActivityTime = MonotonicTime::now();

    // Don't propagate gestures from content scripts or web pages to extension pages.
    bool resolvedUserGesture = userGesture
        && sourceContentWorldType != WebExtensionContentWorldType::ContentScript
        && sourceContentWorldType != WebExtensionContentWorldType::WebPage;

    if (!isPortConnected(sourceContentWorldType, targetContentWorldType, channelIdentifier)) {
        // The port might not be open on the other end yet. Queue the message until it does open.
        RELEASE_LOG_DEBUG(Extensions, "Enqueued message for port channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(targetContentWorldType));

        auto& messages = m_portQueuedMessages.ensure({ targetContentWorldType, channelIdentifier }, [] {
            return Vector<PortQueuedMessage> { };
        }).iterator->value;

        messages.append({ message, sourceContentWorldType, sendingPageProxyIdentifier, resolvedUserGesture });
        return;
    }

#if PLATFORM(COCOA)
    firePortMessageEventsIfNeeded(sourceContentWorldType, targetContentWorldType, sendingPageProxyIdentifier, channelIdentifier, message, resolvedUserGesture);
#endif
}

void WebExtensionContext::portRemoved(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionPortChannelIdentifier channelIdentifier)
{
    removePort(sourceContentWorldType, targetContentWorldType, channelIdentifier, webPageProxyIdentifier);

    firePortDisconnectEventIfNeeded(sourceContentWorldType, targetContentWorldType, channelIdentifier);
}

bool WebExtensionContext::pageHasOpenPorts(WebPageProxy& page)
{
    return !m_pagePortMap.get(page.identifier()).isEmpty();
}

void WebExtensionContext::disconnectPortsForPage(WebPageProxy& page)
{
    auto portCounts = m_pagePortMap.take(page.identifier());
    if (portCounts.isEmpty())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Disconnecting ports for page " PUBLIC_LOG_STRING "%lu", page.identifier().toUInt64());

    for (auto& entry : portCounts) {
        auto sourceContentWorldType = std::get<0>(entry.key);
        auto targetContentWorldType = std::get<1>(entry.key);
        auto channelIdentifier = std::get<WebExtensionPortChannelIdentifier>(entry.key);

        for (size_t i = 0; i < entry.value; ++i)
            removePort(sourceContentWorldType, targetContentWorldType, channelIdentifier, page.identifier());

        firePortDisconnectEventIfNeeded(sourceContentWorldType, targetContentWorldType, channelIdentifier);
    }
}

void WebExtensionContext::addPorts(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier, HashCountedSet<WebPageProxyIdentifier>&& addedPortCounts)
{
    for (auto& entry : addedPortCounts) {
        RELEASE_LOG_DEBUG(Extensions, "Added " PUBLIC_LOG_STRING "%u port(s) for channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world for page " PUBLIC_LOG_STRING "%lu", entry.value, channelIdentifier.toUInt64(), toDebugString(sourceContentWorldType), entry.key.toUInt64());

        if (isBackgroundPage(entry.key))
            m_lastBackgroundPortActivityTime = MonotonicTime::now();

        m_ports.add({ sourceContentWorldType, channelIdentifier }, entry.value);

        auto& pagePorts = m_pagePortMap.ensure(entry.key, [&] {
            return HashCountedSet<PortWorldTuple> { };
        }).iterator->value;

        pagePorts.add({ sourceContentWorldType, targetContentWorldType, channelIdentifier });
    }
}

void WebExtensionContext::removePort(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier, WebPageProxyIdentifier webPageProxyIdentifier)
{
    RELEASE_LOG_DEBUG(Extensions, "Removed 1 port for channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world for page " PUBLIC_LOG_STRING "%lu", channelIdentifier.toUInt64(), toDebugString(sourceContentWorldType), webPageProxyIdentifier.toUInt64());

    if (m_ports.remove({ sourceContentWorldType, channelIdentifier }))
        clearQueuedPortMessages(targetContentWorldType, channelIdentifier);

    {
        Borrow pagePortMap { m_pagePortMap };
        auto entry = pagePortMap->find(webPageProxyIdentifier);
        if (entry == pagePortMap->end())
            return;

        auto& pagePorts = entry->value;
        if (!pagePorts.remove({ sourceContentWorldType, targetContentWorldType, channelIdentifier }))
            return;
    }

    m_pagePortMap.remove(webPageProxyIdentifier);
}

void WebExtensionContext::addNativePort(WebExtensionMessagePort& nativePort)
{
    constexpr auto contentWorldType = WebExtensionContentWorldType::Native;
    auto channelIdentifier = nativePort.channelIdentifier();

    RELEASE_LOG_DEBUG(Extensions, "Added 1 port for channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(contentWorldType));

    m_ports.add({ contentWorldType, channelIdentifier });
    m_nativePortMap.add(channelIdentifier, nativePort);
}

void WebExtensionContext::removeNativePort(WebExtensionMessagePort& nativePort)
{
    constexpr auto contentWorldType = WebExtensionContentWorldType::Native;
    auto channelIdentifier = nativePort.channelIdentifier();

    RELEASE_LOG_DEBUG(Extensions, "Removed 1 port for channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(contentWorldType));

    clearQueuedPortMessages(WebExtensionContentWorldType::Main, channelIdentifier);

    m_ports.remove({ contentWorldType, channelIdentifier });
    m_nativePortMap.remove(channelIdentifier);
}

unsigned WebExtensionContext::openPortCount(WebExtensionContentWorldType contentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    auto count = m_ports.count({ contentWorldType, channelIdentifier });

#if ENABLE(INSPECTOR_EXTENSIONS)
    // Inspector content world is a special alias of Main. Include it when Main is requested (and vice versa).
    if (contentWorldType == WebExtensionContentWorldType::Main)
        count += m_ports.count({ WebExtensionContentWorldType::Inspector, channelIdentifier });
    else if (contentWorldType == WebExtensionContentWorldType::Inspector)
        count += m_ports.count({ WebExtensionContentWorldType::Main, channelIdentifier });
#endif

    return count;
}

bool WebExtensionContext::isPortConnected(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    const auto sourceWorldCount = openPortCount(sourceContentWorldType, channelIdentifier);

    RELEASE_LOG_DEBUG(Extensions, "Port channel " PUBLIC_LOG_STRING "%lu has " PUBLIC_LOG_STRING "%u port(s) open in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), sourceWorldCount, toDebugString(sourceContentWorldType));

    // When the worlds are the same, it is connected if there are 2 ports remaining.
    if (isEqual(sourceContentWorldType, targetContentWorldType))
        return sourceWorldCount >= 2;

    const auto targetWorldCount = openPortCount(targetContentWorldType, channelIdentifier);

    RELEASE_LOG_DEBUG(Extensions, "Port channel " PUBLIC_LOG_STRING "%lu has " PUBLIC_LOG_STRING "%u port(s) open in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), targetWorldCount, toDebugString(targetContentWorldType));

    // When the worlds are different, it is connected if there is 1 port in each world remaining.
    return sourceWorldCount && targetWorldCount;
}

Vector<WebExtensionContext::PortQueuedMessage> WebExtensionContext::portQueuedMessages(WebExtensionContentWorldType contentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    auto messages = m_portQueuedMessages.get({ contentWorldType, channelIdentifier });

#if ENABLE(INSPECTOR_EXTENSIONS)
    // Inspector content world is a special alias of Main. Include it when Main is requested (and vice versa).
    if (contentWorldType == WebExtensionContentWorldType::Main)
        messages.appendVector(m_portQueuedMessages.get({ WebExtensionContentWorldType::Inspector, channelIdentifier }));
    else if (contentWorldType == WebExtensionContentWorldType::Inspector)
        messages.appendVector(m_portQueuedMessages.get({ WebExtensionContentWorldType::Main, channelIdentifier }));
#endif

    return messages;
}

void WebExtensionContext::fireQueuedPortMessageEventsIfNeeded(WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    const Vector messages = portQueuedMessages(targetContentWorldType, channelIdentifier);
    if (messages.isEmpty())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Sending " PUBLIC_LOG_STRING "%zu queued message(s) to port channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", messages.size(), channelIdentifier.toUInt64(), toDebugString(targetContentWorldType));

    for (auto& entry : messages)
        firePortMessageEventsIfNeeded(entry.sourceContentWorldType, targetContentWorldType, entry.sendingPageProxyIdentifier, channelIdentifier, entry.message, entry.userGesture);
}

void WebExtensionContext::clearQueuedPortMessages(WebExtensionContentWorldType contentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    if (m_portQueuedMessages.remove({ contentWorldType, channelIdentifier }))
        RELEASE_LOG_DEBUG(Extensions, "Cleared queued message(s) for port channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(contentWorldType));

#if ENABLE(INSPECTOR_EXTENSIONS)
    // Inspector content world is a special alias of Main. Include it when Main is requested (and vice versa).
    if (contentWorldType == WebExtensionContentWorldType::Main)
        m_portQueuedMessages.remove({ WebExtensionContentWorldType::Inspector, channelIdentifier });
    else if (contentWorldType == WebExtensionContentWorldType::Inspector)
        m_portQueuedMessages.remove({ WebExtensionContentWorldType::Main, channelIdentifier });
#endif
}

void WebExtensionContext::firePortDisconnectEventIfNeeded(WebExtensionContentWorldType sourceContentWorldType, WebExtensionContentWorldType targetContentWorldType, WebExtensionPortChannelIdentifier channelIdentifier)
{
    // Only fire the disconnect event if there are no ports connected on this channel.
    if (isPortConnected(sourceContentWorldType, targetContentWorldType, channelIdentifier))
        return;

    RELEASE_LOG_DEBUG(Extensions, "Sending disconnect event for port channel " PUBLIC_LOG_STRING "%lu in " PUBLIC_LOG_STRING "%s world", channelIdentifier.toUInt64(), toDebugString(targetContentWorldType));

    constexpr auto type = WebExtensionEventListenerType::PortOnDisconnect;

    switch (targetContentWorldType) {
    case WebExtensionContentWorldType::Main:
#if ENABLE(INSPECTOR_EXTENSIONS)
    case WebExtensionContentWorldType::Inspector:
#endif
        sendToProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchPortDisconnectEvent(channelIdentifier));
        return;

    case WebExtensionContentWorldType::ContentScript:
        sendToContentScriptProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchPortDisconnectEvent(channelIdentifier));
        return;

    case WebExtensionContentWorldType::Native:
#if PLATFORM(COCOA)
        if (RefPtr nativePort = m_nativePortMap.get(channelIdentifier))
            nativePort->reportDisconnection(std::nullopt);
#endif
        return;

    case WebExtensionContentWorldType::WebPage:
        sendToProcesses(processes(type, WebExtensionContentWorldType::WebPage), Messages::WebExtensionContextProxy::DispatchPortDisconnectEvent(channelIdentifier));
        return;
    }
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
