/*
 * Copyright (C) 2022-2024 Apple Inc. All rights reserved.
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

#if ENABLE(WK_WEB_EXTENSIONS)

#include "WebExtensionController.h"
#include "WebProcessProxy.h"
#include <wtf/EnumTraits.h>

namespace WebKit {

NODELETE static inline bool isTestEventListener(WebExtensionEventListenerType type)
{
    return type == WebExtensionEventListenerType::TestOnMessage
        || type == WebExtensionEventListenerType::TestOnTestStarted
        || type == WebExtensionEventListenerType::TestOnTestFinished;
}

void WebExtensionContext::addListener(WebCore::FrameIdentifier frameIdentifier, WebExtensionEventListenerType listenerType, WebExtensionContentWorldType contentWorldType)
{
    RefPtr frame = WebFrameProxy::webFrame(frameIdentifier);
    if (!frame)
        return;

    RELEASE_LOG_DEBUG(Extensions, "Registered event listener for type %" PUBLIC_LOG "hhu in %" PUBLIC_LOG_STRING " world", std::to_underlying(listenerType), toDebugString(contentWorldType));

    if (!protect(extension())->backgroundContentIsPersistent() && isBackgroundPage(frameIdentifier))
        m_backgroundContentEventListeners.add(listenerType);

    auto result = m_eventListenerFrames.add({ listenerType, contentWorldType }, WeakFrameCountedSet { });
    result.iterator->value.add(*frame);

    if (isWebRequestEventListener(listenerType) || isWebNavigationEventListener(listenerType)) {
        if (RefPtr controller = extensionController())
            controller->updateEventListenerState();
    }

#if PLATFORM(COCOA)
    if (listenerType == WebExtensionEventListenerType::TabsOnUpdated) {
        for (Ref tab : m_tabMap.values())
            tab->seedReportedParametersIfNeeded();
    }
#endif

    if (!isTestEventListener(listenerType))
        return;

    switch (listenerType) {
    case WebExtensionEventListenerType::TestOnMessage:
        m_testMessageListenersCount++;
        break;

    case WebExtensionEventListenerType::TestOnTestStarted:
        m_testStartedListenersCount++;
        break;

    case WebExtensionEventListenerType::TestOnTestFinished:
        m_testFinishedListenersCount++;
        break;

    default:
        ASSERT_NOT_REACHED();
        break;
    }

    sendQueuedTestMessagesIfNeeded(listenerType);
}

void WebExtensionContext::removeListener(WebCore::FrameIdentifier frameIdentifier, WebExtensionEventListenerType listenerType, WebExtensionContentWorldType contentWorldType, uint64_t removedCount)
{
    ASSERT(removedCount);

    RefPtr frame = WebFrameProxy::webFrame(frameIdentifier);
    if (!frame)
        return;

    RELEASE_LOG_DEBUG(Extensions, "Unregistered %" PUBLIC_LOG PRIu64 " event listener(s) for type %" PUBLIC_LOG "hhu in %" PUBLIC_LOG_STRING " world", removedCount, std::to_underlying(listenerType), toDebugString(contentWorldType));

    if (!protect(extension())->backgroundContentIsPersistent() && isBackgroundPage(frameIdentifier)) {
        for (size_t i = 0; i < removedCount; ++i)
            m_backgroundContentEventListeners.remove(listenerType);
    }

    auto iterator = m_eventListenerFrames.find({ listenerType, contentWorldType });
    if (iterator == m_eventListenerFrames.end())
        return;

    for (size_t i = 0; i < removedCount; ++i)
        iterator->value.remove(*frame);

    if (!iterator->value.computeIsEmpty())
        return;

    m_eventListenerFrames.remove(iterator);

    if (isWebRequestEventListener(listenerType) || isWebNavigationEventListener(listenerType)) {
        if (RefPtr controller = extensionController())
            controller->updateEventListenerState();
    }

    if (!isTestEventListener(listenerType) || !hasTestEventListeners(listenerType))
        return;

    switch (listenerType) {
    case WebExtensionEventListenerType::TestOnMessage:
        m_testMessageListenersCount--;
        break;

    case WebExtensionEventListenerType::TestOnTestStarted:
        m_testStartedListenersCount--;
        break;

    case WebExtensionEventListenerType::TestOnTestFinished:
        m_testFinishedListenersCount--;
        break;

    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
