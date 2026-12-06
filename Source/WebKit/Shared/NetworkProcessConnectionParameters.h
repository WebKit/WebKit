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

#pragma once

#if PLATFORM(COCOA)
#include "CoreIPCAuditToken.h"
#endif
#include "LoadedWebArchive.h"
#include "ProcessCrossOriginIsolation.h"
#include "SharedPreferencesForWebProcess.h"
#include "WebPageProxyIdentifier.h"
#include <WebCore/PageIdentifier.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/Site.h>
#include <wtf/HashMap.h>

namespace WebKit {

struct NetworkProcessConnectionParameters {
    SharedPreferencesForWebProcess sharedPreferencesForWebProcess;
#if ENABLE(IPC_TESTING_API)
    bool ignoreInvalidMessageForTesting { false };
#endif
    Vector<WebPageProxyIdentifier> pagesWithRelaxedThirdPartyCookieBlocking;
    LoadedWebArchive loadedWebArchive { LoadedWebArchive::No };
    HashSet<WebCore::Site> allowedFirstPartiesForCookies;
    Vector<WebPageProxyIdentifier> allowedWebPageProxyIdentifiers;
    std::optional<HashSet<WebCore::RegistrableDomain>> hostedDomains;
    HashMap<WebCore::PageIdentifier, Vector<RefPtr<StringImpl>>> corsDisablingPatternsPerPage;
    ProcessCrossOriginIsolation crossOriginIsolation { ProcessCrossOriginIsolation::None };
#if PLATFORM(COCOA)
    std::optional<CoreIPCAuditToken> webProcessAuditToken;
#endif
};

} // namespace WebKit
