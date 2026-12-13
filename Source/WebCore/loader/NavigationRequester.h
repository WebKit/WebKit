/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include <WebCore/AgentClusterIdentifier.h>
#include <WebCore/GlobalFrameIdentifier.h>
#include <WebCore/PolicyContainer.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <WebCore/SecurityContext.h>
#include <WebCore/SecurityOrigin.h>
#include <wtf/OptionSet.h>

namespace WebCore {

class Document;

// Which scripts a page hides link components from, independent of the calling script.
enum class LinkComponentHidingAudience : uint8_t {
    AllScripts           = 1 << 0,
    CrossSiteScripts     = 1 << 1,
    KnownTrackingScripts = 1 << 2,
    TaintedScripts       = 1 << 3,
};

struct NavigationRequester {
    WEBCORE_EXPORT static NavigationRequester from(Document&);

    URL url;
    Ref<SecurityOrigin> securityOrigin;
    Ref<SecurityOrigin> topOrigin;
    PolicyContainer policyContainer;
    std::optional<FrameIdentifier> frameID;
    std::optional<FrameIdentifier> topFrameID;
    std::optional<PageIdentifier> pageID;
    ScriptExecutionContextIdentifier documentIdentifier;
    SandboxFlags sandboxFlags;
    SandboxFlags frameSandboxFlags;
    bool hasLoadedThirdPartyScript { false };
    bool hasLoadedThirdPartyFrame { false };
    bool hasHadUserInteraction { false };
    bool parentOriginIsSameAsTopOrigin { false };
    std::optional<ProcessIdentifier> processIdentifier;
    bool isSecureContext { false };
    bool localNetworkAllowedByPermissionsPolicy { false };
    bool loopbackNetworkAllowedByPermissionsPolicy { false };
    std::optional<AgentClusterIdentifier> agentClusterIdentifier;

    // What scripts hidden from in the requesting document saw as document.URL, and which scripts those are.
    // Both are empty unless the requesting document hides link components.
    URL adjustedURL { };
    OptionSet<LinkComponentHidingAudience> linkComponentHidingAudience { };
};

WEBCORE_EXPORT bool shouldNavigationLoseFrameSpecificStorageAccess(const NavigationRequester&, FrameIdentifier navigatedFrame, const URL& fromURL, const URL& toURL);

} // namespace WebCore
