/*
 * Copyright (C) 2018 Igalia S.L.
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
#include "WebProcessProxy.h"

#include "GLShaderCacheStorage.h"
#include "UserMessage.h"
#include "WebProcessPool.h"
#include "WebsiteDataStore.h"
#include <WebCore/NotImplemented.h>
#include <signal.h>
#include <sys/types.h>
#include <wtf/FileSystem.h>
#include <wtf/glib/Sandbox.h>

#if PLATFORM(GTK)
#include <gdk/gdk.h>
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, connection())

namespace WebKit {
using namespace WebCore;

void WebProcessProxy::platformGetLaunchOptions(ProcessLauncher::LaunchOptions& launchOptions)
{
    Ref processPool = this->processPool();
    launchOptions.extraInitializationData.set("enable-sandbox"_s, processPool->sandboxEnabled() ? "true"_s : "false"_s);

#if USE(ATSPI)
    launchOptions.extraInitializationData.set("accessibilityBusAddress"_s, processPool->accessibilityBusAddress());
    launchOptions.extraInitializationData.set("accessibilityBusName"_s, processPool->generateNextAccessibilityBusName());
#endif

    if (processPool->sandboxEnabled()) {
        RefPtr dataStore = websiteDataStore();
        ASSERT(dataStore);
        launchOptions.extraInitializationData.set("mediaKeysDirectory"_s, dataStore->resolvedDirectories().mediaKeysStorageDirectory);

        launchOptions.extraSandboxPaths = processPool->sandboxPaths();
#if USE(ATSPI)
        if (shouldUseBubblewrap())
            launchOptions.extraInitializationData.set("sandboxedAccessibilityBusAddress"_s, processPool->sandboxedAccessibilityBusAddress());
#endif
    }
}

void WebProcessProxy::sendMessageToWebContextWithReply(UserMessage&& message, CompletionHandler<void(UserMessage&&)>&& completionHandler)
{
    if (const auto& userMessageHandler = processPool().userMessageHandler()) {
        userMessageHandler(WTF::move(message), WTF::move(completionHandler));
        return;
    }
    completionHandler({ });
}

void WebProcessProxy::sendMessageToWebContext(UserMessage&& message)
{
    sendMessageToWebContextWithReply(WTF::move(message), [](UserMessage&&) { });
}

void WebProcessProxy::storeGLShaderCacheEntries(Vector<std::pair<Vector<uint8_t>, Vector<uint8_t>>>&& entries)
{
    for (auto& [key, value] : entries)
        MESSAGE_CHECK(GLShaderCache::isValidEntry(key.span(), value.span()));

    RefPtr dataStore = websiteDataStore();
    if (!dataStore)
        return;

    if (RefPtr storage = dataStore->glShaderCacheStorage())
        storage->addEntries(WTF::move(entries));
}

void WebProcessProxy::platformSuspendProcess()
{
    // FIXME: https://webkit.org/b/280014
    notImplemented();
}

void WebProcessProxy::platformResumeProcess()
{
    // FIXME: https://webkit.org/b/280014
    notImplemented();
}

void WebProcessProxy::systemBeep()
{
#if PLATFORM(GTK)
    if (auto* display = gdk_display_get_default())
        gdk_display_beep(display);
#endif
}

} // namespace WebKit

#undef MESSAGE_CHECK
