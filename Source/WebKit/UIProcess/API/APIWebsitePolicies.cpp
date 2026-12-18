/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "APIWebsitePolicies.h"

#include "WebProcessPool.h"
#include "WebUserContentControllerProxy.h"
#include "WebsiteDataStore.h"
#include "WebsitePoliciesData.h"

#if PLATFORM(COCOA)
#include "WebPagePreferencesLockdownModeObserver.h"
#endif

namespace API {

WebsitePolicies::WebsitePolicies()
#if PLATFORM(COCOA)
    : m_lockdownModeObserver(makeUniqueWithoutRefCountedCheck<WebKit::WebPagePreferencesLockdownModeObserver, WebKit::LockdownModeObserver>(*this))
#endif
{
}

Ref<WebsitePolicies> WebsitePolicies::copy() const
{
    auto policies = WebsitePolicies::create();
    policies->m_data = copyData();
    policies->setWebsiteDataStore(m_websiteDataStore.get());
    policies->setUserContentController(m_userContentController.get());
    policies->setLockdownModeEnabled(m_lockdownModeEnabled);
    policies->setIsEnhancedSecurityEnabled(m_isEnhancedSecurityEnabled);
    return policies;
}

Ref<WebsitePolicies> WebsitePolicies::createByUpdatingPolicies(const WebsitePolicies* existingPolicies, const WebsitePolicies& updatedPolicies)
{
    Ref policies = WebsitePolicies::create();
    policies->m_data = updatedPolicies.m_data;
    if (existingPolicies) {
        policies->setWebsiteDataStore(existingPolicies->m_websiteDataStore.get());
        policies->setUserContentController(existingPolicies->m_userContentController.get());
        policies->setLockdownModeEnabled(existingPolicies->m_lockdownModeEnabled);
        policies->setIsEnhancedSecurityEnabled(existingPolicies->m_isEnhancedSecurityEnabled);
        policies->m_data.preferredContentMode = existingPolicies->m_data.preferredContentMode;
        policies->m_data.allowSiteSpecificQuirksToOverrideContentMode = existingPolicies->m_data.allowSiteSpecificQuirksToOverrideContentMode;
        policies->m_data.applicationNameForDesktopUserAgent = existingPolicies->m_data.applicationNameForDesktopUserAgent;
        policies->m_data.prefersIsolatedProcess = existingPolicies->m_data.prefersIsolatedProcess;
#if ENABLE(DEVICE_ORIENTATION)
        if (!policies->m_data.deviceOrientationAndMotionAccessState)
            policies->m_data.deviceOrientationAndMotionAccessState = existingPolicies->m_data.deviceOrientationAndMotionAccessState;
#endif
#if ENABLE(TOUCH_EVENTS)
        if (!policies->m_data.overrideTouchEventDOMAttributesEnabled)
            policies->m_data.overrideTouchEventDOMAttributesEnabled = existingPolicies->m_data.overrideTouchEventDOMAttributesEnabled;
#endif
#if ENABLE(IOS_TOUCH_EVENTS)
        if (!policies->m_data.overrideShouldReportZeroMaxTouchPoints)
            policies->m_data.overrideShouldReportZeroMaxTouchPoints = existingPolicies->m_data.overrideShouldReportZeroMaxTouchPoints;
#endif
        if (!policies->m_data.overrideShouldReportViewportSizeAsScreenSize)
            policies->m_data.overrideShouldReportViewportSizeAsScreenSize = existingPolicies->m_data.overrideShouldReportViewportSizeAsScreenSize;
        if (!policies->m_data.overrideShouldReportDesktopClassPointingDevice)
            policies->m_data.overrideShouldReportDesktopClassPointingDevice = existingPolicies->m_data.overrideShouldReportDesktopClassPointingDevice;
    } else {
        policies->m_data.preferredContentMode = WebKit::WebContentMode::Recommended;
        policies->m_data.allowSiteSpecificQuirksToOverrideContentMode = false;
        policies->m_data.applicationNameForDesktopUserAgent = { };
        policies->m_data.prefersIsolatedProcess = false;
    }
    return policies;
}

WebsitePolicies::~WebsitePolicies() = default;

void WebsitePolicies::setWebsiteDataStore(RefPtr<WebKit::WebsiteDataStore>&& websiteDataStore)
{
    m_websiteDataStore = WTF::move(websiteDataStore);
}

void WebsitePolicies::setUserContentController(RefPtr<WebKit::WebUserContentControllerProxy>&& controller)
{
    m_userContentController = WTF::move(controller);
}

WebKit::WebsitePoliciesData WebsitePolicies::copyData() const
{
    Locker locker { m_dataCopyLock };
    return m_data;
}

void WebsitePolicies::setContentExtensionEnablement(WebCore::ContentExtensionEnablement&& enablement)
{
    Locker locker { m_dataCopyLock };
    m_data.contentExtensionEnablement = WTF::move(enablement);
}

void WebsitePolicies::setActiveContentRuleListActionPatterns(HashMap<WTF::String, Vector<WTF::String>>&& patterns)
{
    Locker locker { m_dataCopyLock };
    m_data.activeContentRuleListActionPatterns = WTF::move(patterns);
}

void WebsitePolicies::setCustomHeaderFields(Vector<WebCore::CustomHeaderFields>&& fields)
{
    Locker locker { m_dataCopyLock };
    m_data.customHeaderFields = WTF::move(fields);
}

void WebsitePolicies::setCustomUserAgent(WTF::String&& customUserAgent)
{
    Locker locker { m_dataCopyLock };
    m_data.customUserAgent = WTF::move(customUserAgent);
}

void WebsitePolicies::setCustomUserAgentAsSiteSpecificQuirks(WTF::String&& customUserAgent)
{
    Locker locker { m_dataCopyLock };
    m_data.customUserAgentAsSiteSpecificQuirks = WTF::move(customUserAgent);
}

void WebsitePolicies::setCustomNavigatorPlatform(WTF::String&& customNavigatorPlatform)
{
    Locker locker { m_dataCopyLock };
    m_data.customNavigatorPlatform = WTF::move(customNavigatorPlatform);
}

void WebsitePolicies::setApplicationNameForDesktopUserAgent(const WTF::String& applicationName)
{
    Locker locker { m_dataCopyLock };
    m_data.applicationNameForDesktopUserAgent = applicationName;
}

void WebsitePolicies::setVisibilityAdjustmentSelectors(Vector<Vector<HashSet<WTF::String>>>&& selectors)
{
    Locker locker { m_dataCopyLock };
    m_data.visibilityAdjustmentSelectors = WTF::move(selectors);
}

void WebsitePolicies::setOverrideReferrerForAllRequests(WTF::String&& referrer)
{
    Locker locker { m_dataCopyLock };
    m_data.overrideReferrerForAllRequests = WTF::move(referrer);
}

WebKit::WebsitePoliciesData WebsitePolicies::dataForProcess(WebKit::WebProcessProxy& process) const
{
    auto data = copyData();
    if (RefPtr controller = m_userContentController)
        data.userContentControllerParameters = controller->parametersForProcess(process);
    return data;
}

WebKit::WebsitePoliciesData WebsitePolicies::dataForRemotePage() const
{
    auto data = m_data;
    data.userContentControllerParameters = std::nullopt;
    data.customHeaderFields.clear();
    data.alternateRequest = { };
    data.overrideReferrerForAllRequests = { };
    return data;
}

bool WebsitePolicies::lockdownModeEnabled() const
{
    return m_lockdownModeEnabled ? *m_lockdownModeEnabled : WebKit::lockdownModeEnabledBySystem();
}

const WebCore::ResourceRequest& WebsitePolicies::alternateRequest() const
{
    return m_data.alternateRequest;
}

void WebsitePolicies::setAlternateRequest(WebCore::ResourceRequest&& request)
{
    Locker locker { m_dataCopyLock };
    m_data.alternateRequest = WTF::move(request);
}

}
