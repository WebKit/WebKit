/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorPageAgent.h"

#include "CachedResource.h"
#include "Cookie.h"
#include "CookieJar.h"
#include "DOMWrapperWorld.h"
#include "DocumentLoader.h"
#include "DocumentResourceLoader.h"
#include "DocumentView.h"
#include "ElementInlines.h"
#include "ForcedAccessibilityValue.h"
#include "FrameInlines.h"
#include "FrameLoadRequest.h"
#include "FrameLoader.h"
#include "FrameSnapshotting.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLNames.h"
#include "ImageBuffer.h"
#include "ImageUtilities.h"
#include "InspectorBackendClient.h"
#include "InspectorDOMAgent.h"
#include "InspectorIdentifierRegistry.h"
#include "InspectorNetworkAgent.h"
#include "InspectorOverlay.h"
#include "InspectorResourceUtilities.h"
#include "InstrumentingAgents.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "MIMETypeRegistry.h"
#include "MemoryCache.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PageRuntimeAgent.h"
#include "RegistrableDomain.h"
#include "RemoteFrame.h"
#include "RenderObjectInlines.h"
#include "RenderTheme.h"
#include "ScriptController.h"
#include "ScriptSourceCode.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "ShouldPartitionCookie.h"
#include "StyleScope.h"
#include "Theme.h"
#include <pal/text/TextEncoding.h>
#include "UserGestureIndicator.h"
#include <JavaScriptCore/ContentSearchUtilities.h>
#include <JavaScriptCore/RegularExpression.h>
#include <wtf/CheckedRef.h>
#include <wtf/HashSet.h>
#include <wtf/ListHashSet.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>
#include <wtf/text/StringBuilder.h>

#if ENABLE(APPLICATION_MANIFEST)
#include "CachedApplicationManifest.h"
#endif

#if ENABLE(WEB_ARCHIVE) && USE(CF)
#include "LegacyWebArchive.h"
#endif

#if USE(CF)
#include <wtf/cf/VectorCF.h>
#endif


namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorPageAgent);

InspectorOverlay& InspectorPageAgent::overlay() const
{
    return m_overlay.get();
}

InspectorPageAgent::InspectorPageAgent(PageAgentContext& context, InspectorBackendClient* client, InspectorOverlay& overlay)
    : InspectorAgentBase("Page"_s, context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::PageFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::PageBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_inspectedPage(context.inspectedPage)
    , m_client(client)
    , m_overlay(overlay)
{
}

InspectorPageAgent::~InspectorPageAgent() = default;

void InspectorPageAgent::didCreateFrontendAndBackend()
{
}

void InspectorPageAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    disableInternal(DisableReason::FrontendTeardown);
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::enable()
{
    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledPageAgent() == this)
        return makeUnexpected("Page domain already enabled"_s);

    agents->setEnabledPageAgent(this);

    CheckedRef environment = this->environment();
    if (!environment->executionStopwatchIsSharedAcrossProcesses()) {
        Ref stopwatch = environment->executionStopwatch();
        stopwatch->reset();
        stopwatch->start();
    }

    defaultUserPreferencesDidChange();

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::disable()
{
    disableInternal(DisableReason::Command);
    return { };
}

void InspectorPageAgent::disableInternal(DisableReason reason)
{
    Ref { m_instrumentingAgents.get() }->setEnabledPageAgent(nullptr);

    std::ignore = setShowPaintRects(false);
    std::ignore = setShowRulers(false);
    m_userAgentOverride = nullString();
    // Under Site Isolation a frontend teardown can be this process going away in a process swap while
    // the override is still live in the page's other processes, so clear it here only. An explicit
    // Page.disable clears it everywhere.
    setEmulatedMediaInternal(emptyString(), reason == DisableReason::Command ? InspectorBackendClient::EmulatedMediaRelay::Yes : InspectorBackendClient::EmulatedMediaRelay::No);
    overridePrefersColorScheme(std::nullopt);

    auto& inspectedPageSettings = m_inspectedPage->settings();
    inspectedPageSettings.setAuthorAndUserStylesEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setFixedBackgroundsPaintRelativeToDocumentInspectorOverride(std::nullopt);
    inspectedPageSettings.setFullScreenEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setICECandidateFilteringEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setImagesEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setInputTypeMonthEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setInputTypeWeekEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setMediaCaptureRequiresSecureConnectionInspectorOverride(std::nullopt);
    inspectedPageSettings.setMockCaptureDevicesEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setNeedsSiteSpecificQuirksInspectorOverride(std::nullopt);
    inspectedPageSettings.setNotificationsEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setPointerLockEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setPushAPIEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setScriptEnabledInspectorOverride(std::nullopt);
    inspectedPageSettings.setShowDebugBordersInspectorOverride(std::nullopt);
    inspectedPageSettings.setShowRepaintCounterInspectorOverride(std::nullopt);
    inspectedPageSettings.setWebSecurityEnabledInspectorOverride(std::nullopt);

    inspectedPageSettings.setForcedPrefersReducedMotionAccessibilityValue(ForcedAccessibilityValue::System);
    inspectedPageSettings.setForcedPrefersContrastAccessibilityValue(ForcedAccessibilityValue::System);

    m_client->setDeveloperPreferenceOverride(InspectorBackendClient::DeveloperPreference::PrivateClickMeasurementDebugModeEnabled, std::nullopt);
    m_client->setDeveloperPreferenceOverride(InspectorBackendClient::DeveloperPreference::ITPDebugModeEnabled, std::nullopt);
    m_client->setDeveloperPreferenceOverride(InspectorBackendClient::DeveloperPreference::MockCaptureDevicesEnabled, std::nullopt);
    m_client->setDeveloperPreferenceOverride(InspectorBackendClient::DeveloperPreference::NeedsSiteSpecificQuirks, std::nullopt);
}

double InspectorPageAgent::timestamp()
{
    return protect(protect(environment())->executionStopwatch())->elapsedTime().seconds();
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::reload(std::optional<bool>&& ignoreCache, std::optional<bool>&& revalidateAllResources)
{
    OptionSet<ReloadOption> reloadOptions;
    if (ignoreCache && *ignoreCache)
        reloadOptions.add(ReloadOption::FromOrigin);
    if (!revalidateAllResources || !*revalidateAllResources)
        reloadOptions.add(ReloadOption::ExpiredOnly);

    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame)
        return makeUnexpected("main frame is not local"_s);
    localMainFrame->loader().reload(reloadOptions);

    return { };
}

void InspectorPageAgent::overrideUserAgent(const String& value, Ref<OverrideUserAgentCallback>&& callback)
{
    m_userAgentOverride = value;

    callback->sendSuccess();
}

static std::optional<InspectorBackendClient::DeveloperPreference> developerPreferenceForSetting(Inspector::Protocol::Page::Setting setting)
{
    switch (setting) {
    case Inspector::Protocol::Page::Setting::PrivateClickMeasurementDebugModeEnabled:
        return InspectorBackendClient::DeveloperPreference::PrivateClickMeasurementDebugModeEnabled;
    case Inspector::Protocol::Page::Setting::ITPDebugModeEnabled:
        return InspectorBackendClient::DeveloperPreference::ITPDebugModeEnabled;
    case Inspector::Protocol::Page::Setting::MockCaptureDevicesEnabled:
        return InspectorBackendClient::DeveloperPreference::MockCaptureDevicesEnabled;
    case Inspector::Protocol::Page::Setting::NeedsSiteSpecificQuirks:
        return InspectorBackendClient::DeveloperPreference::NeedsSiteSpecificQuirks;
    default:
        return std::nullopt;
    }
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::overrideSetting(Inspector::Protocol::Page::Setting setting, std::optional<bool>&& value)
{
    if (auto developerPreference = developerPreferenceForSetting(setting))
        m_client->setDeveloperPreferenceOverride(*developerPreference, value);

    applySettingOverride(protect(m_inspectedPage).get(), setting, value);

    return { };
}

bool InspectorPageAgent::applySettingOverride(Page& page, Inspector::Protocol::Page::Setting setting, std::optional<bool> value)
{
    auto& settings = page.settings();

    switch (setting) {
    case Inspector::Protocol::Page::Setting::PrivateClickMeasurementDebugModeEnabled:
    case Inspector::Protocol::Page::Setting::ITPDebugModeEnabled:
        return false;

    case Inspector::Protocol::Page::Setting::AuthorAndUserStylesEnabled:
        settings.setAuthorAndUserStylesEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::FixedBackgroundsPaintRelativeToDocument:
        settings.setFixedBackgroundsPaintRelativeToDocumentInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::FullScreenEnabled:
        settings.setFullScreenEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::ICECandidateFilteringEnabled:
        settings.setICECandidateFilteringEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::ImagesEnabled:
        settings.setImagesEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::InputTypeMonthEnabled:
        settings.setInputTypeMonthEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::InputTypeWeekEnabled:
        settings.setInputTypeWeekEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::MediaCaptureRequiresSecureConnection:
        settings.setMediaCaptureRequiresSecureConnectionInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::MockCaptureDevicesEnabled:
        settings.setMockCaptureDevicesEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::NeedsSiteSpecificQuirks:
        settings.setNeedsSiteSpecificQuirksInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::NotificationsEnabled:
        settings.setNotificationsEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::PointerLockEnabled:
        settings.setPointerLockEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::PushAPIEnabled:
        settings.setPushAPIEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::ScriptEnabled:
        settings.setScriptEnabledInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::ShowDebugBorders:
        settings.setShowDebugBordersInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::ShowRepaintCounter:
        settings.setShowRepaintCounterInspectorOverride(value);
        return true;

    case Inspector::Protocol::Page::Setting::WebSecurityEnabled:
        settings.setWebSecurityEnabledInspectorOverride(value);
        return true;
    }

    ASSERT_NOT_REACHED();
    return false;
}

void InspectorPageAgent::overrideUserPreference(Inspector::Protocol::Page::UserPreferenceName preference, std::optional<Inspector::Protocol::Page::UserPreferenceValue>&& value, Ref<OverrideUserPreferenceCallback>&& callback)
{
    switch (preference) {
    case Inspector::Protocol::Page::UserPreferenceName::PrefersReducedMotion:
        overridePrefersReducedMotion(WTF::move(value));
        callback->sendSuccess();
        return;

    case Inspector::Protocol::Page::UserPreferenceName::PrefersContrast:
        overridePrefersContrast(WTF::move(value));
        callback->sendSuccess();
        return;

    case Inspector::Protocol::Page::UserPreferenceName::PrefersColorScheme:
        overridePrefersColorScheme(WTF::move(value));
        callback->sendSuccess();
        return;
    }

    ASSERT_NOT_REACHED();
    callback->sendSuccess();
}

void InspectorPageAgent::overridePrefersReducedMotion(std::optional<Inspector::Protocol::Page::UserPreferenceValue>&& value)
{
    ForcedAccessibilityValue forcedValue = ForcedAccessibilityValue::System;

    if (value == Inspector::Protocol::Page::UserPreferenceValue::Reduce)
        forcedValue = ForcedAccessibilityValue::On;
    else if (value == Inspector::Protocol::Page::UserPreferenceValue::NoPreference)
        forcedValue = ForcedAccessibilityValue::Off;

    m_inspectedPage->settings().setForcedPrefersReducedMotionAccessibilityValue(forcedValue);
    protect(m_inspectedPage)->accessibilitySettingsDidChange();
}

void InspectorPageAgent::overridePrefersContrast(std::optional<Inspector::Protocol::Page::UserPreferenceValue>&& value)
{
    ForcedAccessibilityValue forcedValue = ForcedAccessibilityValue::System;

    if (value == Inspector::Protocol::Page::UserPreferenceValue::More)
        forcedValue = ForcedAccessibilityValue::On;
    else if (value == Inspector::Protocol::Page::UserPreferenceValue::NoPreference)
        forcedValue = ForcedAccessibilityValue::Off;

    m_inspectedPage->settings().setForcedPrefersContrastAccessibilityValue(forcedValue);
    protect(m_inspectedPage)->accessibilitySettingsDidChange();
}

void InspectorPageAgent::overridePrefersColorScheme(std::optional<Inspector::Protocol::Page::UserPreferenceValue>&& value)
{
#if ENABLE(DARK_MODE_CSS)
    Ref inspectedPage = m_inspectedPage;
    if (!value)
        inspectedPage->setUseDarkAppearanceOverride(std::nullopt);
    else if (value == Inspector::Protocol::Page::UserPreferenceValue::Light)
        inspectedPage->setUseDarkAppearanceOverride(false);
    else if (value == Inspector::Protocol::Page::UserPreferenceValue::Dark)
        inspectedPage->setUseDarkAppearanceOverride(true);
#else
    UNUSED_PARAM(value);
#endif
}

void InspectorPageAgent::applyUserPreferenceOverride(Page& page, InspectorBackendClient::UserPreference preference, std::optional<bool> value)
{
    auto forcedValue = ForcedAccessibilityValue::System;
    if (value)
        forcedValue = *value ? ForcedAccessibilityValue::On : ForcedAccessibilityValue::Off;

    switch (preference) {
    case InspectorBackendClient::UserPreference::PrefersReducedMotion:
        page.settings().setForcedPrefersReducedMotionAccessibilityValue(forcedValue);
        page.accessibilitySettingsDidChange();
        return;

    case InspectorBackendClient::UserPreference::PrefersContrast:
        page.settings().setForcedPrefersContrastAccessibilityValue(forcedValue);
        page.accessibilitySettingsDidChange();
        return;

    case InspectorBackendClient::UserPreference::PrefersDarkColorScheme:
#if ENABLE(DARK_MODE_CSS)
        page.setUseDarkAppearanceOverride(value);
#endif
        return;
    }

    ASSERT_NOT_REACHED();
}

NODELETE static Inspector::Protocol::Page::CookieSameSitePolicy cookieSameSitePolicyJSON(Cookie::SameSitePolicy policy)
{
    switch (policy) {
    case Cookie::SameSitePolicy::None:
        return Inspector::Protocol::Page::CookieSameSitePolicy::None;
    case Cookie::SameSitePolicy::Lax:
        return Inspector::Protocol::Page::CookieSameSitePolicy::Lax;
    case Cookie::SameSitePolicy::Strict:
        return Inspector::Protocol::Page::CookieSameSitePolicy::Strict;
    }
    ASSERT_NOT_REACHED();
    return Inspector::Protocol::Page::CookieSameSitePolicy::None;
}

static Ref<Inspector::Protocol::Page::Cookie> buildObjectForCookie(const Cookie& cookie)
{
    Ref protocolCookie = Inspector::Protocol::Page::Cookie::create()
        .setName(cookie.name)
        .setValue(cookie.value)
        .setDomain(cookie.domain)
        .setPath(cookie.path)
        .setExpires(cookie.expires.value_or(0))
        .setSession(cookie.session)
        .setHttpOnly(cookie.httpOnly)
        .setSecure(cookie.secure)
        .setSameSite(cookieSameSitePolicyJSON(cookie.sameSite))
        .release();
    if (!cookie.partitionKey.isEmpty())
        protocolCookie->setPartitionKey(cookie.partitionKey);

    return protocolCookie;
}

static Ref<JSON::ArrayOf<Inspector::Protocol::Page::Cookie>> buildArrayForCookies(ListHashSet<Cookie>& cookiesList)
{
    auto cookies = JSON::ArrayOf<Inspector::Protocol::Page::Cookie>::create();

    for (const auto& cookie : cookiesList)
        cookies->addItem(buildObjectForCookie(cookie));

    return cookies;
}

Inspector::Protocol::ErrorStringOr<Ref<JSON::ArrayOf<Inspector::Protocol::Page::Cookie>>> InspectorPageAgent::getCookies()
{
    ListHashSet<Cookie> allRawCookies;

    for (RefPtr frame = &m_inspectedPage->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame))
            ResourceUtilities::collectRawCookiesForFrame(*localFrame, allRawCookies);
    }

    return buildArrayForCookies(allRawCookies);
}

static std::optional<Cookie> parseCookieObject(Inspector::Protocol::ErrorString& errorString, Ref<JSON::Object>&& cookieObjectMoveIn)
{
    const Ref cookieObject = WTF::move(cookieObjectMoveIn);
    Cookie cookie;

    cookie.name = cookieObject->getString("name"_s);
    if (!cookie.name) {
        errorString = "Invalid value for key name in given cookie"_s;
        return std::nullopt;
    }

    cookie.value = cookieObject->getString("value"_s);
    if (!cookie.value) {
        errorString = "Invalid value for key value in given cookie"_s;
        return std::nullopt;
    }

    cookie.domain = cookieObject->getString("domain"_s);
    if (!cookie.domain) {
        errorString = "Invalid value for key domain in given cookie"_s;
        return std::nullopt;
    }

    cookie.path = cookieObject->getString("path"_s);
    if (!cookie.path) {
        errorString = "Invalid value for key path in given cookie"_s;
        return std::nullopt;
    }

    auto httpOnly = cookieObject->getBoolean("httpOnly"_s);
    if (!httpOnly) {
        errorString = "Invalid value for key httpOnly in given cookie"_s;
        return std::nullopt;
    }

    cookie.httpOnly = *httpOnly;

    auto secure = cookieObject->getBoolean("secure"_s);
    if (!secure) {
        errorString = "Invalid value for key secure in given cookie"_s;
        return std::nullopt;
    }

    cookie.secure = *secure;

    auto session = cookieObject->getBoolean("session"_s);
    cookie.expires = cookieObject->getDouble("expires"_s);
    if (!session && !cookie.expires) {
        errorString = "Invalid value for key expires in given cookie"_s;
        return std::nullopt;
    }

    cookie.session = session.value_or(false);

    String sameSiteString = cookieObject->getString("sameSite"_s);
    if (!sameSiteString) {
        errorString = "Invalid value for key sameSite in given cookie"_s;
        return std::nullopt;
    }

    auto sameSite = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::Page::CookieSameSitePolicy>(sameSiteString);
    if (!sameSite) {
        errorString = "Invalid value for key sameSite in given cookie"_s;
        return std::nullopt;
    }

    switch (sameSite.value()) {
    case Inspector::Protocol::Page::CookieSameSitePolicy::None:
        cookie.sameSite = Cookie::SameSitePolicy::None;
        break;

    case Inspector::Protocol::Page::CookieSameSitePolicy::Lax:
        cookie.sameSite = Cookie::SameSitePolicy::Lax;
        break;

    case Inspector::Protocol::Page::CookieSameSitePolicy::Strict:
        cookie.sameSite = Cookie::SameSitePolicy::Strict;
        break;
    }

    cookie.partitionKey = cookieObject->getString("partitionKey"_s);

    return cookie;
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setCookie(Ref<JSON::Object>&& cookieObject, std::optional<bool>&& shouldPartition)
{
    Inspector::Protocol::ErrorString errorString;

    auto cookie = parseCookieObject(errorString, WTF::move(cookieObject));
    if (!cookie)
        return makeUnexpected(errorString);

    auto shouldPartitionCookie = shouldPartition.value_or(false) ? ShouldPartitionCookie::Yes : ShouldPartitionCookie::No;
    for (RefPtr frame = &m_inspectedPage->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        RefPtr document = localFrame->document();
        if (!document)
            continue;
        RefPtr page = document->page();
        if (!page)
            continue;
        if (!RegistrableDomain::uncheckedCreateFromHost(cookie->domain).matches(document->firstPartyForCookies()))
            continue;
        if (!RegistrableDomain(document->cookieURL()).matches(document->firstPartyForCookies()))
            continue;
        page->cookieJar().setRawCookie(*document, document->cookieURL(), cookie.value(), shouldPartitionCookie);
    }

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::deleteCookie(const String& cookieName, const String& url)
{
    URL parsedURL({ }, url.impl());
    for (RefPtr frame = &m_inspectedPage->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        RefPtr document = localFrame->document();
        if (!document)
            continue;
        RefPtr page = document->page();
        if (!page)
            continue;
        page->cookieJar().deleteCookie(*document, parsedURL, cookieName, [] { });
    }

    return { };
}

void InspectorPageAgent::getResourceTree(Ref<GetResourceTreeCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame) {
        callback->sendFailure("Main frame isn't local"_s);
        return;
    }

    callback->sendSuccess(buildObjectForFrameTree(localMainFrame.get()));
}

void InspectorPageAgent::getResourceContent(const Inspector::Protocol::Network::FrameId& frameId, const String& url, Ref<GetResourceContentCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    Inspector::Protocol::ErrorString errorString;

    RefPtr frame = assertFrame(errorString, frameId);
    if (!frame) {
        callback->sendFailure(errorString);
        return;
    }

    String content;
    bool base64Encoded = false;

    // Behavior is identical to the previous synchronous implementation: on a resource-lookup
    // miss resourceContent() sets errorString but leaves content empty, and we still report
    // success with that empty content (the frontend tolerates empty content on this path).
    // Only the return mechanism changed (sync tuple -> async callback) for the Page.json
    // "async" flip required by ProxyingPageAgent's cross-process implementation.
    ResourceUtilities::resourceContent(errorString, frame.get(), URL({ }, url.impl()), &content, &base64Encoded);

    callback->sendSuccess(content, base64Encoded);
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setBootstrapScript(const String& source)
{
    m_bootstrapScript = source;

    return { };
}

void InspectorPageAgent::searchInResource(const Inspector::Protocol::Network::FrameId& frameId, const String& url, const String& query, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, const Inspector::Protocol::Network::RequestId& requestId, Ref<SearchInResourceCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    Inspector::Protocol::ErrorString errorString;

    if (!!requestId) {
        if (CheckedPtr networkAgent = Ref { m_instrumentingAgents.get() }->enabledNetworkAgent()) {
            RefPtr<JSON::ArrayOf<Inspector::Protocol::GenericTypes::SearchMatch>> result;
            networkAgent->searchInRequest(errorString, requestId, query, caseSensitive && *caseSensitive, isRegex && *isRegex, result);
            if (!result) {
                callback->sendFailure(errorString);
                return;
            }
            callback->sendSuccess(result.releaseNonNull());
            return;
        }
    }

    RefPtr frame = assertFrame(errorString, frameId);
    if (!frame) {
        callback->sendFailure(errorString);
        return;
    }

    RefPtr loader = ResourceUtilities::assertDocumentLoader(errorString, frame.get());
    if (!loader) {
        callback->sendFailure(errorString);
        return;
    }

    URL parsedURL({ }, url.impl());

    String content;
    bool success = false;
    if (equalIgnoringFragmentIdentifier(parsedURL, loader->url()))
        success = ResourceUtilities::mainResourceContent(frame.get(), false, &content);

    if (!success) {
        if (RefPtr resource = ResourceUtilities::cachedResource(frame.get(), parsedURL)) {
            if (auto textContent = ResourceUtilities::textContentForCachedResource(*resource)) {
                content = *textContent;
                success = true;
            }
        }
    }

    if (!success) {
        callback->sendSuccess(JSON::ArrayOf<Inspector::Protocol::GenericTypes::SearchMatch>::create());
        return;
    }

    callback->sendSuccess(ContentSearchUtilities::searchInTextByLines(content.impl(), query.impl(), caseSensitive && *caseSensitive, isRegex && *isRegex));
}

static Ref<Inspector::Protocol::Page::SearchResult> buildObjectForSearchResult(const Inspector::Protocol::Network::FrameId& frameId, const String& url, int matchesCount)
{
    return Inspector::Protocol::Page::SearchResult::create()
        .setUrl(url)
        .setFrameId(frameId)
        .setMatchesCount(matchesCount)
        .release();
}

void InspectorPageAgent::searchInResources(const String& text, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<SearchInResourcesCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    auto result = JSON::ArrayOf<Inspector::Protocol::Page::SearchResult>::create();

    auto searchType = (isRegex && *isRegex) ? ContentSearchUtilities::SearchType::Regex : ContentSearchUtilities::SearchType::ContainsString;
    auto searchCaseSensitive = (caseSensitive && *caseSensitive) ? ContentSearchUtilities::SearchCaseSensitive::Yes : ContentSearchUtilities::SearchCaseSensitive::No;
    auto regex = ContentSearchUtilities::createRegularExpressionForString(text.impl(), searchType, searchCaseSensitive);

    // FIXME: rework this frame tree traversal as it won't work with Site Isolation enabled.
    HashSet<String> searchedURLs;
    for (RefPtr frame = &m_inspectedPage->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        for (RefPtr cachedResource : ResourceUtilities::cachedResourcesForFrame(localFrame.get())) {
            if (auto textContent = ResourceUtilities::textContentForCachedResource(*cachedResource)) {
                searchedURLs.add(cachedResource->url().string());
                int matchesCount = ContentSearchUtilities::countRegularExpressionMatches(regex, textContent->impl());
                if (matchesCount)
                    result->addItem(buildObjectForSearchResult(frameId(localFrame.get()), cachedResource->url().string(), matchesCount));
            }
        }
    }

    if (CheckedPtr networkAgent = Ref { m_instrumentingAgents.get() }->enabledNetworkAgent())
        networkAgent->searchOtherRequests(regex, result, searchedURLs);

    callback->sendSuccess(WTF::move(result));
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setShowRulers(bool showRulers)
{
    protect(overlay())->setShowRulers(showRulers);

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setShowPaintRects(bool show)
{
    m_showPaintRects = show;
    m_client->setShowPaintRects(show);

    if (m_client->overridesShowPaintRects())
        return { };

    protect(overlay())->setShowPaintRects(show);

    return { };
}

void InspectorPageAgent::domContentEventFired(LocalFrame& frame)
{
    if (frame.isMainFrame())
        m_isFirstLayoutAfterOnLoad = true;
    m_frontendDispatcher->domContentEventFired(timestamp(), frameId(&frame));
}

void InspectorPageAgent::loadEventFired(LocalFrame& frame)
{
    m_frontendDispatcher->loadEventFired(timestamp(), frameId(&frame));
}

void InspectorPageAgent::frameNavigated(LocalFrame& frame)
{
    m_frontendDispatcher->frameNavigated(buildObjectForFrame(&frame));
}

void InspectorPageAgent::frameAttached(LocalFrame& frame)
{
    if (m_inspectedPage->settings().siteIsolationEnabled())
        return;

    RefPtr parentFrame = frame.tree().parent();
    m_frontendDispatcher->frameAttached(frameId(&frame), parentFrame ? frameId(parentFrame.get()) : String());
}

void InspectorPageAgent::frameDetached(LocalFrame& frame)
{
    auto identifier = protect(m_inspectedPage->inspectorController().identifierRegistry())->takeFrame(frame);
    if (identifier.isNull())
        return;
    m_frontendDispatcher->frameDetached(identifier);
}

void InspectorPageAgent::navigatedWithinDocument(LocalFrame& frame)
{
    RefPtr document = frame.document();
    if (!document)
        return;
    m_frontendDispatcher->navigatedWithinDocument(frameId(&frame), document->url().string(), document->baseURL().string());
}

Frame* InspectorPageAgent::frameForId(const Inspector::Protocol::Network::FrameId& frameId)
{
    return protect(m_inspectedPage->inspectorController().identifierRegistry())->frameForId(frameId);
}

String InspectorPageAgent::frameId(Frame* frame)
{
    return protect(m_inspectedPage->inspectorController().identifierRegistry())->frameId(frame);
}

String InspectorPageAgent::loaderId(DocumentLoader* loader)
{
    return protect(m_inspectedPage->inspectorController().identifierRegistry())->loaderId(loader);
}

RefPtr<LocalFrame> InspectorPageAgent::assertFrame(Inspector::Protocol::ErrorString& errorString, const Inspector::Protocol::Network::FrameId& frameId)
{
    return protect(m_inspectedPage->inspectorController().identifierRegistry())->assertFrame(errorString, frameId);
}

void InspectorPageAgent::loaderDetachedFromFrame(DocumentLoader& loader)
{
    protect(m_inspectedPage->inspectorController().identifierRegistry())->takeLoader(loader);
}

void InspectorPageAgent::accessibilitySettingsDidChange()
{
    defaultUserPreferencesDidChange();
}

void InspectorPageAgent::defaultUserPreferencesDidChange()
{
    auto defaultUserPreferences = JSON::ArrayOf<Inspector::Protocol::Page::UserPreference>::create();

    bool prefersReducedMotion = Theme::singleton().userPrefersReducedMotion();

    auto prefersReducedMotionUserPreference = Inspector::Protocol::Page::UserPreference::create()
        .setName(Inspector::Protocol::Page::UserPreferenceName::PrefersReducedMotion)
        .setValue(prefersReducedMotion ? Inspector::Protocol::Page::UserPreferenceValue::Reduce : Inspector::Protocol::Page::UserPreferenceValue::NoPreference)
        .release();

    defaultUserPreferences->addItem(WTF::move(prefersReducedMotionUserPreference));

    bool prefersContrast = Theme::singleton().userPreferredContrast() == InterfaceContrastPreference::MoreContrast;

    auto prefersContrastUserPreference = Inspector::Protocol::Page::UserPreference::create()
        .setName(Inspector::Protocol::Page::UserPreferenceName::PrefersContrast)
        .setValue(prefersContrast ? Inspector::Protocol::Page::UserPreferenceValue::More : Inspector::Protocol::Page::UserPreferenceValue::NoPreference)
        .release();

    defaultUserPreferences->addItem(WTF::move(prefersContrastUserPreference));

#if ENABLE(DARK_MODE_CSS)
    auto prefersColorSchemeUserPreference = Inspector::Protocol::Page::UserPreference::create()
        .setName(Inspector::Protocol::Page::UserPreferenceName::PrefersColorScheme)
        .setValue(m_inspectedPage->defaultUseDarkAppearance() ? Inspector::Protocol::Page::UserPreferenceValue::Dark : Inspector::Protocol::Page::UserPreferenceValue::Light)
        .release();

    defaultUserPreferences->addItem(WTF::move(prefersColorSchemeUserPreference));
#endif

    m_frontendDispatcher->defaultUserPreferencesDidChange(WTF::move(defaultUserPreferences));
}

#if ENABLE(DARK_MODE_CSS)
void InspectorPageAgent::defaultAppearanceDidChange()
{
    defaultUserPreferencesDidChange();
}
#endif

void InspectorPageAgent::didClearWindowObjectInWorld(LocalFrame& frame, DOMWrapperWorld& world)
{
    if (&world != &mainThreadNormalWorldSingleton())
        return;

    if (m_bootstrapScript.isEmpty())
        return;

    if (auto* pageRuntimeAgent = Ref { m_instrumentingAgents.get() }->enabledPageRuntimeAgent()) {
        if (pageRuntimeAgent->ignoreDidClearWindowObject())
            return;
    }

    evaluateBootstrapScript(frame, m_bootstrapScript);
}

void InspectorPageAgent::evaluateBootstrapScript(LocalFrame& frame, const String& source)
{
    protect(frame.script())->evaluateIgnoringException(ScriptSourceCode(source, JSC::SourceTaintedOrigin::Untainted, URL { "web-inspector://bootstrap.js"_s }));
}

void InspectorPageAgent::didPaint(RenderObject& renderer, const LayoutRect& rect)
{
    if (!m_showPaintRects)
        return;

    LayoutRect absoluteRect = LayoutRect(renderer.localToAbsoluteQuad(FloatRect(rect)).boundingBox());
    RefPtr view = protect(renderer.document())->view();

    LayoutRect rootRect = absoluteRect;
    Ref localFrame = view->frame();
    if (!localFrame->isMainFrame()) {
        IntRect mainFrameViewRect = view->contentsToMainFrameView(snappedIntRect(absoluteRect));
        rootRect = protect(protect(localFrame->mainFrame())->virtualView())->rootViewToContents(mainFrameViewRect);
    }

    if (m_client->overridesShowPaintRects()) {
        m_client->showPaintRect(rootRect);
        return;
    }

    protect(overlay())->showPaintRect(rootRect);
}

void InspectorPageAgent::didLayout()
{
    bool isFirstLayout = m_isFirstLayoutAfterOnLoad;
    if (isFirstLayout)
        m_isFirstLayoutAfterOnLoad = false;

    protect(overlay())->update();
}

void InspectorPageAgent::didScroll()
{
    protect(m_overlay)->update();
}

void InspectorPageAgent::didRecalculateStyle()
{
    protect(overlay())->update();
}

Ref<Inspector::Protocol::Page::Frame> InspectorPageAgent::buildObjectForFrame(LocalFrame* frame)
{
    ASSERT_ARG(frame, frame);

    RefPtr documentLoader = frame->loader().documentLoader();
    RefPtr document = frame->document();
    auto frameObject = Inspector::Protocol::Page::Frame::create()
        .setId(frameId(frame))
        .setLoaderId(loaderId(documentLoader))
        .setUrl(document->url().string())
        .setMimeType(documentLoader->responseMIMEType())
        .setSecurityOrigin(protect(document->securityOrigin())->toRawString())
        .release();
    if (frame->tree().parent())
        frameObject->setParentId(frameId(protect(dynamicDowncast<LocalFrame>(frame->tree().parent()))));
    if (frame->ownerElement()) {
        String name = frame->ownerElement()->getNameAttribute();
        if (name.isEmpty())
            name = frame->ownerElement()->attributeWithoutSynchronization(HTMLNames::idAttr);
        frameObject->setName(name);
    }

    return frameObject;
}

Ref<Inspector::Protocol::Page::FrameResourceTree> InspectorPageAgent::buildObjectForFrameTree(Frame* frame)
{
    ASSERT_ARG(frame, frame);

    // RemoteFrame: build a stub tree with no subresources or children.
    if (auto* remoteFrame = dynamicDowncast<RemoteFrame>(frame)) {
        Ref origin = remoteFrame->frameDocumentSecurityOriginOrOpaque();
        auto frameObject = Inspector::Protocol::Page::Frame::create()
            .setId(Inspector::IdentifierRegistry::protocolFrameId(remoteFrame->frameID(), remoteFrame->hostingProcessIdentifier()))
            .setLoaderId(emptyString())
            .setUrl(origin->toRawString())
            .setMimeType("text/html"_s)
            .setSecurityOrigin(origin->toRawString())
            .release();
        if (RefPtr parent = dynamicDowncast<LocalFrame>(frame->tree().parent()))
            frameObject->setParentId(frameId(parent));
        if (RefPtr ownerElement = remoteFrame->ownerElement()) {
            String name = ownerElement->getNameAttribute();
            if (name.isEmpty())
                name = ownerElement->attributeWithoutSynchronization(HTMLNames::idAttr);
            frameObject->setName(name);
        }
        return Inspector::Protocol::Page::FrameResourceTree::create()
            .setFrame(WTF::move(frameObject))
            .setResources(JSON::ArrayOf<Inspector::Protocol::Page::FrameResource>::create())
            .release();
    }

    RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
    if (!localFrame) {
        // A non-null Frame is either a RemoteFrame (handled above) or a LocalFrame; if that ever
        // changes, degrade to a resource-less stub rather than dereferencing null.
        return Inspector::Protocol::Page::FrameResourceTree::create()
            .setFrame(Inspector::Protocol::Page::Frame::create()
                .setId(frameId(frame))
                .setLoaderId(emptyString())
                .setUrl(emptyString())
                .setMimeType("text/html"_s)
                .setSecurityOrigin(emptyString())
                .release())
            .setResources(JSON::ArrayOf<Inspector::Protocol::Page::FrameResource>::create())
            .release();
    }

    auto frameObject = buildObjectForFrame(localFrame.get());
    auto result = Inspector::Protocol::Page::FrameResourceTree::create()
        .setFrame(WTF::move(frameObject))
        .setResources(ResourceUtilities::buildResourceObjectsForFrame(*localFrame))
        .release();

    RefPtr<JSON::ArrayOf<Inspector::Protocol::Page::FrameResourceTree>> childrenArray;
    for (RefPtr child = localFrame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (!childrenArray) {
            childrenArray = JSON::ArrayOf<Inspector::Protocol::Page::FrameResourceTree>::create();
            result->setChildFrames(*childrenArray);
        }
        childrenArray->addItem(buildObjectForFrameTree(child));
    }
    return result;
}

Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setEmulatedMedia(const String& media)
{
    setEmulatedMediaInternal(media, InspectorBackendClient::EmulatedMediaRelay::Yes);
    return { };
}

void InspectorPageAgent::setEmulatedMediaInternal(const String& media, InspectorBackendClient::EmulatedMediaRelay relay)
{
    // Under Site Isolation the client owns the override so that every process hosting a frame of this
    // page reads the same copy; this agent keeps none and only forwards. A same-value call (including
    // the clear from disable() when nothing is set) is not sent to other processes.
    if (m_client->ownsEmulatedMedia()) {
        auto currentMedia = m_client->emulatedMedia();
        if (media.isEmpty() ? currentMedia.isEmpty() : media == currentMedia)
            return;

        m_client->setEmulatedMedia(media, relay);
    } else {
        if (media == m_emulatedMedia)
            return;

        m_emulatedMedia = AtomString(media);
    }

    // FIXME: Schedule a rendering update instead of synchronously updating the layout.
    Ref inspectedPage = m_inspectedPage;
    inspectedPage->updateStyleAfterChangeInEnvironment();

    RefPtr document = inspectedPage->localTopDocument();
    if (!document)
        return;

    document->updateLayout();
    document->evaluateMediaQueriesAndReportChanges();
}

void InspectorPageAgent::applyUserAgentOverride(String& userAgent)
{
    if (!m_userAgentOverride.isEmpty())
        userAgent = m_userAgentOverride;
}

void InspectorPageAgent::applyEmulatedMedia(AtomString& media)
{
    if (m_client->ownsEmulatedMedia()) {
        if (auto emulatedMedia = m_client->emulatedMedia(); !emulatedMedia.isEmpty())
            media = AtomString { emulatedMedia };
        return;
    }

    if (!m_emulatedMedia.isEmpty())
        media = m_emulatedMedia;
}

void InspectorPageAgent::snapshotNode(Inspector::Protocol::DOM::NodeId nodeId, const String& targetId, Ref<SnapshotNodeCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    // Only the web-page target can reach the DOM agents of other targets.
    if (!targetId.isEmpty()) {
        callback->sendFailure("targetId is not supported by this target"_s);
        return;
    }

    Inspector::Protocol::ErrorString errorString;

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    ASSERT(domAgent);
    RefPtr node = domAgent->assertNode(errorString, nodeId);
    if (!node) {
        callback->sendFailure(errorString);
        return;
    }

    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame) {
        callback->sendFailure("Main frame isn't local"_s);
        return;
    }

    RefPtr snapshot = WebCore::snapshotNode(*localMainFrame, *node, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() });
    if (!snapshot) {
        callback->sendFailure("Could not capture snapshot"_s);
        return;
    }
    callback->sendSuccess(encodeDataURL(WTF::move(snapshot), "image/png"_s));
}

auto InspectorPageAgent::snapshotParameters(std::optional<double>&& scale, std::optional<Inspector::Protocol::GenericTypes::ImageFormat>&& format, std::optional<int>&& quality) -> Inspector::Protocol::ErrorStringOr<SnapshotParameters>
{
    if (scale && !(*scale > 0 && std::isfinite(*scale)))
        return makeUnexpected("Scale must be greater than 0"_s);

    if (quality && (*quality < 0 || *quality > 100))
        return makeUnexpected("Quality must be between 0 and 100"_s);

    SnapshotParameters parameters;
    if (scale)
        parameters.scale = *scale;

    switch (format.value_or(Inspector::Protocol::GenericTypes::ImageFormat::PNG)) {
    case Inspector::Protocol::GenericTypes::ImageFormat::PNG:
        parameters.mimeType = "image/png"_s;
        break;
    case Inspector::Protocol::GenericTypes::ImageFormat::JPEG:
        parameters.mimeType = "image/jpeg"_s;
        parameters.quality = quality.value_or(80) / 100.0;
        break;
    case Inspector::Protocol::GenericTypes::ImageFormat::WebP:
        parameters.mimeType = "image/webp"_s;
        // The encoders make a lossless image for a quality of 1.
        parameters.quality = quality.value_or(100) / 100.0;
        break;
    }

    // Not all ports can encode all formats. For example, CoreGraphics has no WebP encoder.
    if (!MIMETypeRegistry::isSupportedImageMIMETypeForEncoding(parameters.mimeType))
        return makeUnexpected("Image format is not supported"_s);

    return parameters;
}

void InspectorPageAgent::snapshotRect(int x, int y, int width, int height, Inspector::Protocol::Page::CoordinateSystem coordinateSystem, std::optional<double>&& scale, std::optional<Inspector::Protocol::GenericTypes::ImageFormat>&& format, std::optional<int>&& quality, Ref<SnapshotRectCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    auto parameters = snapshotParameters(WTF::move(scale), WTF::move(format), WTF::move(quality));
    if (!parameters) {
        callback->sendFailure(parameters.error());
        return;
    }

    SnapshotOptions options { { }, PixelFormat::BGRA8, ColorSpace::SRGB(), parameters->scale };
    if (coordinateSystem == Inspector::Protocol::Page::CoordinateSystem::Viewport)
        options.flags.add(SnapshotFlags::InViewCoordinates);

    IntRect rectangle(x, y, width, height);
    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame) {
        callback->sendFailure("Main frame isn't local"_s);
        return;
    }
    RefPtr snapshot = snapshotFrameRect(*localMainFrame, rectangle, WTF::move(options));

    if (!snapshot) {
        callback->sendFailure("Could not capture snapshot"_s);
        return;
    }
    callback->sendSuccess(encodeDataURL(WTF::move(snapshot), parameters->mimeType, parameters->quality));
}

#if ENABLE(WEB_ARCHIVE) && USE(CF)
void InspectorPageAgent::archive(Ref<ArchiveCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame) {
        callback->sendFailure("Main frame isn't local"_s);
        return;
    }

    auto archive = LegacyWebArchive::create(*localMainFrame);
    if (!archive) {
        callback->sendFailure("Could not create web archive for main frame"_s);
        return;
    }

    RetainPtr<CFDataRef> buffer = archive->rawDataRepresentation();
    callback->sendSuccess(base64EncodeToString(span(buffer.get())));
}
#endif

#if !PLATFORM(COCOA)
Inspector::Protocol::ErrorStringOr<void> InspectorPageAgent::setScreenSizeOverride(std::optional<int>&& width, std::optional<int>&& height)
{
    if (width.has_value() != height.has_value())
        return makeUnexpected("Screen width and height override should be both specified or omitted"_s);

    if (width && *width <= 0)
        return makeUnexpected("Screen width override should be a positive integer"_s);

    if (height && *height <= 0)
        return makeUnexpected("Screen height override should be a positive integer"_s);

    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    if (!localMainFrame)
        return makeUnexpected("Main frame isn't local"_s);
    localMainFrame->setOverrideScreenSize(FloatSize(width.value_or(0), height.value_or(0)));
    return { };
}
#endif

} // namespace WebCore
