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
#include "NetworkScriptSourceProfiler.h"

#if ENABLE(SCRIPT_SOURCE_PROFILING)

#include "Logging.h"
#include "NetworkConnectionToWebProcess.h"
#include "NetworkSession.h"
#include <CoreFoundation/CoreFoundation.h>
#include <wtf/CompletionHandler.h>
#include <wtf/JSONValues.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/WorkQueue.h>
#include <wtf/spi/darwin/OSVariantSPI.h>

namespace WebKit {

enum class DebugDefault : bool { AlwaysProfile, LogProfiled };

static constexpr Seconds refreshPlatformInterval = 30_min;

static bool scriptSourceProfilingDebugDefault(DebugDefault debugDefault)
{
#if defined(ENGINEERING_BUILD) && ENGINEERING_BUILD
    static bool allowsInternalSecurityPolicies = os_variant_allows_internal_security_policies("com.apple.WebKit");
    if (!allowsInternalSecurityPolicies)
        return false;
    RetainPtr cfKey = (debugDefault == DebugDefault::AlwaysProfile ? "WebKitDebugAlwaysProfileScriptSources"_s : "WebKitDebugLogProfiledScriptSources"_s).createCFString();
    return CFPreferencesGetAppBooleanValue(cfKey.get(), kCFPreferencesCurrentApplication, nullptr);
#else
    UNUSED_PARAM(debugDefault);
    return false;
#endif
}

static bool alwaysProfileDebugDefault()
{
    static bool alwaysProfile = scriptSourceProfilingDebugDefault(DebugDefault::AlwaysProfile);
    return alwaysProfile;
}

bool NetworkScriptSourceProfiler::shouldLog()
{
    static bool shouldLog = alwaysProfileDebugDefault() || scriptSourceProfilingDebugDefault(DebugDefault::LogProfiled);
    return shouldLog;
}

static WorkQueue& scriptSourceProfilingQueue()
{
    static NeverDestroyed<Ref<WorkQueue>> queue(WorkQueue::create("com.apple.WebKit.ScriptSourceProfiling"_s, WorkQueue::QOS::Background));
    return queue.get();
}

static void refreshPlatformWantsScriptSources(CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(RunLoop::isMain());
#if ENABLE(IPC_TESTING_API)
    bool alwaysProfileForTesting = NetworkScriptSourceProfiler::isAlwaysProfilingForTesting();
#else
    bool alwaysProfileForTesting = false;
#endif
    scriptSourceProfilingQueue().dispatch([alwaysProfileForTesting, completionHandler = WTF::move(completionHandler)] mutable {
        bool wantsScripts = alwaysProfileForTesting || alwaysProfileDebugDefault() || ScriptSourceProfilingClient::shouldProfile();
        RunLoop::mainSingleton().dispatch([wantsScripts, completionHandler = WTF::move(completionHandler)] mutable {
            NetworkScriptSourceProfiler::setPlatformWantsScripts(wantsScripts);
            completionHandler(wantsScripts);
        });
    });
}

#if ENABLE(IPC_TESTING_API)
void NetworkScriptSourceProfiler::setAlwaysProfileForTesting(bool alwaysProfile, CompletionHandler<void(bool)>&& completionHandler)
{
    s_isAlwaysProfilingForTesting = alwaysProfile;
    refreshPlatformWantsScriptSources(WTF::move(completionHandler));
}
#endif

static RunLoop::Timer& refreshTimer()
{
    ASSERT(RunLoop::isMain());
    static NeverDestroyed<RunLoop::Timer> timer(RunLoop::mainSingleton(), "NetworkScriptSourceProfiler::refreshPlatformAnswer"_s, [] {
        refreshPlatformWantsScriptSources([](bool) { });
    });
    return timer.get();
}

static void ensurePlatformAnswerIsRefreshed()
{
    if (refreshTimer().isActive())
        return;
    refreshPlatformWantsScriptSources([](bool) { });
    refreshTimer().startRepeating(refreshPlatformInterval);
}

void NetworkScriptSourceProfiler::sharedPreferencesDidChange(const SharedPreferencesForWebProcess& preferences)
{
    // With the preference off, we don't need any decision from the platform.
    if (preferences.scriptSourceProfilingEnabled)
        ensurePlatformAnswerIsRefreshed();
}

void NetworkScriptSourceProfiler::shouldEnableInNewWebProcesses(CompletionHandler<void(bool)>&& completionHandler)
{
    if (!refreshTimer().isActive())
        refreshTimer().startRepeating(refreshPlatformInterval);
    refreshPlatformWantsScriptSources([completionHandler = WTF::move(completionHandler)](bool shouldEnable) mutable {
        RELEASE_LOG(Network, "ScriptSourceProfiling: shouldEnableInNewWebProcesses=%d", shouldEnable);
        completionHandler(shouldEnable);
    });
}

namespace {

struct ScriptToProfile {
    ScriptSourceType type;
    String sourceURL;
    String source;
    uint64_t originalSize;
    String pageURL;
    String frameURL;
};

} // namespace

static UTF8CString profiledUTF8Source(const ScriptToProfile& script, uint64_t& originalSize)
{
    UTF8CString utf8 = makeUTF8CString(script.source);
    originalSize = std::max<uint64_t>(script.originalSize, utf8.length());
    size_t length = utf8.length();
    if (length <= maximumProfiledSourceSize())
        return utf8;
    length = maximumProfiledSourceSize();
    auto span = utf8.span();
    while (length && (std::bit_cast<uint8_t>(span[length]) & 0xC0) == 0x80)
        --length;
    return UTF8CString { span.first(length) };
}

static void deliverScriptSourcesToClient(Vector<ScriptToProfile>&& scripts, std::optional<audit_token_t> webProcessAuditToken, WallTime time)
{
    for (auto& script : scripts) {
        uint64_t originalSize = 0;
        auto source = profiledUTF8Source(script, originalSize);
        if (NetworkScriptSourceProfiler::shouldLog()) {
            RELEASE_LOG(Network, "ScriptSourceProfiling: profile type=%u length=%zu originalSize=%llu url=%" PRIVATE_LOG_STRING " source=%" PRIVATE_LOG_STRING,
                static_cast<unsigned>(script.type), source.length(), static_cast<unsigned long long>(originalSize), script.sourceURL, script.source.left(120));
        }
        ScriptSourceProfilingClient::didProfile({ script.type, WTF::move(script.sourceURL), WTF::move(script.pageURL), WTF::move(script.frameURL), WTF::move(source), originalSize, webProcessAuditToken, time });
    }
}

void NetworkScriptSourceProfiler::profileIfAllowed(NetworkConnectionToWebProcess& connection, Vector<ProfiledScriptSource>&& sources)
{
    // A further backstop that private browsing never passes here.
    CheckedPtr session = connection.networkSession();
    if (!platformWantsScripts() || !session || session->sessionID().isEphemeral())
        return;

    auto scripts = WTF::map(WTF::move(sources), [](ProfiledScriptSource&& source) {
        return ScriptToProfile { source.type, WTF::move(source.sourceURL).isolatedCopy(), WTF::move(source.source).isolatedCopy(), source.originalSize, WTF::move(source.pageURL).isolatedCopy(), WTF::move(source.frameURL).isolatedCopy() };
    });
    if (scripts.isEmpty())
        return;

#if ENABLE(IPC_TESTING_API)
    if (connection.isKeepingProfiledScriptsForTesting()) {
        for (auto& script : scripts) {
            Ref object = JSON::Object::create();
            object->setInteger("type"_s, static_cast<int>(script.type));
            object->setString("sourceURL"_s, script.sourceURL.impl());
            object->setString("pageURL"_s, script.pageURL.impl());
            object->setString("frameURL"_s, script.frameURL.impl());
            object->setDouble("originalSize"_s, static_cast<double>(script.originalSize));
            object->setString("source"_s, script.source.left(256).releaseImpl());
            connection.keepProfiledScriptForTesting(object->toJSONString());
        }
    }
#endif

    scriptSourceProfilingQueue().dispatch([scripts = WTF::move(scripts), webProcessAuditToken = connection.webProcessAuditToken(), time = WallTime::now()] mutable {
        deliverScriptSourcesToClient(WTF::move(scripts), webProcessAuditToken, time);
    });
}

} // namespace WebKit

#endif // ENABLE(SCRIPT_SOURCE_PROFILING)
