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

#pragma once

#if ENABLE(SCRIPT_SOURCE_PROFILING)

#include "ProfiledScriptSource.h"
#include <mach/message.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Vector.h>
#include <wtf/WallTime.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class NetworkConnectionToWebProcess;
struct SharedPreferencesForWebProcess;

struct ScriptSourceProfilingRecord {
    ScriptSourceType type;
    String sourceURL;
    String pageURL;
    String frameURL;
    UTF8CString source;
    uint64_t originalSize;
    std::optional<audit_token_t> webProcessAuditToken;
    WallTime time;
};

namespace ScriptSourceProfilingClient {
bool shouldProfile();
void didProfile(ScriptSourceProfilingRecord&&);
} // namespace ScriptSourceProfilingClient

class NetworkScriptSourceProfiler {
public:
    static void shouldEnableInNewWebProcesses(CompletionHandler<void(bool)>&&);
    static void profileIfAllowed(NetworkConnectionToWebProcess&, Vector<ProfiledScriptSource>&&);

    static bool shouldLog();

    static void sharedPreferencesDidChange(const SharedPreferencesForWebProcess&);

    static void setPlatformWantsScripts(bool wants) { s_platformWantsScripts = wants; }
    static bool platformWantsScripts() { return s_platformWantsScripts; }

#if ENABLE(IPC_TESTING_API)
    static void setAlwaysProfileForTesting(bool, CompletionHandler<void(bool)>&&);
    static bool isAlwaysProfilingForTesting() { return s_isAlwaysProfilingForTesting; }
#endif

private:
    static inline bool s_platformWantsScripts { false };
#if ENABLE(IPC_TESTING_API)
    static inline bool s_isAlwaysProfilingForTesting { false };
#endif
};

} // namespace WebKit

#endif // ENABLE(SCRIPT_SOURCE_PROFILING)
