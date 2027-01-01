/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#if ENABLE(WK_WEB_EXTENSIONS)

#import "APIArray.h"
#import "APIContentRuleList.h"
#import "APIContentRuleListStore.h"
#import "APIData.h"
#import "APIPageConfiguration.h"
#import "APIWebsitePolicies.h"
#import "CocoaHelpers.h"
#import "ContextMenuContextData.h"
#import "FormDataReference.h"
#import "Logging.h"
#import "PageLoadStateObserver.h"
#import "ResourceLoadInfo.h"
#import "WKNSArray.h"
#import "WKNSData.h"
#import "WKNSError.h"
#import "WKNavigationActionPrivate.h"
#import "WKNavigationDelegatePrivate.h"
#import "WKOpenPanelParametersPrivate.h"
#import "WKPreferencesPrivate.h"
#import "WKUIDelegatePrivate.h"
#import "WKWebExtensionContextInternal.h"
#import "WKWebExtensionControllerDelegatePrivate.h"
#import "WKWebExtensionControllerInternal.h"
#import "WKWebExtensionMatchPatternInternal.h"
#import "WKWebExtensionPermission.h"
#import "WKWebExtensionTab.h"
#import "WKWebExtensionWindow.h"
#import "WKWebViewConfigurationInternal.h"
#import "WKWebViewInternal.h"
#import "WKWebpagePreferencesPrivate.h"
#import "WKWebsiteDataRecordInternal.h"
#import "WKWebsiteDataStoreInternal.h"
#import "WKWebsiteDataStorePrivate.h"
#import "WKWindowFeaturesPrivate.h"
#import "WebErrors.h"
#import "WebExtensionAction.h"
#import "WebExtensionConstants.h"
#import "WebExtensionContentRuleListBlockedLoadInfo.h"
#import "WebExtensionContextProxyMessages.h"
#import "WebExtensionDataType.h"
#import "WebExtensionDynamicScripts.h"
#import "WebExtensionMatchPattern.h"
#import "WebExtensionMenuItemContextParameters.h"
#import "WebExtensionPermission.h"
#import "WebExtensionTab.h"
#import "WebExtensionURLSchemeHandler.h"
#import "WebExtensionWindow.h"
#import "WebFrameProxy.h"
#import "WebPageProxy.h"
#import "WebPageProxyIdentifier.h"
#import "WebPreferences.h"
#import "WebScriptMessageHandler.h"
#import "WebUserContentControllerProxy.h"
#import "WebsiteDataFetchOption.h"
#import "WebsiteDataRecord.h"
#import "WebsiteDataStore.h"
#import "_WKWebExtensionContext.h"
#import "_WKWebExtensionDeclarativeNetRequestRule.h"
#import "_WKWebExtensionDeclarativeNetRequestTranslator.h"
#import <UniformTypeIdentifiers/UTType.h>
#import <WebCore/LocalizedStrings.h>
#import <WebCore/TextResourceDecoder.h>
#import <WebCore/UserScript.h>
#import <pal/spi/cocoa/NSKeyedUnarchiverSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/EnumTraits.h>
#import <wtf/FileSystem.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/URLParser.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

#if ENABLE(INSPECTOR_EXTENSIONS)
#import "WebInspectorUIExtensionControllerProxy.h"
#import "_WKInspectorInternal.h"
#endif

#if ENABLE(DNR_ON_RULE_MATCHED_DEBUG)
#import <WebCore/ContentRuleListMatchedRule.h>
#endif

static constexpr auto permissionRequestTimeout = 2_min;

static NSString * const backgroundContentEventListenersKey = @"BackgroundContentEventListeners";
static NSString * const backgroundContentEventListenersVersionKey = @"BackgroundContentEventListenersVersion";
static NSString * const lastSeenBaseURLStateKey = @"LastSeenBaseURL";
static NSString * const lastSeenBundleHashStateKey = @"LastSeenBundleHash";
static NSString * const lastSeenVersionStateKey = @"LastSeenVersion";
static NSString * const lastSeenDisplayNameStateKey = @"LastSeenDisplayName";
static NSString * const lastLoadedDeclarativeNetRequestHashStateKey = @"LastLoadedDeclarativeNetRequestHash";

// Read-only, legacy key. Use storageAccessLevelsKey instead.
static NSString * const sessionStorageAllowedInContentScriptsKey = @"SessionStorageAllowedInContentScripts";
static NSString * const storageAccessLevelsKey = @"StorageAccessLevels";

// Update this value when any changes are made to the WebExtensionEventListenerType enum.
static constexpr NSInteger currentBackgroundContentListenerStateVersion = 5;

// Update this value when any changes are made to the rule translation logic in _WKWebExtensionDeclarativeNetRequestRule.
static constexpr NSInteger currentDeclarativeNetRequestRuleTranslatorVersion = 9;

@interface _WKWebExtensionContextDelegate : NSObject <WKNavigationDelegate, WKUIDelegate> {
    WeakPtr<WebKit::WebExtensionContext> _webExtensionContext;
}

- (instancetype)initWithWebExtensionContext:(WebKit::WebExtensionContext&)context;

@end

@implementation _WKWebExtensionContextDelegate

- (instancetype)initWithWebExtensionContext:(WebKit::WebExtensionContext&)context
{
    if (!(self = [super init]))
        return nil;

    _webExtensionContext = context;

    return self;
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext)
        return;

    if (extensionContext->decidePolicyForNavigationAction(webView, navigationAction)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        return;
    }

    decisionHandler(WKNavigationActionPolicyCancel);
}

- (void)_webView:(WKWebView *)webView navigationDidFinishDocumentLoad:(WKNavigation *)navigation
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext)
        return;

    extensionContext->didFinishDocumentLoad(webView);
}

- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    [self webView:webView didFailNavigation:navigation withError:error];
}

- (void)webView:(WKWebView *)webView didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext)
        return;

    extensionContext->didFailNavigation(webView, API::Error::create(error));
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext)
        return;

    extensionContext->webViewWebContentProcessDidTerminate(webView);
}

- (void)webViewDidClose:(WKWebView *)webView
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext)
        return;

    extensionContext->webViewDidClose(webView);
}

#if PLATFORM(MAC)
- (void)webView:(WKWebView *)webView runOpenPanelWithParameters:(WKOpenPanelParameters *)parameters initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(NSArray<NSURL *> *URLs))completionHandler
{
    RefPtr extensionContext = _webExtensionContext.get();
    if (!extensionContext) {
        completionHandler(nil);
        return;
    }

    extensionContext->runOpenPanel(webView, parameters, completionHandler);
}
#endif // PLATFORM(MAC)

@end

namespace WebKit {

using namespace WebExtensionDynamicScripts;

WebExtensionContext::WebExtensionContext(Ref<WebExtension>&& extension)
    : WebExtensionContext()
{
    m_extension = extension.ptr();
    m_baseURL = URL { makeString("webkit-extension://"_s, uniqueIdentifier(), '/').releaseImpl() };
    lazyInitialize(m_delegate, adoptNS([[_WKWebExtensionContextDelegate alloc] initWithWebExtensionContext:*this]));
    lazyInitialize(m_tabDelegateToIdentifierMap, retainPtr([NSMapTable weakToStrongObjectsMapTable]));
}

void WebExtensionContext::recordError(Ref<API::Error> error)
{
    RELEASE_LOG_ERROR(Extensions, "Error recorded: %{public}@", privacyPreservingDescription(error->platformError()));

    // Only the first occurrence of each error is recorded in the array. This prevents duplicate errors,
    // such as repeated "resource not found" errors, from being included multiple times.
    if (m_errors.containsIf([&](auto& existingError) { return existingError->localizedDescription() == error->localizedDescription(); }))
        return;

    [wrapper() willChangeValueForKey:@"errors"];
    m_errors.append(error);
    [wrapper() didChangeValueForKey:@"errors"];

    dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }]() {
        [NSNotificationCenter.defaultCenter postNotificationName:WKWebExtensionContextErrorsDidUpdateNotification object:wrapper() userInfo:nil];
    }).get());
}

void WebExtensionContext::clearError(Error error)
{
    if (!m_errors.size())
        return;

    auto errorCode = toAPIError(error);
    [wrapper() willChangeValueForKey:@"errors"];
    m_errors.removeAllMatching([&](auto& error) {
        return error->errorCode() == errorCode;
    });
    [wrapper() didChangeValueForKey:@"errors"];

    dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }]() {
        [NSNotificationCenter.defaultCenter postNotificationName:WKWebExtensionContextErrorsDidUpdateNotification object:wrapper() userInfo:nil];
    }).get());
}

std::expected<bool, RefPtr<API::Error>> WebExtensionContext::load(WebExtensionController& controller, String&& storageDirectory)
{
    if (isLoaded()) {
        RELEASE_LOG_ERROR(Extensions, "Extension context already loaded");
        return makeUnexpected(createError(Error::AlreadyLoaded));
    }

#if PLATFORM(IOS) || PLATFORM(VISION)
    RefPtr extension = m_extension;
    if (extension->backgroundContentIsPersistent()) {
        RELEASE_LOG_ERROR(Extensions, "Cannot load persistent background content on this platform");
        return makeUnexpected(extension->createError(WebExtension::Error::InvalidBackgroundPersistence));
    }
#endif

    m_storageDirectory = WTF::move(storageDirectory);
    m_extensionController = controller;
    m_contentScriptWorld = API::ContentWorld::sharedWorldWithName(makeString("WebExtension-"_s, m_uniqueIdentifier));

    readStateFromStorage();

    auto lastSeenBaseURL = URL { StringImpl::create(objectForKey<NSString>(m_state, lastSeenBaseURLStateKey)) };
    [m_state setObject:createNSString(m_baseURL.string()).get() forKey:lastSeenBaseURLStateKey];

    if (RetainPtr displayName = protect(m_extension)->displayName().createNSString())
        [m_state setObject:displayName.get() forKey:lastSeenDisplayNameStateKey];

    loadStorageAccessLevelsFromStorage();

    determineInstallReasonDuringLoad();

    writeStateToStorage();

    populateWindowsAndTabs();

    moveLocalStorageIfNeeded(lastSeenBaseURL, [this, protectedThis = Ref { *this }] {
        // The extension could have been unloaded before this was called.
        if (!isLoaded())
            return;

        removeStaleExtensionWebsiteData();

        m_safeToInjectContent = true;

        loadBackgroundWebViewDuringLoad();

#if ENABLE(INSPECTOR_EXTENSIONS)
        loadInspectorBackgroundPagesDuringLoad();
#endif

        loadRegisteredContentScripts();

        loadDeclarativeNetRequestRulesetStateFromStorage();
        loadDeclarativeNetRequestRules([](bool) { });

        // Notify the WebProcess that the extension loaded before we inject content scripts.
        // This will ensure that the content world is set up correctly (e.g. configured with the `browser` namespace).
        if (RefPtr controller = extensionController())
            controller->dispatchDidLoad(*this);

        addInjectedContent();
    });

    return true;
}

std::expected<bool, RefPtr<API::Error>> WebExtensionContext::unload()
{
    if (!isLoaded()) {
        RELEASE_LOG_ERROR(Extensions, "Extension context not loaded");
        return makeUnexpected(createError(Error::NotLoaded));
    }

    writeStateToStorage();

    unloadBackgroundWebView();
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    unloadOffscreenWebView();
#endif

    removeAllInjectedContent();

    invalidateStorage();
    unloadDeclarativeNetRequestState();

    m_privilegedIdentifier = std::nullopt;

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebExtensionContextAdditions.h>)
    additionsDidUnload();
#endif

    m_actionsToPerformAfterBackgroundContentLoads.clear();
    m_backgroundContentEventListeners.clear();
    m_backgroundContentHasLoadedOnce = false;
    m_eventListenerFrames.clear();
    m_installReason = InstallReason::None;
    m_previousVersion = nullString();
    m_safeToLoadBackgroundContent = false;
    m_backgroundContentLoadError = nil;

    m_registeredScriptsMap.clear();
    m_dynamicallyInjectedUserStyleSheets.clear();
    m_injectedScriptsPerPatternMap.clear();
    m_injectedStyleSheetsPerPatternMap.clear();
    m_safeToInjectContent = false;

    m_extensionController = nullptr;
    m_contentScriptWorld = nullptr;

    m_tabMap.clear();
    m_pageToTabCache.clear();
    m_extensionPageTabMap.clear();
    [m_tabDelegateToIdentifierMap removeAllObjects];

    m_windowMap.clear();
    m_windowOrderVector.clear();
    m_focusedWindowIdentifier = std::nullopt;

    m_actionWindowMap.clear();
    m_actionTabMap.clear();
    m_defaultAction = nullptr;
#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    m_sidebarWindowMap.clear();
    m_sidebarTabMap.clear();
    m_sidebarPageMap.clear();
    m_defaultSidebar = nullptr;
#endif
    m_popupPageActionMap.clear();

    m_ports.clear();
    m_pagePortMap.clear();
    m_portQueuedMessages.clear();
    m_nativePortMap.clear();

    m_alarmMap.clear();

    m_commands.clear();
    m_populatedCommands = false;

    m_menuItems.clear();
    m_mainMenuItems.clear();

#if ENABLE(INSPECTOR_EXTENSIONS)
    m_inspectorContextMap.clear();
#endif

    m_pendingPermissionRequests = 0;
    m_pendingRuntimeMessageReplyDispatchTimes.clear();

    return true;
}

std::expected<bool, RefPtr<API::Error>> WebExtensionContext::reload()
{
    if (!isLoaded()) {
        RELEASE_LOG_ERROR(Extensions, "Extension context not loaded");
        return makeUnexpected(createError(Error::NotLoaded));
    }

    Ref controller = *m_extensionController;
    auto unloadResult = controller->unload(*this);
    if (!unloadResult)
        return makeUnexpected(unloadResult.error());

    auto loadResult = controller->load(*this);
    if (!loadResult)
        return makeUnexpected(loadResult.error());

    return true;
}

NSDictionary *WebExtensionContext::currentState() const
{
    return [m_state copy];
}

NSMutableDictionary *WebExtensionContext::readStateFromPath(const String& stateFilePath)
{
    NSFileCoordinator *fileCoordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];

    __block NSMutableDictionary *savedState;

    NSError *coordinatorError;
    [fileCoordinator coordinateReadingItemAtURL:[[NSURL alloc] initFileURLWithPath:stateFilePath.createNSString().get()] options:NSFileCoordinatorReadingWithoutChanges error:&coordinatorError byAccessor:^(NSURL *fileURL) {
        savedState = [NSMutableDictionary dictionaryWithContentsOfURL:fileURL] ?: [NSMutableDictionary dictionary];
    }];

    if (coordinatorError)
        RELEASE_LOG_ERROR(Extensions, "Failed to coordinate reading extension state: %{public}@", privacyPreservingDescription(coordinatorError));

    return savedState;
}

bool WebExtensionContext::readLastBaseURLFromState(const String& filePath, URL& outLastBaseURL)
{
    auto *state = readStateFromPath(filePath);

    if (auto *baseURL = objectForKey<NSString>(state, lastSeenBaseURLStateKey))
        outLastBaseURL = URL { StringImpl::create(baseURL) };

    return outLastBaseURL.isValid();
}

bool WebExtensionContext::readDisplayNameFromState(const String& filePath, String& outDisplayName)
{
    auto *state = readStateFromPath(filePath);

    if (auto *displayName = objectForKey<NSString>(state, lastSeenDisplayNameStateKey))
        outDisplayName = displayName;

    return !outDisplayName.isEmpty();
}

NSDictionary *WebExtensionContext::readStateFromStorage()
{
    if (!storageIsPersistent()) {
        if (!m_state)
            m_state = [NSMutableDictionary dictionary];
        return m_state.get();
    }

    auto *savedState = readStateFromPath(stateFilePath());

    m_state = savedState;

    return [savedState copy];
}

void WebExtensionContext::writeStateToStorage() const
{
    if (!storageIsPersistent())
        return;

    NSFileCoordinator *fileCoordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];

    NSError *coordinatorError;
    [fileCoordinator coordinateWritingItemAtURL:[[NSURL alloc] initFileURLWithPath:stateFilePath().createNSString().get()] options:NSFileCoordinatorWritingForReplacing error:&coordinatorError byAccessor:^(NSURL *fileURL) {
        NSError *error;
        if (![currentState() writeToURL:fileURL error:&error])
            RELEASE_LOG_ERROR(Extensions, "Unable to save extension state: %{public}@", privacyPreservingDescription(error));
    }];

    if (coordinatorError)
        RELEASE_LOG_ERROR(Extensions, "Failed to coordinate writing extension state: %{public}@", privacyPreservingDescription(coordinatorError));
}

void WebExtensionContext::moveLocalStorageIfNeeded(const URL& previousBaseURL, CompletionHandler<void()>&& completionHandler)
{
    if (!previousBaseURL.isValid() || previousBaseURL == baseURL()) {
        completionHandler();
        return;
    }

    static NSSet<NSString *> *dataTypes = [NSSet setWithObjects:WKWebsiteDataTypeIndexedDBDatabases, WKWebsiteDataTypeLocalStorage, nil];
    [webViewConfiguration().websiteDataStore _renameOrigin:previousBaseURL.createNSURL().get() to:baseURL().createNSURL().get() forDataOfTypes:dataTypes completionHandler:makeBlockPtr(WTF::move(completionHandler)).get()];
}

static OptionSet<WebsiteDataType> allWebsiteDataTypes()
{
    return toWebsiteDataTypes([WKWebsiteDataStore _allWebsiteDataTypesIncludingPrivate]);
}

void WebExtensionContext::removeStaleExtensionWebsiteData()
{
    if (!storageIsPersistent())
        return;

    RefPtr controller = extensionController();
    if (!controller || !controller->markDidRemoveStaleExtensionWebsiteData())
        return;

    auto sentinelPath = FileSystem::pathByAppendingComponent(controller->configuration().storageDirectory(), "StaleExtensionOriginsCleared"_s);
    if (FileSystem::fileExists(sentinelPath))
        return;

    RetainPtr<WKWebsiteDataStore> dataStore = webViewConfiguration().websiteDataStore;
    RefPtr websiteDataStore = dataStore ? dataStore->_websiteDataStore.get() : nullptr;
    if (!websiteDataStore)
        return;

    auto dataTypes = allWebsiteDataTypes();
    websiteDataStore->fetchData(dataTypes, { WebsiteDataFetchOption::IncludeAllOrigins }, [protectedThis = Ref { *this }, dataTypes, websiteDataStore, sentinelPath](Vector<WebsiteDataRecord> records) {
        RefPtr controller = protectedThis->extensionController();
        if (!controller)
            return;

        auto activeExtensionURLs = controller->activeExtensionURLs();

        Vector<WebsiteDataRecord> staleRecords;
        for (auto& record : borrow(records)) {
            WebsiteDataRecord staleRecord;
            for (auto& origin : record.origins) {
                if (WebExtensionMatchPattern::isWebExtensionURL(origin.toURL()) && !activeExtensionURLs.contains(convertToASCIILowercase(origin.toURL().protocolHostAndPort())))
                    staleRecord.origins.add(origin);
            }
            if (!staleRecord.origins.isEmpty()) {
                staleRecord.types = record.types;
                staleRecords.append(WTF::move(staleRecord));
            }
        }

        if (staleRecords.isEmpty()) {
            FileSystem::overwriteEntireFile(sentinelPath, { });
            return;
        }

        websiteDataStore->removeData(dataTypes, staleRecords, [sentinelPath] {
            FileSystem::overwriteEntireFile(sentinelPath, { });
        });
    });
}

void WebExtensionContext::invalidateStorage()
{
    m_registeredContentScriptsStorage = nullptr;
    m_localStorageStore = nullptr;
    m_sessionStorageStore = nullptr;
    m_syncStorageStore = nullptr;
    m_storageAccessLevels.clear();
}

void WebExtensionContext::setInspectable(bool inspectable)
{
    m_inspectable = inspectable;

    m_backgroundWebView.get().inspectable = inspectable;

    for (auto entry : m_extensionPageTabMap) {
        Ref page = entry.key;
        page->cocoaView().get().inspectable = inspectable;
    }

    for (auto entry : m_popupPageActionMap) {
        Ref page = entry.key;
        page->cocoaView().get().inspectable = inspectable;
    }
}

static String permissionNotification(WebExtensionContext::PermissionNotification notification)
{
    switch (notification) {
    case WebExtensionContext::PermissionNotification::PermissionsWereGranted:
        return WKWebExtensionContextPermissionsWereGrantedNotification;
    case WebExtensionContext::PermissionNotification::PermissionsWereDenied:
        return WKWebExtensionContextPermissionsWereDeniedNotification;
    case WebExtensionContext::PermissionNotification::GrantedPermissionsWereRemoved:
        return WKWebExtensionContextGrantedPermissionsWereRemovedNotification;
    case WebExtensionContext::PermissionNotification::DeniedPermissionsWereRemoved:
        return WKWebExtensionContextDeniedPermissionsWereRemovedNotification;
    case WebExtensionContext::PermissionNotification::PermissionMatchPatternsWereGranted:
        return WKWebExtensionContextPermissionMatchPatternsWereGrantedNotification;
    case WebExtensionContext::PermissionNotification::PermissionMatchPatternsWereDenied:
        return WKWebExtensionContextPermissionMatchPatternsWereDeniedNotification;
    case WebExtensionContext::PermissionNotification::GrantedPermissionMatchPatternsWereRemoved:
        return WKWebExtensionContextGrantedPermissionMatchPatternsWereRemovedNotification;
    case WebExtensionContext::PermissionNotification::DeniedPermissionMatchPatternsWereRemoved:
        return WKWebExtensionContextDeniedPermissionMatchPatternsWereRemovedNotification;
    case WebExtensionContext::PermissionNotification::None:
        return nullString();
    }
}

void WebExtensionContext::permissionsDidChange(PermissionNotification notification, const PermissionsSet& permissions)
{
    if (permissions.isEmpty())
        return;

    if (isLoaded()) {
        RefPtr extensionController = this->extensionController();
        if (!extensionController)
            return;

        extensionController->sendToAllProcesses(Messages::WebExtensionContextProxy::UpdateGrantedPermissions(m_grantedPermissions), identifier());

        if (permissions.contains(WebExtensionPermission::webRequest()) || permissions.contains(WebExtensionPermission::webNavigation()))
            extensionController->updateEventListenerState();

        if (permissions.contains(WebExtensionPermission::clipboardWrite())) {
            bool granted = hasPermission(WebExtensionPermission::clipboardWrite());

            enumerateExtensionPages([&](auto& page, bool&) {
                protect(page.preferences())->setJavaScriptCanAccessClipboard(granted);
            });
        }

        if (permissions.contains(WebExtensionPermission::declarativeNetRequest()) || permissions.contains(WebExtensionPermission::declarativeNetRequestWithHostAccess())) {
            // A grant that arrives before it is safe to inject content is covered by the load in load().
            if (!hasDeclarativeNetRequestPermission())
                removeDeclarativeNetRequestRules();
            else if (notification == PermissionNotification::PermissionsWereGranted && safeToInjectContent())
                loadDeclarativeNetRequestRules([](bool) { });
        }

        if (notification == PermissionNotification::PermissionsWereGranted)
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnAdded, permissions, { });
        else if (notification == PermissionNotification::GrantedPermissionsWereRemoved)
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnRemoved, permissions, { });
    }

    auto notificationName = permissionNotification(notification).createNSString();
    dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }, notificationName, permissions] {
        [NSNotificationCenter.defaultCenter postNotificationName:notificationName.get() object:wrapper() userInfo:@{ WKWebExtensionContextNotificationUserInfoKeyPermissions: toAPI(permissions) }];
    }).get());
}

void WebExtensionContext::temporaryPermissionMatchPatternsDidChange(PermissionNotification notification, const MatchPatternSet& matchPatterns, WebExtensionTab& tab)
{
    if (matchPatterns.isEmpty())
        return;

    clearCachedPermissionStates();

    if (isLoaded()) {
        // From within it's trusted contexts, an extension with activeTab can make requests to an origin that the grant covers.
        updateCORSDisablingPatternsOnAllExtensionPages();

        if (notification == PermissionNotification::PermissionMatchPatternsWereGranted)
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnAdded, { }, matchPatterns);
        else if (notification == PermissionNotification::GrantedPermissionMatchPatternsWereRemoved)
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnRemoved, { }, matchPatterns);
    }

    postPermissionMatchPatternsNotification(notification, matchPatterns, &tab);
}

void WebExtensionContext::postPermissionMatchPatternsNotification(PermissionNotification notification, const MatchPatternSet& matchPatterns, WebExtensionTab* tab)
{
    auto notificationName = permissionNotification(notification).createNSString();
    RetainPtr<WKWebExtensionTab> tabDelegate;
    if (tab)
        tabDelegate = tab->delegate();

    dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }, notificationName, matchPatterns, tabDelegate] {
        RetainPtr userInfo = adoptNS([[NSMutableDictionary alloc] initWithObjectsAndKeys:toAPI(matchPatterns), WKWebExtensionContextNotificationUserInfoKeyMatchPatterns, nil]);
        if (tabDelegate)
            [userInfo setObject:tabDelegate.get() forKey:_WKWebExtensionContextNotificationUserInfoKeyTab];

        [NSNotificationCenter.defaultCenter postNotificationName:notificationName.get() object:wrapper() userInfo:userInfo.get()];
    }).get());
}

void WebExtensionContext::permissionsDidChange(PermissionNotification notification, const MatchPatternSet& matchPatterns)
{
    if (matchPatterns.isEmpty())
        return;

    clearCachedPermissionStates();

    if (isLoaded()) {
        updateCORSDisablingPatternsOnAllExtensionPages();

        if (notification == PermissionNotification::PermissionMatchPatternsWereGranted) {
            addInjectedContent(injectedContents(), matchPatterns);
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnAdded, { }, matchPatterns);
        } else if (notification == PermissionNotification::GrantedPermissionMatchPatternsWereRemoved) {
            removeInjectedContent(matchPatterns);
            firePermissionsEventListenerIfNecessary(WebExtensionEventListenerType::PermissionsOnRemoved, { }, matchPatterns);
        } else
            updateInjectedContent();

        // Fire the tab updated event for any tabs that match the changed patterns, now that the extension has / does not have permission to see the URL and title.
        constexpr auto changedProperties = OptionSet { WebExtensionTab::ChangedProperties::URL, WebExtensionTab::ChangedProperties::Title };
        for (Ref tab : openTabs()) {
            for (Ref matchPattern : matchPatterns) {
                if (matchPattern->matchesURL(tab->url()))
                    didChangeTabProperties(tab, changedProperties);
            }
        }
    }

    postPermissionMatchPatternsNotification(notification, matchPatterns);
}

void WebExtensionContext::requestPermissionMatchPatterns(const MatchPatternSet& requestedMatchPatterns, RefPtr<WebExtensionTab> tab, CompletionHandler<void(MatchPatternSet&&, MatchPatternSet&&, WallTime expirationDate)>&& completionHandler, GrantOnCompletion grantOnCompletion, OptionSet<PermissionStateOptions> options)
{
    MatchPatternSet neededMatchPatterns;
    for (Ref pattern : requestedMatchPatterns) {
        if (needsPermission(pattern, tab.get(), options))
            neededMatchPatterns.addVoid(pattern);
    }

    if (!isLoaded() || neededMatchPatterns.isEmpty()) {
        if (completionHandler)
            completionHandler(WTF::move(neededMatchPatterns), { }, WallTime::infinity());
        return;
    }

    RefPtr extensionController = this->extensionController();
    if (!extensionController) {
        if (completionHandler)
            completionHandler(WTF::move(neededMatchPatterns), { }, WallTime::infinity());
        return;
    }

    auto delegate = extensionController->delegate();
    if (![delegate respondsToSelector:@selector(webExtensionController:promptForPermissionMatchPatterns:inTab:forExtensionContext:completionHandler:)]) {
        if (completionHandler)
            completionHandler(WTF::move(neededMatchPatterns), { }, WallTime::infinity());
        return;
    }

    auto internalCompletionHandler = [this, protectedThis = Ref { *this }, neededMatchPatterns, grantOnCompletion, completionHandler = WTF::move(completionHandler)](NSSet *allowedMatchPatterns, NSDate *expirationDate) mutable {
        --m_pendingPermissionRequests;

        THROW_UNLESS([allowedMatchPatterns isKindOfClass:NSSet.class], @"Object returned by webExtensionController:promptForPermissionMatchPatterns:inTab:forExtensionContext:completionHandler: is not a set");
        THROW_UNLESS(!expirationDate || [expirationDate isKindOfClass:NSDate.class], @"Object returned by webExtensionController:promptForPermissionMatchPatterns:inTab:forExtensionContext:completionHandler: is not a date");

        for (WKWebExtensionMatchPattern *pattern in allowedMatchPatterns) {
            THROW_UNLESS([pattern isKindOfClass:WKWebExtensionMatchPattern.class], @"Object returned in set by webExtensionController:promptForPermissionMatchPatterns:inTab:forExtensionContext:completionHandler: is not a WKWebExtensionMatchPattern");
            THROW_UNLESS(neededMatchPatterns.contains(pattern._webExtensionMatchPattern), @"Set returned by webExtensionController:promptForPermissionMatchPatterns:inTab:forExtensionContext:completionHandler: doesn't contain the requested match patterns");
        }

        auto matchPatterns = toPatterns(allowedMatchPatterns);
        auto expirationTime = toImpl(expirationDate ?: NSDate.distantFuture);

        if (grantOnCompletion == GrantOnCompletion::Yes && !matchPatterns.isEmpty())
            grantPermissionMatchPatterns(MatchPatternSet(matchPatterns), expirationTime);

        if (completionHandler)
            completionHandler(WTF::move(neededMatchPatterns), WTF::move(matchPatterns), expirationTime);
    };

    ++m_pendingPermissionRequests;

    Ref callbackAggregator = EagerCallbackAggregator<void(RetainPtr<NSSet>, RetainPtr<NSDate>)>::create(WTF::move(internalCompletionHandler), nil, nil);

    // Timeout the request after a delay, denying all the requested match patterns.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, permissionRequestTimeout.nanosecondsAs<int64_t>()), mainDispatchQueueSingleton(), makeBlockPtr([callbackAggregator] {
        callbackAggregator.get()(NSSet.set, nil);
    }).get());

    [delegate webExtensionController:extensionController->wrapper() promptForPermissionMatchPatterns:toAPI(neededMatchPatterns) inTab:tab ? tab->delegate() : nil forExtensionContext:wrapper() completionHandler:makeBlockPtr([callbackAggregator](NSSet *allowedMatchPatterns, NSDate *expirationDate) {
        callbackAggregator.get()(allowedMatchPatterns, expirationDate);
    }).get()];
}

void WebExtensionContext::requestPermissionToAccessURLs(const URLVector& requestedURLs, RefPtr<WebExtensionTab> tab, CompletionHandler<void(URLSet&&, URLSet&&, WallTime expirationDate)>&& completionHandler, GrantOnCompletion grantOnCompletion, OptionSet<PermissionStateOptions> options)
{
    URLSet neededURLs;
    for (auto& url : borrow(requestedURLs)) {
        // Only HTTP family URLs are really valid to request. This avoids requesting for
        // things like new tab pages, special tabs, other extensions, about:blank, etc.
        if (url.protocolIsInHTTPFamily() && needsPermission(url, tab.get(), options))
            neededURLs.addVoid(url);
    }

    if (!isLoaded() || neededURLs.isEmpty()) {
        if (completionHandler)
            completionHandler(WTF::move(neededURLs), { }, WallTime::infinity());
        return;
    }

    RefPtr extensionController = this->extensionController();
    if (!extensionController) {
        if (completionHandler)
            completionHandler(WTF::move(neededURLs), { }, WallTime::infinity());
        return;
    }

    auto delegate = extensionController->delegate();
    if (![delegate respondsToSelector:@selector(webExtensionController:promptForPermissionToAccessURLs:inTab:forExtensionContext:completionHandler:)]) {
        if (completionHandler)
            completionHandler(WTF::move(neededURLs), { }, WallTime::infinity());
        return;
    }

    auto internalCompletionHandler = [this, protectedThis = Ref { *this }, neededURLs, grantOnCompletion, completionHandler = WTF::move(completionHandler)](NSSet *allowedURLs, NSDate *expirationDate) mutable {
        --m_pendingPermissionRequests;

        THROW_UNLESS([allowedURLs isKindOfClass:NSSet.class], @"Object returned by webExtensionController:promptForPermissionToAccessURLs:inTab:forExtensionContext:completionHandler: is not a set");
        THROW_UNLESS(!expirationDate || [expirationDate isKindOfClass:NSDate.class], @"Object returned by webExtensionController:promptForPermissionToAccessURLs:inTab:forExtensionContext:completionHandler: is not a date");

        for (NSURL *url in allowedURLs) {
            THROW_UNLESS([url isKindOfClass:NSURL.class], @"Object returned in set by webExtensionController:promptForPermissionToAccessURLs:inTab:forExtensionContext:completionHandler: is not a URL");
            THROW_UNLESS(neededURLs.contains(url), @"Result returned by webExtensionController:promptForPermissionToAccessURLs:inTab:forExtensionContext:completionHandler: doesn't contain the requested URLs");
        }

        auto expirationTime = toImpl(expirationDate ?: NSDate.distantFuture);

        URLSet urls;
        MatchPatternSet matchPatterns;

        urls.reserveInitialCapacity(allowedURLs.count);
        matchPatterns.reserveInitialCapacity(allowedURLs.count);

        for (NSURL *url in allowedURLs) {
            RefPtr matchPattern = WebExtensionMatchPattern::getOrCreate(url);
            if (!matchPattern)
                continue;

            urls.addVoid(url);
            matchPatterns.addVoid(matchPattern.releaseNonNull());
        }

        if (grantOnCompletion == GrantOnCompletion::Yes && !matchPatterns.isEmpty())
            grantPermissionMatchPatterns(WTF::move(matchPatterns), expirationTime);

        if (completionHandler)
            completionHandler(WTF::move(neededURLs), WTF::move(urls), expirationTime);
    };

    ++m_pendingPermissionRequests;

    Ref callbackAggregator = EagerCallbackAggregator<void(RetainPtr<NSSet>, RetainPtr<NSDate>)>::create(WTF::move(internalCompletionHandler), nil, nil);

    // Timeout the request after a delay, denying all the requested URLs.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, permissionRequestTimeout.nanosecondsAs<int64_t>()), mainDispatchQueueSingleton(), makeBlockPtr([callbackAggregator] {
        callbackAggregator.get()(NSSet.set, nil);
    }).get());

    [delegate webExtensionController:extensionController->wrapper() promptForPermissionToAccessURLs:toAPI(neededURLs) inTab:tab ? tab->delegate() : nil forExtensionContext:wrapper() completionHandler:makeBlockPtr([callbackAggregator](NSSet *allowedURLs, NSDate *expirationDate) {
        callbackAggregator.get()(allowedURLs, expirationDate);
    }).get()];
}

void WebExtensionContext::requestPermissions(const PermissionsSet& requestedPermissions, RefPtr<WebExtensionTab> tab, CompletionHandler<void(PermissionsSet&&, PermissionsSet&&, WallTime expirationDate)>&& completionHandler, GrantOnCompletion grantOnCompletion, OptionSet<PermissionStateOptions> options)
{
    PermissionsSet neededPermissions;
    for (auto& permission : requestedPermissions) {
        if (needsPermission(permission, tab.get(), options))
            neededPermissions.addVoid(permission);
    }

    if (!isLoaded() || neededPermissions.isEmpty()) {
        completionHandler(WTF::move(neededPermissions), { }, WallTime::infinity());
        return;
    }

    RefPtr extensionController = this->extensionController();
    if (!extensionController) {
        completionHandler(WTF::move(neededPermissions), { }, WallTime::infinity());
        return;
    }

    auto delegate = extensionController->delegate();
    if (![delegate respondsToSelector:@selector(webExtensionController:promptForPermissions:inTab:forExtensionContext:completionHandler:)]) {
        completionHandler(WTF::move(neededPermissions), { }, WallTime::infinity());
        return;
    }

    auto internalCompletionHandler = [this, protectedThis = Ref { *this }, neededPermissions, grantOnCompletion, completionHandler = WTF::move(completionHandler)](NSSet *allowedPermissions, NSDate *expirationDate) mutable {
        --m_pendingPermissionRequests;

        THROW_UNLESS([allowedPermissions isKindOfClass:NSSet.class], @"Object returned by webExtensionController:promptForPermissions:inTab:forExtensionContext:completionHandler: is not a set");
        THROW_UNLESS(!expirationDate || [expirationDate isKindOfClass:NSDate.class], @"Object returned by webExtensionController:promptForPermissions:inTab:forExtensionContext:completionHandler: is not a date");

        for (WKWebExtensionPermission permission in allowedPermissions) {
            THROW_UNLESS([permission isKindOfClass:NSString.class], @"Object returned in set by webExtensionController:promptForPermissions:inTab:forExtensionContext:completionHandler: is not a WKWebExtensionPermission");
            THROW_UNLESS(neededPermissions.contains(permission), @"Result returned by webExtensionController:promptForPermissions:inTab:forExtensionContext:completionHandler: doesn't contain the requested permissions");
        }

        auto permissions = toImpl(allowedPermissions);
        auto expirationTime = toImpl(expirationDate ?: NSDate.distantFuture);

        if (grantOnCompletion == GrantOnCompletion::Yes && !permissions.isEmpty())
            grantPermissions(PermissionsSet(permissions), expirationTime);

        if (completionHandler)
            completionHandler(WTF::move(neededPermissions), WTF::move(permissions), expirationTime);
    };

    ++m_pendingPermissionRequests;

    Ref callbackAggregator = EagerCallbackAggregator<void(RetainPtr<NSSet>, RetainPtr<NSDate>)>::create(WTF::move(internalCompletionHandler), nil, nil);

    // Timeout the request after a delay, denying all the requested permissions.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, permissionRequestTimeout.nanosecondsAs<int64_t>()), mainDispatchQueueSingleton(), makeBlockPtr([callbackAggregator] {
        callbackAggregator.get()(NSSet.set, nil);
    }).get());

    [delegate webExtensionController:extensionController->wrapper() promptForPermissions:toAPI(neededPermissions) inTab:tab ? tab->delegate() : nil forExtensionContext:wrapper() completionHandler:makeBlockPtr([callbackAggregator](NSSet *allowedPermissions, NSDate *expirationDate) {
        callbackAggregator.get()(allowedPermissions, expirationDate);
    }).get()];
}

void WebExtensionContext::removePage(WebPageProxy& page)
{
    m_pageToTabCache.remove(page.identifier());
    disconnectPortsForPage(page);
}

Ref<WebExtensionWindow> WebExtensionContext::getOrCreateWindow(WKWebExtensionWindow *delegate) const
{
    ASSERT(delegate);

    for (auto& window : m_windowMap.values()) {
        if (window->delegate() == delegate)
            return window;
    }

    Ref window = adoptRef(*new WebExtensionWindow(*this, delegate));
    m_windowMap.set(window->identifier(), window);

    RELEASE_LOG_DEBUG(Extensions, "Window %{public}llu was created", window->identifier().toUInt64());

    return window;
}

RefPtr<WebExtensionWindow> WebExtensionContext::getWindow(WebExtensionWindowIdentifier identifier, std::optional<WebPageProxyIdentifier> webPageProxyIdentifier, IgnoreExtensionAccess ignoreExtensionAccess) const
{
    if (!isValid(identifier)) [[unlikely]]
        return nullptr;

    RefPtr<WebExtensionWindow> result;

    if (isCurrent(identifier)) {
        if (webPageProxyIdentifier) {
            if (auto tab = getCurrentTab(webPageProxyIdentifier.value(), IncludeExtensionViews::Yes, ignoreExtensionAccess))
                result = tab->window();
        }

        if (!result)
            result = frontmostWindow(ignoreExtensionAccess);
    } else
        result = borrow(m_windowMap)->get(identifier);

    if (!result) [[unlikely]] {
        if (isCurrent(identifier)) {
            if (webPageProxyIdentifier)
                RELEASE_LOG_ERROR(Extensions, "Current window for page %{public}llu was not found", webPageProxyIdentifier.value().toUInt64());
            else
                RELEASE_LOG_ERROR(Extensions, "Current window not found (no frontmost window)");
        } else
            RELEASE_LOG_ERROR(Extensions, "Window %{public}llu was not found", identifier.toUInt64());

        return nullptr;
    }

    if (!result->isValid()) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Window %{public}llu has nil delegate; reference not removed via didCloseWindow: before release", result->identifier().toUInt64());
        forgetWindow(result->identifier());
        return nullptr;
    }

    if (ignoreExtensionAccess == IgnoreExtensionAccess::No && !result->extensionHasAccess())
        return nullptr;

    return result;
}

void WebExtensionContext::forgetWindow(WebExtensionWindowIdentifier identifier) const
{
    if (m_focusedWindowIdentifier == identifier)
        m_focusedWindowIdentifier = std::nullopt;

    m_windowOrderVector.removeAll(identifier);
    m_windowMap.remove(identifier);
}

Ref<WebExtensionTab> WebExtensionContext::getOrCreateTab(WKWebExtensionTab *delegate) const
{
    ASSERT(delegate);

    if (NSNumber *tabIdentifier = [m_tabDelegateToIdentifierMap objectForKey:delegate]) {
        // Pass IgnoreExtensionAccess::Yes here to always get the tab. Otherwise getTab() can return null if it is as private
        // tab and the extension does not have private access. This prevents us from falling through and making a new tab
        // object that wraps the same delegate but have a different identifier.
        if (RefPtr tab = getTab(WebExtensionTabIdentifier(tabIdentifier.unsignedLongLongValue), IgnoreExtensionAccess::Yes)) {
            Ref result = tab.releaseNonNull();
            reportWebViewConfigurationErrorIfNeeded(result);
            return result;
        }
    }

    Ref tab = adoptRef(*new WebExtensionTab(*this, delegate));
    reportWebViewConfigurationErrorIfNeeded(tab);

    auto tabIdentifier = tab->identifier();
    m_tabMap.set(tabIdentifier, tab);
    [m_tabDelegateToIdentifierMap setObject:@(tabIdentifier.toUInt64()) forKey:delegate];

    RELEASE_LOG_DEBUG(Extensions, "Tab %{public}llu was created", tab->identifier().toUInt64());

    return tab;
}

RefPtr<WebExtensionTab> WebExtensionContext::getTab(WebExtensionTabIdentifier identifier, IgnoreExtensionAccess ignoreExtensionAccess) const
{
    if (!isValid(identifier)) [[unlikely]]
        return nullptr;

    RefPtr result = m_tabMap.get(identifier);
    if (!result) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Tab %{public}llu was not found", identifier.toUInt64());
        return nullptr;
    }

    if (!result->isValid()) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Tab %{public}llu has nil delegate; reference not removed via didCloseTab: before release", identifier.toUInt64());
        forgetTab(identifier);
        return nullptr;
    }

    if (ignoreExtensionAccess == IgnoreExtensionAccess::No && !result->extensionHasAccess())
        return nullptr;

    return result;
}

RefPtr<WebExtensionTab> WebExtensionContext::getTab(WebPageProxyIdentifier webPageProxyIdentifier, std::optional<WebExtensionTabIdentifier> identifier, IncludeExtensionViews includeExtensionViews, IgnoreExtensionAccess ignoreExtensionAccess) const
{
    if (identifier)
        return getTab(identifier.value(), ignoreExtensionAccess);

    return getCurrentTab(webPageProxyIdentifier, includeExtensionViews, ignoreExtensionAccess);
}

std::optional<WebExtensionWindowIdentifier> WebExtensionContext::windowIdentifierForPage(WebPageProxyIdentifier webPageProxyIdentifier) const
{
    // A page in a tab uses the window of that tab, and has no window when the tab has none.
    if (RefPtr tab = getTab(webPageProxyIdentifier)) {
        RefPtr window = tab->window();
        return window ? std::optional(window->identifier()) : std::nullopt;
    }

    // Action popups are bound to the window of their tab, or of the action when it has no tab.
    for (auto entry : m_popupPageActionMap) {
        if (entry.key.identifier() != webPageProxyIdentifier)
            continue;

        Ref action = entry.value;
        RefPtr tab = action->tab();
        RefPtr window = tab ? tab->window() : action->window();
        return window ? std::optional(window->identifier()) : std::nullopt;
    }

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    // Sidebars are bound to the window of their tab, or of the sidebar when it has no tab.
    for (auto entry : m_sidebarPageMap) {
        if (entry.key.identifier() != webPageProxyIdentifier)
            continue;

        RefPtr sidebar = entry.value.get();
        if (!sidebar)
            continue;

        if (auto tab = sidebar->tab()) {
            RefPtr window = tab.value()->window();
            return window ? std::optional(window->identifier()) : std::nullopt;
        }

        if (auto window = sidebar->window())
            return window.value()->identifier();

        return std::nullopt;
    }
#endif // ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)

    return std::nullopt;
}

RefPtr<WebExtensionTab> WebExtensionContext::getCurrentTab(WebPageProxyIdentifier webPageProxyIdentifier, IncludeExtensionViews includeExtensionViews, IgnoreExtensionAccess ignoreExtensionAccess) const
{
    RefPtr<WebExtensionTab> result;

    if (isBackgroundPage(webPageProxyIdentifier)) {
        if (includeExtensionViews == IncludeExtensionViews::No)
            return nullptr;

        if (RefPtr window = frontmostWindow())
            result = window->activeTab();

        goto finish;
    }

    // Search actions, extension tabs, and sidebars for the page.
    if (RefPtr page = WebProcessProxy::webPage(webPageProxyIdentifier)) {
        if (RefPtr value = m_popupPageActionMap.get(*page)) {
            if (includeExtensionViews == IncludeExtensionViews::No)
                return nullptr;

            RefPtr tab = value->tab();
            RefPtr window = tab ? tab->window() : value->window();
            if (!tab && window)
                tab = window->activeTab();

            result = tab;
            goto finish;
        }

        // Search extension tabs for the page.
        if (auto tabIdentifier = m_extensionPageTabMap.getOptional(*page)) {
            result = borrow(m_tabMap)->get(*tabIdentifier);
            goto finish;
        }

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
        // Search sidebars for the page. A sidebar's web view may be shared by several tabs in a window, so the
        // page maps to the sidebar's own tab when it has one, and otherwise to the active tab of its window.
        if (RefPtr sidebar = m_sidebarPageMap.get(*page)) {
            if (includeExtensionViews == IncludeExtensionViews::No)
                return nullptr;

            RefPtr tab = sidebar->tab()
                .transform([](auto const& tab) { return RefPtr { tab.ptr() }; })
                .value_or(nullptr);

            if (tab) {
                result = tab;
                goto finish;
            }

            RefPtr currentActiveTab = sidebar->window()
                .transform([](auto const& window) { return window->activeTab(); })
                .value_or(nullptr);

            result = currentActiveTab;
            goto finish;
        }
#endif // ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    }

    if (RefPtr cachedTab = m_pageToTabCache.get(webPageProxyIdentifier)) {
        if (cachedTab->isOpen() && m_tabMap.get(cachedTab->identifier()) == cachedTab) {
            if (ignoreExtensionAccess == IgnoreExtensionAccess::Yes || cachedTab->extensionHasAccess()) {
                if (WKWebView *webView = cachedTab->webView(); webView && webView._page->identifier() == webPageProxyIdentifier) {
                    result = cachedTab;
                    goto finish;
                }
            }
        }
        m_pageToTabCache.remove(webPageProxyIdentifier);
    }

    // Search open tabs for the page.
    for (Ref tab : openTabs(ignoreExtensionAccess)) {
        if (WKWebView *webView = tab->webView()) {
            if (webView._page->identifier() != webPageProxyIdentifier)
                continue;

            m_pageToTabCache.set(webPageProxyIdentifier, tab.get());
            result = tab.ptr();
            goto finish;
        }
    }

#if ENABLE(INSPECTOR_EXTENSIONS)
    // Search open inspector background pages.
    for (auto entry : m_inspectorContextMap) {
        auto *webView = entry.value.backgroundWebView.get();
        if (webView._page->identifier() == webPageProxyIdentifier) {
            if (includeExtensionViews == IncludeExtensionViews::No)
                return nullptr;

            result = borrow(m_tabMap)->get(entry.value.tabIdentifier.value());
            goto finish;
        }
    }

    // Search open inspectors.
    for (auto [inspector, tab] : openInspectors()) {
        if (inspector->inspectorPage()->identifier() == webPageProxyIdentifier) {
            if (includeExtensionViews == IncludeExtensionViews::No)
                return nullptr;

            result = tab;
            goto finish;
        }
    }
#endif // ENABLE(INSPECTOR_EXTENSIONS)

finish:
    if (!result) [[unlikely]] {
        RELEASE_LOG_DEBUG(Extensions, "Tab for page %{public}llu was not found", webPageProxyIdentifier.toUInt64());
        return nullptr;
    }

    if (!result->isValid()) [[unlikely]] {
        RELEASE_LOG_ERROR(Extensions, "Tab %{public}llu has nil delegate; reference not removed via didCloseTab: before release", result->identifier().toUInt64());
        forgetTab(result->identifier());
        return nullptr;
    }

    if (ignoreExtensionAccess == IgnoreExtensionAccess::No && !result->extensionHasAccess())
        return nullptr;

    return result;
}

// Retrieves the specified tab, or the specified window's active tab, or the frontmost window's active tab if neither was specified.
std::expected<Ref<WebExtensionTab>, WebExtensionError> WebExtensionContext::getTabFromIdentifiers(std::optional<WebExtensionWindowIdentifier> windowIdentifier, std::optional<WebExtensionTabIdentifier> tabIdentifier) const
{
    if (tabIdentifier) {
        RefPtr tab = getTab(*tabIdentifier);
        if (!tab)
            return makeUnexpected(@"the tab was not found");
        return tab.releaseNonNull();
    }

    RefPtr<WebExtensionWindow> window;
    if (windowIdentifier) {
        window = getWindow(*windowIdentifier);
        if (!window)
            return makeUnexpected(@"the window was not found");
    } else
        window = frontmostWindow();

    if (!window)
        return makeUnexpected(@"no windows are open");

    RefPtr tab = window->activeTab();
    if (!tab)
        return makeUnexpected(@"an unknown error occurred");

    return tab.releaseNonNull();
}

void WebExtensionContext::forgetTab(WebExtensionTabIdentifier identifier) const
{
    RefPtr tab = m_tabMap.take(identifier);
    if (!tab)
        return;

    [m_tabDelegateToIdentifierMap removeObjectForKey:tab->delegate()];
}

bool WebExtensionContext::canOpenNewWindow() const
{
    ASSERT(isLoaded());

    RefPtr extensionController = this->extensionController();
    if (!extensionController)
        return false;

    return [extensionController->delegate() respondsToSelector:@selector(webExtensionController:openNewWindowUsingConfiguration:forExtensionContext:completionHandler:)];
}

void WebExtensionContext::openNewWindow(const WebExtensionWindowParameters& parameters, CompletionHandler<void(RefPtr<WebExtensionWindow>)>&& completionHandler)
{
    ASSERT(isLoaded());

    windowsCreate(parameters, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](std::expected<std::optional<WebExtensionWindowParameters>, WebExtensionError>&& result) mutable {
        if (!result || !result.value()) {
            completionHandler(nullptr);
            return;
        }

        completionHandler(getWindow(result.value()->identifier.value()));
    });
}

void WebExtensionContext::openNewTab(const WebExtensionTabParameters& parameters, CompletionHandler<void(RefPtr<WebExtensionTab>)>&& completionHandler)
{
    tabsCreate(std::nullopt, parameters, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](std::expected<std::optional<WebExtensionTabParameters>, WebExtensionError>&& result) mutable {
        if (!result || !result.value()) {
            completionHandler(nullptr);
            return;
        }

        completionHandler(getTab(result.value()->identifier.value()));
    });
}

void WebExtensionContext::populateWindowsAndTabs()
{
    ASSERT(isLoaded());

    RefPtr extensionController = this->extensionController();
    if (!extensionController)
        return;

    auto delegate = extensionController->delegate();

    if ([delegate respondsToSelector:@selector(webExtensionController:openWindowsForExtensionContext:)]) {
        auto *openWindows = [delegate webExtensionController:extensionController->wrapper() openWindowsForExtensionContext:wrapper()];
        THROW_UNLESS([openWindows isKindOfClass:NSArray.class], @"Object returned by webExtensionController:openWindowsForExtensionContext: is not an array");

        for (id windowDelegate in openWindows)
            didOpenWindow(getOrCreateWindow(checked_objc_cast<WKWebExtensionWindow>(windowDelegate)), UpdateWindowOrder::No, SuppressEvents::Yes);
    }

    if ([delegate respondsToSelector:@selector(webExtensionController:focusedWindowForExtensionContext:)]) {
        id focusedWindow = [delegate webExtensionController:extensionController->wrapper() focusedWindowForExtensionContext:wrapper()];
        didFocusWindow(focusedWindow ? getOrCreateWindow(checked_objc_cast<WKWebExtensionWindow>(focusedWindow)).ptr() : nullptr, SuppressEvents::Yes);
    }
}

bool WebExtensionContext::isValidWindow(const WebExtensionWindow& window)
{
    return window.isValid() && window.extensionContext() == this && m_windowMap.get(window.identifier()) == &window;
}

bool WebExtensionContext::isValidTab(const WebExtensionTab& tab)
{
    return tab.isValid() && tab.extensionContext() == this && m_tabMap.get(tab.identifier()) == &tab;
}

WebExtensionContext::WindowVector WebExtensionContext::openWindows(IgnoreExtensionAccess ignoreExtensionAccess) const
{
    return WTF::compactMap(m_windowOrderVector, [&](auto& identifier) -> std::optional<Ref<WebExtensionWindow>> {
        RefPtr window = m_windowMap.get(identifier);
        ASSERT(window && window->isOpen());

        if (ignoreExtensionAccess == IgnoreExtensionAccess::No && !window->extensionHasAccess())
            return std::nullopt;
        return *window;
    });
}

WebExtensionContext::TabVector WebExtensionContext::openTabs(IgnoreExtensionAccess ignoreExtensionAccess) const
{
    return WTF::compactMap(m_tabMap, [&](auto& entry) -> std::optional<Ref<WebExtensionTab>> {
        Ref tab = entry.value;
        if (!tab->isOpen())
            return std::nullopt;
        if (ignoreExtensionAccess == IgnoreExtensionAccess::No && !tab->extensionHasAccess())
            return std::nullopt;
        return tab;
    });
}

RefPtr<WebExtensionWindow> WebExtensionContext::focusedWindow(IgnoreExtensionAccess ignoreExtensionAccess) const
{
    if (m_focusedWindowIdentifier)
        return getWindow(m_focusedWindowIdentifier.value(), std::nullopt, ignoreExtensionAccess);
    return nullptr;
}

RefPtr<WebExtensionWindow> WebExtensionContext::frontmostWindow(IgnoreExtensionAccess ignoreExtensionAccess) const
{
    // Return the first non-null window, skipping private windows if access is denied.
    for (size_t i = 0; i < m_windowOrderVector.size(); ++i) {
        auto windowIdentifier = m_windowOrderVector[i];
        if (RefPtr window = getWindow(windowIdentifier, std::nullopt, ignoreExtensionAccess))
            return window;
    }

    return nullptr;
}

void WebExtensionContext::didOpenWindow(WebExtensionWindow& window, UpdateWindowOrder updateWindowOrder, SuppressEvents suppressEvents)
{
    ASSERT(isValidWindow(window));

    // The window might already be open, don't log an error.
    if (window.isOpen())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Opened window %{public}llu", window.identifier().toUInt64());

    window.didOpen();

    ASSERT(!m_windowOrderVector.contains(window.identifier()));

    if (updateWindowOrder == UpdateWindowOrder::Yes) {
        m_focusedWindowIdentifier = window.identifier();
        m_windowOrderVector.insert(0, window.identifier());
    } else {
        if (m_windowOrderVector.isEmpty())
            m_focusedWindowIdentifier = window.identifier();
        m_windowOrderVector.append(window.identifier());
    }

    for (Ref tab : window.tabs())
        didOpenTab(tab, suppressEvents);

    if (!isLoaded() || !window.extensionHasAccess() || suppressEvents == SuppressEvents::Yes || !hasEventListeners({ WebExtensionEventListenerType::WindowsOnCreated }))
        return;

    fireWindowsEventIfNeeded(WebExtensionEventListenerType::WindowsOnCreated, window.parameters());
}

void WebExtensionContext::didCloseWindow(WebExtensionWindow& window)
{
    ASSERT(isValidWindow(window));

    // The window might already be closed, don't log an error.
    if (!window.isOpen())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Closed window %{public}llu", window.identifier().toUInt64());

    Ref protectedWindow { window };

    window.didClose();
    forgetWindow(window.identifier());

    for (Ref tab : window.tabs())
        didCloseTab(tab, WindowIsClosing::Yes);

    if (!isLoaded() || !window.extensionHasAccess() || !hasEventListeners({ WebExtensionEventListenerType::WindowsOnRemoved }))
        return;

    fireWindowsEventIfNeeded(WebExtensionEventListenerType::WindowsOnRemoved, window.minimalParameters());
}

void WebExtensionContext::didFocusWindow(const WebExtensionWindow* window, SuppressEvents suppressEvents)
{
    ASSERT(!window || isValidWindow(*window));

    if (window && !window->isOpen())
        return;

    if (window)
        RELEASE_LOG_DEBUG(Extensions, "Focused window %{public}llu", window->identifier().toUInt64());
    else
        RELEASE_LOG_DEBUG(Extensions, "No window focused");

    m_focusedWindowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

    if (window) {
        ASSERT(m_windowOrderVector.contains(window->identifier()));
        m_windowOrderVector.removeAll(window->identifier());
        m_windowOrderVector.insert(0, window->identifier());
    }

    if (!isLoaded() || (window && !window->extensionHasAccess()) || suppressEvents == SuppressEvents::Yes || !hasEventListeners({ WebExtensionEventListenerType::WindowsOnFocusChanged }))
        return;

    fireWindowsEventIfNeeded(WebExtensionEventListenerType::WindowsOnFocusChanged, window ? std::optional(window->minimalParameters()) : std::nullopt);
}

void WebExtensionContext::didOpenTab(WebExtensionTab& tab, SuppressEvents suppressEvents)
{
    ASSERT(isValidTab(tab));

    // The tab might already be open, don't log an error.
    if (tab.isOpen())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Opened tab %{public}llu", tab.identifier().toUInt64());

    tab.didOpen();

    if (!isLoaded() || !tab.extensionHasAccess() || suppressEvents == SuppressEvents::Yes || !hasEventListeners({ WebExtensionEventListenerType::TabsOnCreated }))
        return;

    fireTabsCreatedEventIfNeeded(tab.parameters());
}

void WebExtensionContext::didCloseTab(WebExtensionTab& tab, WindowIsClosing windowIsClosing, SuppressEvents suppressEvents)
{
    ASSERT(isValidTab(tab));

    // The tab might already be closed, don't log an error.
    if (!tab.isOpen()) {
        forgetTab(tab.identifier());
        return;
    }

    RELEASE_LOG_DEBUG(Extensions, "Closed tab %{public}llu %{public}s", tab.identifier().toUInt64(), windowIsClosing == WindowIsClosing::Yes ? "(window closing)" : "");

    Ref protectedTab { tab };

    tab.didClose();
    forgetTab(tab.identifier());

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebExtensionContextAdditions.h>)
    additionsDidCloseTab(tab);
#endif
    removeInjectedContent(tab);

    if (!isLoaded() || !tab.extensionHasAccess() || suppressEvents == SuppressEvents::Yes)
        return;

    RefPtr window = tab.window();
    auto windowIdentifier = window ? window->identifier() : WebExtensionWindowConstants::NoneIdentifier;

    fireTabsRemovedEventIfNeeded(tab.identifier(), windowIdentifier, windowIsClosing);
}

void WebExtensionContext::didActivateTab(const WebExtensionTab& tab, const WebExtensionTab* previousTab)
{
    ASSERT(isValidTab(tab));
    ASSERT(!previousTab || isValidTab(*previousTab));

    // The window and tab might still be opening, don't log an error.
    if (!tab.isOpen())
        return;

    didSelectOrDeselectTabs({ const_cast<WebExtensionTab&>(tab) });

    RELEASE_LOG_DEBUG(Extensions, "Activated tab %{public}llu", tab.identifier().toUInt64());

    if (!isLoaded() || !tab.extensionHasAccess())
        return;

    RefPtr window = tab.window();
    auto windowIdentifier = window ? window->identifier() : WebExtensionWindowConstants::NoneIdentifier;
    auto previousTabIdentifier = previousTab ? previousTab->identifier() : WebExtensionTabConstants::NoneIdentifier;

    fireTabsActivatedEventIfNeeded(previousTabIdentifier, tab.identifier(), windowIdentifier);
}

void WebExtensionContext::didSelectOrDeselectTabs(const TabSet& tabs)
{
    if (!isLoaded() || !hasEventListeners({ WebExtensionEventListenerType::TabsOnHighlighted }))
        return;

    HashMap<WebExtensionWindowIdentifier, Vector<WebExtensionTabIdentifier>> windowToTabs;

    for (Ref tab : tabs) {
        ASSERT(isValidTab(tab));

        // The window and tabs might still be opening, don't log an error.
        if (!tab->isOpen())
            continue;

        RefPtr window = tab->window();
        if (!window || !window->extensionHasAccess() || !window->isOpen())
            continue;

        windowToTabs.ensure(window->identifier(), [&] {
            RELEASE_LOG_DEBUG(Extensions, "Selected tabs changed for window %{public}llu", window->identifier().toUInt64());

            Vector<WebExtensionTabIdentifier> result;

            for (Ref tab : window->tabs()) {
                if (!tab->isSelected())
                    continue;

                RELEASE_LOG_DEBUG(Extensions, "Selected tab %{public}llu", tab->identifier().toUInt64());

                result.append(tab->identifier());
            }

            return result;
        });
    }

    if (!isLoaded() || windowToTabs.isEmpty())
        return;

    for (auto& entry : borrow(windowToTabs))
        fireTabsHighlightedEventIfNeeded(entry.value, entry.key);
}

void WebExtensionContext::didMoveTab(WebExtensionTab& tab, size_t oldIndex, const WebExtensionWindow* oldWindow)
{
    ASSERT(isValidTab(tab));
    ASSERT(!oldWindow || isValidWindow(*oldWindow));

    if (oldWindow && !tab.isOpen()) {
        RELEASE_LOG_ERROR(Extensions, "Moved tab %{public}llu to index %{public}zu from window %{public}llu, but tab is not open", tab.identifier().toUInt64(), oldIndex, oldWindow->identifier().toUInt64());
        return;
    }

    RefPtr newWindow = tab.window();
    size_t newIndex = tab.index();

    if (newWindow && oldWindow == newWindow)
        RELEASE_LOG_DEBUG(Extensions, "Moved tab %{public}llu from index %{public}zu to index %{public}zu (in same window)", tab.identifier().toUInt64(), oldIndex, newIndex);
    else if (oldWindow && newWindow)
        RELEASE_LOG_DEBUG(Extensions, "Moved tab %{public}llu to window %{public}llu at index %{public}zu", tab.identifier().toUInt64(), newWindow->identifier().toUInt64(), newIndex);
    else if (oldWindow)
        RELEASE_LOG_DEBUG(Extensions, "Moved tab %{public}llu out of window %{public}llu", tab.identifier().toUInt64(), oldWindow->identifier().toUInt64());
    else if (newWindow)
        RELEASE_LOG_DEBUG(Extensions, "Added tab %{public}llu to window %{public}llu at index %{public}zu", tab.identifier().toUInt64(), newWindow->identifier().toUInt64(), newIndex);

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    // A tab sidebar inherits from the sidebar of the window its tab is in, so it has to be re-linked when the
    // tab changes windows. Without this it would keep inheriting from, and being updated by, the old window.
    if (oldWindow != newWindow) {
        if (RefPtr tabSidebar = m_sidebarTabMap.get(tab)) {
            if (oldWindow) {
                if (auto oldWindowSidebar = getSidebar(*oldWindow))
                    oldWindowSidebar.value()->removeChild(*tabSidebar);
            }

            if (newWindow) {
                if (auto newWindowSidebar = getOrCreateSidebar(*newWindow))
                    newWindowSidebar.value()->addChild(*tabSidebar);
            }

            // The tab now inherits from a different window, so its title/panel/icon and the web view it
            // shares may have changed; tell the browser to re-read it.
            tabSidebar->propertiesDidChange();
        }
    }
#endif // ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)

    if (!oldWindow)
        didOpenTab(tab);

    if (!isLoaded() || !tab.extensionHasAccess())
        return;

    if (newWindow && oldWindow == newWindow) {
        // Window did not change, only the index.
        if (newIndex != oldIndex)
            fireTabsMovedEventIfNeeded(tab.identifier(), newWindow->identifier(), oldIndex, newIndex);
    } else if (oldWindow && newWindow) {
        // Window changed to another.
        fireTabsDetachedEventIfNeeded(tab.identifier(), oldWindow->identifier(), oldIndex);
        fireTabsAttachedEventIfNeeded(tab.identifier(), newWindow->identifier(), newIndex);
    } else if (oldWindow) {
        // Window changed to null.
        fireTabsDetachedEventIfNeeded(tab.identifier(), oldWindow->identifier(), oldIndex);
        fireTabsAttachedEventIfNeeded(tab.identifier(), WebExtensionWindowConstants::NoneIdentifier, newIndex);
    } else if (newWindow) {
        // Window changed from null.
        fireTabsDetachedEventIfNeeded(tab.identifier(), WebExtensionWindowConstants::NoneIdentifier, oldIndex);
        fireTabsAttachedEventIfNeeded(tab.identifier(), newWindow->identifier(), newIndex);
    }
}

void WebExtensionContext::didReplaceTab(WebExtensionTab& oldTab, WebExtensionTab& newTab, SuppressEvents suppressEvents)
{
    ASSERT(isValidTab(oldTab));
    ASSERT(isValidTab(newTab));

    if (oldTab == newTab) {
        RELEASE_LOG_ERROR(Extensions, "Replaced tab %{public}llu with the same tab", newTab.identifier().toUInt64());
        return;
    }

    Ref protectedOldTab { oldTab };

    didOpenTab(newTab, suppressEvents);

    if (!oldTab.isOpen()) {
        RELEASE_LOG_ERROR(Extensions, "Replaced tab %{public}llu with tab %{public}llu, but old tab is not open", oldTab.identifier().toUInt64(), newTab.identifier().toUInt64());
        forgetTab(oldTab.identifier());
        return;
    }

    RELEASE_LOG_DEBUG(Extensions, "Replaced tab %{public}llu with tab %{public}llu", oldTab.identifier().toUInt64(), newTab.identifier().toUInt64());

    if (isLoaded() && newTab.extensionHasAccess() && suppressEvents == SuppressEvents::No)
        fireTabsReplacedEventIfNeeded(oldTab.identifier(), newTab.identifier());

    didCloseTab(oldTab, WindowIsClosing::No, suppressEvents);
}

void WebExtensionContext::didChangeTabProperties(WebExtensionTab& tab, OptionSet<WebExtensionTab::ChangedProperties> properties)
{
    ASSERT(isValidTab(tab));

    // The tab might still be opening, don't log an error.
    if (!tab.isOpen())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Changed tab properties (0x%{public}X) for tab %{public}llu", properties.toRaw(), tab.identifier().toUInt64());

    if (!isLoaded() || !tab.extensionHasAccess())
        return;

    if (!hasEventListeners({ WebExtensionEventListenerType::TabsOnUpdated })) {
        tab.markReportedParametersStale();
        return;
    }

    // A property that changes again before the event fires is toggling, so report the earlier value now.
    if (tab.changedProperties().containsAny(properties))
        firePendingTabsUpdatedEvent(tab, WebExtensionTab::ValueSource::Snapshot);

    bool hasChangesPending = !tab.changedProperties().isEmpty();
    tab.addChangedProperties(properties);

    // If there are already changes pending, don't schedule the event to fire again.
    if (hasChangesPending)
        return;

    constexpr auto updatedEventDelay = 25_ms;

    // Fire the updated event after a small delay to coalesce relevant changes together.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, updatedEventDelay.nanosecondsAs<int64_t>()), mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }, tabIdentifier = tab.identifier(), batch = tab.changedPropertiesBatch()] {
        if (!isLoaded())
            return;

        // Get the tab again, it might have closed since this was scheduled.
        RefPtr tab = getTab(tabIdentifier);
        if (!tab)
            return;

        if (tab->changedPropertiesBatch() != batch || tab->changedProperties().isEmpty())
            return;

        firePendingTabsUpdatedEvent(*tab, WebExtensionTab::ValueSource::Live);
    }).get());
}

void WebExtensionContext::firePendingTabsUpdatedEvent(WebExtensionTab& tab, WebExtensionTab::ValueSource valueSource)
{
    RELEASE_LOG_DEBUG(Extensions, "Firing updated tab properties (0x%{public}X) for tab %{public}llu", tab.changedProperties().toRaw(), tab.identifier().toUInt64());

    auto changedParameters = tab.changedParameters(valueSource);
    tab.clearChangedProperties();
    if (tab.removeUnchangedParameters(changedParameters) == WebExtensionTab::HasChanges::No)
        return;

    fireTabsUpdatedEventIfNeeded(tab.parametersApplying(changedParameters), changedParameters);
}

void WebExtensionContext::didStartProvisionalLoadForFrame(WebPageProxyIdentifier pageID, const WebExtensionFrameParameters& frameParameters, WallTime timestamp)
{
    ASSERT(frameParameters.url);

    constexpr auto eventType = WebExtensionEventListenerType::WebNavigationOnBeforeNavigate;
    if (!hasEventListeners({ eventType }) || !hasPermission(WebExtensionPermission::webNavigation()))
        return;

    RefPtr tab = getTab(pageID);
    auto& frameURL = *frameParameters.url;

    // Dispatch webNavigation events.
    if (tab && hasPermission(frameURL, tab.get())) {
        wakeUpBackgroundContentIfNecessaryToFireEvents({ eventType }, [=, this, protectedThis = Ref { *this }] {
            sendToProcessesForEvent(eventType, Messages::WebExtensionContextProxy::DispatchWebNavigationEvent(eventType, tab->identifier(), frameParameters, timestamp));
        });
    }
}

void WebExtensionContext::didCommitLoadForFrame(WebPageProxyIdentifier pageID, const WebExtensionFrameParameters& frameParameters, WallTime timestamp)
{
    ASSERT(frameParameters.url);
    ASSERT(frameParameters.frameIdentifier);

    auto& frameURL = *frameParameters.url;
    auto& frameID = *frameParameters.frameIdentifier;
    bool mainFrame = isMainFrame(frameID);

    constexpr auto committedEventType = WebExtensionEventListenerType::WebNavigationOnCommitted;
    constexpr auto contentEventType = WebExtensionEventListenerType::WebNavigationOnDOMContentLoaded;
    bool needsWebNavigationEvents = hasEventListeners({ committedEventType, contentEventType }) && hasPermission(WebExtensionPermission::webNavigation());

    if (!mainFrame && !needsWebNavigationEvents)
        return;

    RefPtr page = WebProcessProxy::webPage(pageID);
    if (!page)
        return;

    RefPtr tab = getTab(pageID);

    if (tab && mainFrame) {
        // Clear tab action customizations.
        if (RefPtr tabAction = m_actionTabMap.get(*tab))
            tabAction->clearCustomizations();

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebExtensionContextAdditions.h>)
        additionsDidCommitLoad(*tab);
#endif

        // Clear activeTab permissions and user gesture if the origin changed (match patterns ignore ports).
        auto temporaryPattern = tab->temporaryPermissionMatchPattern();
        auto& temporaryOrigin = tab->temporaryPermissionOrigin();
        if (temporaryPattern && (!temporaryPattern->matchesURL(frameURL) || (temporaryOrigin && *temporaryOrigin != WebCore::SecurityOriginData::fromURL(frameURL))))
            clearUserGesture(*tab);

        // Clear injected styles tied to this specific page.
        // FIXME: <https://webkit.org/b/262491> There is currently no way to inject CSS in specific frames based on ID's.
        Ref userContentController = page.get()->userContentController();
        m_dynamicallyInjectedUserStyleSheets.removeAllMatching([&](auto& styleSheet) {
            if (styleSheet->page() != page.get())
                return false;

            userContentController->removeUserStyleSheet(styleSheet);
            return true;
        });
    }

    // Dispatch webNavigation events.
    if (tab && needsWebNavigationEvents && hasPermission(frameURL, tab.get())) {
        wakeUpBackgroundContentIfNecessaryToFireEvents({ committedEventType, contentEventType }, [=, this, protectedThis = Ref { *this }] {
            sendToProcessesForEvent(committedEventType, Messages::WebExtensionContextProxy::DispatchWebNavigationEvent(committedEventType, tab->identifier(), frameParameters, timestamp));
            sendToProcessesForEvent(contentEventType, Messages::WebExtensionContextProxy::DispatchWebNavigationEvent(contentEventType, tab->identifier(), frameParameters, timestamp));
        });
    }
}

void WebExtensionContext::didFinishLoadForFrame(WebPageProxyIdentifier pageID, const WebExtensionFrameParameters& frameParameters, WallTime timestamp)
{
    ASSERT(frameParameters.url);

    constexpr auto eventType = WebExtensionEventListenerType::WebNavigationOnCompleted;
    if (!hasEventListeners({ eventType }) || !hasPermission(WebExtensionPermission::webNavigation()))
        return;

    RefPtr tab = getTab(pageID);
    auto& frameURL = *frameParameters.url;

    // Dispatch webNavigation events.
    if (tab && hasPermission(frameURL, tab.get())) {
        wakeUpBackgroundContentIfNecessaryToFireEvents({ eventType }, [=, this, protectedThis = Ref { *this }] {
            sendToProcessesForEvent(eventType, Messages::WebExtensionContextProxy::DispatchWebNavigationEvent(eventType, tab->identifier(), frameParameters, timestamp));
        });
    }
}

void WebExtensionContext::didFailLoadForFrame(WebPageProxyIdentifier pageID, const WebExtensionFrameParameters& frameParameters, WallTime timestamp)
{
    ASSERT(frameParameters.url);

    constexpr auto eventType = WebExtensionEventListenerType::WebNavigationOnErrorOccurred;
    if (!hasEventListeners({ eventType }) || !hasPermission(WebExtensionPermission::webNavigation()))
        return;

    RefPtr tab = getTab(pageID);
    auto& frameURL = *frameParameters.url;

    // Dispatch webNavigation events.
    if (tab && hasPermission(frameURL, tab.get())) {
        wakeUpBackgroundContentIfNecessaryToFireEvents({ eventType }, [=, this, protectedThis = Ref { *this }] {
            sendToProcessesForEvent(eventType, Messages::WebExtensionContextProxy::DispatchWebNavigationEvent(eventType, tab->identifier(), frameParameters, timestamp));
        });
    }
}

// MARK: webRequest

bool WebExtensionContext::hasPermissionToSendWebRequestEvent(WebExtensionTab* tab, const URL& resourceURL, const ResourceLoadInfo& loadInfo, bool isRequestFromExtensionPage)
{
    if (!hasPermission(WebExtensionPermission::webRequest(), tab))
        return false;

    if (!isRequestFromExtensionPage) {
        if (!tab)
            return false;

        bool isMainFrameNavigation = loadInfo.type == ResourceLoadInfo::Type::Document && !loadInfo.parentFrameID;
        if (!isMainFrameNavigation && !tab->extensionHasPermission())
            return false;
    }

    if (resourceURL.isValid() && !hasPermission(resourceURL, tab))
        return false;

    if (loadInfo.redirectedURL.isValid() && !hasPermission(loadInfo.redirectedURL, tab))
        return false;

    const URL& resourceLoadURL = loadInfo.originalURL;
    if (resourceLoadURL.isValid() && !hasPermission(resourceLoadURL, tab))
        return false;

    return true;
}

std::optional<std::pair<WebExtensionTabIdentifier, WebExtensionWindowIdentifier>> WebExtensionContext::webRequestEventTabAndWindowIdentifiers(WebPageProxyIdentifier pageID, const URL& resourceURL, const ResourceLoadInfo& loadInfo)
{
    if (!hasPermission(WebExtensionPermission::webRequest()))
        return std::nullopt;

    RefPtr tab = getTab(pageID);
    if (!hasPermissionToSendWebRequestEvent(tab.get(), resourceURL, loadInfo, isExtensionPage(pageID)))
        return std::nullopt;

    RefPtr window = tab ? tab->window() : nullptr;
    return { {
        tab ? tab->identifier() : WebExtensionTabConstants::NoneIdentifier,
        window ? window->identifier() : WebExtensionWindowConstants::NoneIdentifier
    } };
}

void WebExtensionContext::resourceLoadDidSendRequest(WebPageProxyIdentifier pageID, const ResourceLoadInfo& loadInfo, const WebCore::ResourceRequest& request)
{
    constexpr auto beforeRequestType = WebExtensionEventListenerType::WebRequestOnBeforeRequest;
    constexpr auto beforeSendHeadersType = WebExtensionEventListenerType::WebRequestOnBeforeSendHeaders;
    constexpr auto sendHeadersType = WebExtensionEventListenerType::WebRequestOnSendHeaders;

    if (!hasEventListeners({ beforeRequestType, beforeSendHeadersType, sendHeadersType }))
        return;

    auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, request.url(), loadInfo);
    if (!identifiers)
        return;

    auto [tabIdentifier, windowIdentifier] = *identifiers;

    std::optional<IPC::FormDataReference> formDataReference;
    if (RefPtr formData = request.httpBody()) {
        RefPtr resolvedFormData = formData->resolveBlobReferences().ptr();
        formDataReference = IPC::FormDataReference { WTF::move(resolvedFormData) };
    }

    wakeUpBackgroundContentIfNecessaryToFireEvents({ beforeRequestType, beforeSendHeadersType, sendHeadersType }, [=, this, protectedThis = Ref { *this }] {
        sendToProcessesForEvents({ beforeRequestType, beforeSendHeadersType, sendHeadersType }, Messages::WebExtensionContextProxy::ResourceLoadDidSendRequest(tabIdentifier, windowIdentifier, request, loadInfo, formDataReference));
    });
}

void WebExtensionContext::resourceLoadDidPerformHTTPRedirection(WebPageProxyIdentifier pageID, const ResourceLoadInfo& loadInfo, const WebCore::ResourceResponse& response, const WebCore::ResourceRequest& request)
{
    constexpr auto headersReceivedType = WebExtensionEventListenerType::WebRequestOnHeadersReceived;
    constexpr auto redirectType = WebExtensionEventListenerType::WebRequestOnBeforeRedirect;

    if (hasEventListeners({ headersReceivedType, redirectType })) {
        if (auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, request.url(), loadInfo)) {
            auto [tabIdentifier, windowIdentifier] = *identifiers;

            wakeUpBackgroundContentIfNecessaryToFireEvents({ headersReceivedType, redirectType }, [=, this, protectedThis = Ref { *this }] {
                sendToProcessesForEvents({ headersReceivedType, redirectType }, Messages::WebExtensionContextProxy::ResourceLoadDidPerformHTTPRedirection(tabIdentifier, windowIdentifier, response, loadInfo, request));
            });
        }
    }

    // After dispatching the redirect events, also dispatch the `didSendRequest` events for the redirection.
    auto redirectedLoad = loadInfo;
    redirectedLoad.loadedFromCache = false;
    redirectedLoad.remoteIPAddress = { };
    redirectedLoad.redirectedURL = request.url();
    redirectedLoad.redirectedHTTPMethod = request.httpMethod();
    resourceLoadDidSendRequest(pageID, redirectedLoad, request);
}

void WebExtensionContext::resourceLoadDidReceiveChallenge(WebPageProxyIdentifier pageID, const ResourceLoadInfo& loadInfo, const WebCore::AuthenticationChallenge& challenge)
{
    constexpr auto authRequiredType = WebExtensionEventListenerType::WebRequestOnAuthRequired;
    if (!hasEventListeners({ authRequiredType }))
        return;

    auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, URL { }, loadInfo);
    if (!identifiers)
        return;

    auto [tabIdentifier, windowIdentifier] = *identifiers;

    wakeUpBackgroundContentIfNecessaryToFireEvents({ authRequiredType }, [=, this, protectedThis = Ref { *this }] {
        sendToProcessesForEvent(authRequiredType, Messages::WebExtensionContextProxy::ResourceLoadDidReceiveChallenge(tabIdentifier, windowIdentifier, challenge, loadInfo));
    });
}

void WebExtensionContext::resourceLoadDidReceiveResponse(WebPageProxyIdentifier pageID, const ResourceLoadInfo& loadInfo, const WebCore::ResourceResponse& response)
{
    constexpr auto headersReceivedType = WebExtensionEventListenerType::WebRequestOnHeadersReceived;
    constexpr auto responseStartedType = WebExtensionEventListenerType::WebRequestOnResponseStarted;

    if (!hasEventListeners({ headersReceivedType, responseStartedType }))
        return;

    auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, response.url(), loadInfo);
    if (!identifiers)
        return;

    auto [tabIdentifier, windowIdentifier] = *identifiers;

    wakeUpBackgroundContentIfNecessaryToFireEvents({ headersReceivedType, responseStartedType }, [=, this, protectedThis = Ref { *this }] {
        sendToProcessesForEvents({ headersReceivedType, responseStartedType }, Messages::WebExtensionContextProxy::ResourceLoadDidReceiveResponse(tabIdentifier, windowIdentifier, response, loadInfo));
    });
}

void WebExtensionContext::resourceLoadDidCompleteWithError(WebPageProxyIdentifier pageID, const ResourceLoadInfo& loadInfo, const WebCore::ResourceResponse& response, const WebCore::ResourceError& error)
{
    // If a Fetch or XHR fails due to CORS, prompt the user for permission to the URL
    // if the URL of the frame where the request originated corresponds to this extension.
    // This won't help the failed request, but future requests might succeed if the user
    // grants permission.
    if (error.isAccessControl() && (loadInfo.type == ResourceLoadInfo::Type::Fetch || loadInfo.type == ResourceLoadInfo::Type::XMLHTTPRequest)) {
        RefPtr<WebFrameProxy> originatingFrame = loadInfo.frameID ? WebFrameProxy::webFrame(*loadInfo.frameID) : nullptr;
        if (originatingFrame && isURLForThisExtension(originatingFrame->url())) {
            RELEASE_LOG_ERROR(Extensions, "Requesting permission to access URL due to CORS failure: %{sensitive}s", loadInfo.originalURL);
            requestPermissionToAccessURLs({ loadInfo.originalURL }, getTab(pageID), nullptr, GrantOnCompletion::Yes, { PermissionStateOptions::RequestedWithTabsPermission, PermissionStateOptions::IncludeOptionalPermissions });
        }
    }

    constexpr auto errorOccurredType = WebExtensionEventListenerType::WebRequestOnErrorOccurred;
    constexpr auto completedType = WebExtensionEventListenerType::WebRequestOnCompleted;

    if (!hasEventListeners({ errorOccurredType, completedType }))
        return;

    auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, response.url(), loadInfo);
    if (!identifiers)
        return;

    auto [tabIdentifier, windowIdentifier] = *identifiers;

    wakeUpBackgroundContentIfNecessaryToFireEvents({ errorOccurredType, completedType }, [=, this, protectedThis = Ref { *this }] mutable {
        sendToProcessesForEvents({ errorOccurredType, completedType }, Messages::WebExtensionContextProxy::ResourceLoadDidCompleteWithError(tabIdentifier, windowIdentifier, response, error, loadInfo));
    });
}

#if ENABLE(CONTENT_EXTENSIONS)
void WebExtensionContext::resourceLoadWasBlockedByDeclarativeNetRequest(WebPageProxyIdentifier pageID, const WebExtensionContentRuleListBlockedLoadInfo& info)
{
    constexpr auto beforeRequestType = WebExtensionEventListenerType::WebRequestOnBeforeRequest;
    constexpr auto errorOccurredType = WebExtensionEventListenerType::WebRequestOnErrorOccurred;

    if (!hasEventListeners({ beforeRequestType, errorOccurredType }))
        return;

    RefPtr parentFrame = WebFrameProxy::webFrame(info.parentFrameID);

    ResourceLoadInfo loadInfo {
        NetworkResourceLoadIdentifier::generate(),
        info.frameID,
        info.parentFrameID,
        { },
        info.url,
        info.httpMethod,
        WallTime::now(),
        false,
        info.type,
        parentFrame && parentFrame->isMainFrame()
    };

    auto identifiers = webRequestEventTabAndWindowIdentifiers(pageID, info.url, loadInfo);
    if (!identifiers)
        return;

    auto [tabIdentifier, windowIdentifier] = *identifiers;

    auto error = blockedByContentBlockerError(WebCore::ResourceRequest { URL { info.url } });

    wakeUpBackgroundContentIfNecessaryToFireEvents({ beforeRequestType, errorOccurredType }, [=, this, protectedThis = Ref { *this }] mutable {
        sendToProcessesForEvent(beforeRequestType, Messages::WebExtensionContextProxy::ResourceLoadDidBlockBeforeRequest(tabIdentifier, windowIdentifier, loadInfo));
        sendToProcessesForEvent(errorOccurredType, Messages::WebExtensionContextProxy::ResourceLoadDidCompleteWithError(tabIdentifier, windowIdentifier, WebCore::ResourceResponse { }, error, loadInfo));
    });
}
#endif

WebExtensionAction& WebExtensionContext::defaultAction() LIFETIME_BOUND
{
    if (!m_defaultAction)
        m_defaultAction = WebExtensionAction::create(*this);

    return *m_defaultAction;
}

Ref<WebExtensionAction> WebExtensionContext::getAction(WebExtensionWindow* window)
{
    if (!window)
        return defaultAction();

    if (RefPtr windowAction = m_actionWindowMap.get(*window))
        return *windowAction;

    return defaultAction();
}

Ref<WebExtensionAction> WebExtensionContext::getAction(WebExtensionTab* tab)
{
    if (!tab)
        return defaultAction();

    if (RefPtr tabAction = m_actionTabMap.get(*tab))
        return *tabAction;

    return getAction(tab->window().get());
}

Ref<WebExtensionAction> WebExtensionContext::getOrCreateAction(WebExtensionWindow* window)
{
    if (!window)
        return defaultAction();

    return m_actionWindowMap.ensure(*window, [&] {
        return WebExtensionAction::create(*this, *window);
    }).iterator->value;
}

Ref<WebExtensionAction> WebExtensionContext::getOrCreateAction(WebExtensionTab* tab)
{
    if (!tab)
        return defaultAction();

    return m_actionTabMap.ensure(*tab, [&] {
        return WebExtensionAction::create(*this, *tab);
    }).iterator->value;
}

void WebExtensionContext::performAction(WebExtensionTab* tab, UserTriggered userTriggered)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return;

    if (tab && userTriggered == UserTriggered::Yes)
        userGesturePerformed(*tab);

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    std::optional<Ref<WebExtensionSidebar>> sidebar;
    if (m_actionClickBehavior == WebExtensionActionClickBehavior::OpenSidebar && (sidebar = sidebarForTab(*tab)) && canProgrammaticallyOpenSidebar() && canProgrammaticallyCloseSidebar() && sidebar.value()->opensSidebar()) {
        if (!sidebar.value()->isOpen())
            openSidebar(sidebar.value());
        else
            closeSidebar(sidebar.value());
        return;
    }
#endif

    auto action = getOrCreateAction(tab);
    if (action->presentsPopup()) {
        action->presentPopupWhenReady();
        return;
    }

    fireActionClickedEventIfNeeded(tab);
}

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
WebExtensionSidebar& WebExtensionContext::defaultSidebar() LIFETIME_BOUND
{
    if (!m_defaultSidebar)
        m_defaultSidebar = WebExtensionSidebar::create(*this, WebExtensionSidebar::IsDefault::Yes);

    return *m_defaultSidebar;
}

std::optional<Ref<WebExtensionSidebar>> WebExtensionContext::getSidebar(WebExtensionWindow const& window)
{
    if (RefPtr windowSidebar = m_sidebarWindowMap.get(window))
        return *windowSidebar;

    return std::nullopt;
}

std::optional<Ref<WebExtensionSidebar>> WebExtensionContext::getSidebar(WebExtensionTab const& tab)
{
    if (RefPtr tabSidebar = m_sidebarTabMap.get(tab))
        return *tabSidebar;

    return std::nullopt;
}

std::optional<Ref<WebExtensionSidebar>> WebExtensionContext::getOrCreateSidebar(WebExtensionWindow& window)
{
    if (!protect(extension())->hasAnySidebar())
        return std::nullopt;

    return m_sidebarWindowMap.ensure(window, [&] {
        return WebExtensionSidebar::create(*this, window);
    }).iterator->value;
}

std::optional<Ref<WebExtensionSidebar>> WebExtensionContext::getOrCreateSidebar(WebExtensionTab& tab)
{
    if (!protect(extension())->hasAnySidebar())
        return std::nullopt;

    return m_sidebarTabMap.ensure(tab, [&] {
        return WebExtensionSidebar::create(*this, tab);
    }).iterator->value;
}

std::optional<Ref<WebExtensionSidebar>> WebExtensionContext::sidebarForTab(WebExtensionTab& tab)
{
    if (!protect(extension())->hasAnySidebar())
        return std::nullopt;

    if (auto tabSidebar = getSidebar(tab))
        return tabSidebar;

    if (RefPtr window = tab.window())
        return getOrCreateSidebar(*window);

    return std::nullopt;
}

void WebExtensionContext::addSidebarPage(WebPageProxy& page, WebExtensionSidebar& sidebar)
{
    m_sidebarPageMap.set(page, sidebar);
}

bool WebExtensionContext::discardSidebarIfUnmodified(WebExtensionSidebar& sidebar)
{
    auto sidebarTab = sidebar.tab();
    if (!sidebarTab || sidebar.hasOverriddenProperties())
        return false;

    Ref tab = sidebarTab.value();

    if (auto parentSidebar = sidebar.parent())
        parentSidebar.value()->removeChild(sidebar);

    m_sidebarTabMap.remove(tab.get());

    notifyDelegateOfSidebarInvalidation(sidebar);
    return true;
}
#endif // ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)

const WebExtensionContext::CommandsVector& WebExtensionContext::commands() LIFETIME_BOUND
{
    if (m_populatedCommands)
        return m_commands;

    m_commands = WTF::map(protect(extension())->commands(), [&](auto& data) {
        return WebExtensionCommand::create(*this, data);
    });

    m_populatedCommands = true;

    return m_commands;
}

WebExtensionCommand* WebExtensionContext::command(const String& commandIdentifier)
{
    if (commandIdentifier.isEmpty())
        return nullptr;

    for (auto& command : borrow(commands())) {
        if (command->identifier() == commandIdentifier)
            return command.ptr();
    }

    return nullptr;
}

void WebExtensionContext::performCommand(WebExtensionCommand& command, UserTriggered userTriggered)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return;

    ASSERT(command.extensionContext() == this);
    if (command.extensionContext() != this)
        return;

    auto currentWindow = frontmostWindow();
    auto activeTab = currentWindow ? currentWindow->activeTab() : nullptr;

    if (command.isActionCommand()) {
        performAction(activeTab.get(), userTriggered);
        return;
    }

    if (activeTab && userTriggered == UserTriggered::Yes)
        userGesturePerformed(*activeTab);

    fireCommandEventIfNeeded(command, activeTab.get());
}

void WebExtensionContext::resetCommands()
{
    m_commands.clear();
    m_populatedCommands = false;
}

#if TARGET_OS_IPHONE
WebExtensionCommand* WebExtensionContext::commandMatchingKeyCommand(UIKeyCommand *keyCommand)
{
    ASSERT(keyCommand);
    for (auto& command : borrow(commands())) {
        if (command->matchesKeyCommand(keyCommand))
            return command.ptr();
    }

    return nullptr;
}

bool WebExtensionContext::performCommand(UIKeyCommand *keyCommand)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return false;

    if (RefPtr result = commandMatchingKeyCommand(keyCommand)) {
        performCommand(*result, UserTriggered::Yes);
        return true;
    }

    return false;
}
#endif

#if USE(APPKIT)
WebExtensionCommand* WebExtensionContext::command(NSEvent *event)
{
    ASSERT(event);

    if (event.type != NSEventTypeKeyDown || event.isARepeat)
        return nullptr;

    for (auto& command : borrow(commands())) {
        if (protect(command)->matchesEvent(event))
            return command.ptr();
    }

    return nullptr;
}

bool WebExtensionContext::performCommand(NSEvent *event)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return false;

    if (event.type != NSEventTypeKeyDown || event.isARepeat)
        return false;

    if (RefPtr result = command(event)) {
        performCommand(*result, UserTriggered::Yes);
        return true;
    }

    return false;
}
#endif // USE(APPKIT)

NSArray *WebExtensionContext::platformMenuItems(const WebExtensionTab& tab) const
{
    WebExtensionMenuItemContextParameters contextParameters;
    contextParameters.types = WebExtensionMenuItemContextType::Tab;
    contextParameters.tabIdentifier = tab.identifier();
    contextParameters.frameURL = tab.url();

    if (auto *menuItem = singleMenuItemOrExtensionItemWithSubmenu(contextParameters))
        return @[ menuItem ];
    return @[ ];
}

WebExtensionMenuItem* WebExtensionContext::menuItem(const String& identifier) const
{
    if (identifier.isEmpty())
        return nullptr;
    return m_menuItems.get(identifier);
}

void WebExtensionContext::performMenuItem(WebExtensionMenuItem& menuItem, const WebExtensionMenuItemContextParameters& contextParameters, UserTriggered userTriggered)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return;

    ASSERT(menuItem.extensionContext() == this);
    if (menuItem.extensionContext() != this)
        return;

    if (contextParameters.tabIdentifier) {
        RefPtr activeTab = getTab(contextParameters.tabIdentifier.value());
        if (activeTab && userTriggered == UserTriggered::Yes)
            userGesturePerformed(*activeTab);
    }

    if (RefPtr command = menuItem.command()) {
        performCommand(*command);
        return;
    }

    bool wasChecked = menuItem.toggleCheckedIfNeeded(contextParameters);
    fireMenusClickedEventIfNeeded(menuItem, wasChecked, contextParameters);
}

CocoaMenuItem *WebExtensionContext::singleMenuItemOrExtensionItemWithSubmenu(const WebExtensionMenuItemContextParameters& contextParameters) const
{
#if USE(APPKIT)
    auto *menuItems = WebExtensionMenuItem::matchingPlatformMenuItems(mainMenuItems(), contextParameters);
    if (!menuItems.count)
        return nil;

    if (menuItems.count == 1) {
#if !ENABLE(CONTEXT_MENU_IMAGES_ON_MAC)
        dynamic_objc_cast<NSMenuItem>(menuItems.firstObject).image = nil;
#endif
        return menuItems.firstObject;
    }

    auto *extensionItem = [[_WKWebExtensionMenuItem alloc] initWithTitle:protect(extension())->displayShortName().createNSString().get() handler:^(id) { }];
    auto *extensionSubmenu = [[NSMenu alloc] init];
    extensionSubmenu.itemArray = menuItems;
    extensionItem.submenu = extensionSubmenu;

    return extensionItem;
#else
    auto *menuItems = WebExtensionMenuItem::matchingPlatformMenuItems(mainMenuItems(), contextParameters);
    if (!menuItems.count)
        return nil;

    if (menuItems.count == 1)
        return menuItems.firstObject;

    return [UIMenu menuWithTitle:protect(extension())->displayShortName().createNSString().get() children:menuItems];
#endif
}

#if PLATFORM(MAC)
void WebExtensionContext::addItemsToContextMenu(WebPageProxy& page, const ContextMenuContextData& contextData, NSMenu *menu)
{
    WebExtensionMenuItemContextParameters contextParameters;

    ASSERT(contextData.webHitTestResultData());
    auto& hitTestData = contextData.webHitTestResultData().value();

    if (!hitTestData.frameInfo)
        return;

    auto& frameInfo = hitTestData.frameInfo.value();
    RefPtr frame = WebFrameProxy::webFrame(frameInfo.frameID);
    bool isMainFrame = frame && frame->isMainFrame();

    contextParameters.frameIdentifier = isMainFrame ? WebExtensionFrameConstants::MainFrameIdentifier : toWebExtensionFrameIdentifier(std::optional(frameInfo.frameID));
    contextParameters.frameURL = frame ? frame->url() : URL { };

    RefPtr tab = getTab(page.identifier());
    if (tab)
        contextParameters.tabIdentifier = tab->identifier();

    // Don't show context menu items unless the extension has permission, or can be granted permission
    // with an activeTab user gesture if the user interacts with one of the menu items.
    if (!hasPermission(contextParameters.frameURL, tab.get()) && (!tab || !isMainFrame || !hasPermission(WebExtensionPermission::activeTab())))
        return;

    if (!hitTestData.absoluteImageURL.isEmpty()) {
        contextParameters.types.add(WebExtensionMenuItemContextType::Image);
        contextParameters.sourceURL = URL { hitTestData.absoluteImageURL.impl() };
    }

    if (!hitTestData.absoluteMediaURL.isEmpty() && hitTestData.elementType != WebHitTestResultData::ElementType::None) {
        contextParameters.sourceURL = URL { hitTestData.absoluteMediaURL.impl() };

        switch (hitTestData.elementType) {
        case WebHitTestResultData::ElementType::None:
            ASSERT_NOT_REACHED();
            break;

        case WebHitTestResultData::ElementType::Audio:
            contextParameters.types.add(WebExtensionMenuItemContextType::Audio);
            break;

        case WebHitTestResultData::ElementType::Video:
            contextParameters.types.add(WebExtensionMenuItemContextType::Video);
            break;
        }
    }

    if (hitTestData.isContentEditable) {
        contextParameters.types.add(WebExtensionMenuItemContextType::Editable);
        contextParameters.editable = true;
    }

    if (hitTestData.isSelected && !contextData.selectedText().isEmpty()) {
        contextParameters.types.add(WebExtensionMenuItemContextType::Selection);
        contextParameters.selectionString = contextData.selectedText();
    }

    if (!hitTestData.absoluteLinkURL.isEmpty()) {
        // Links are selected when showing the context menu, so remove the Selection type since Link is more specific.
        // This matches how built-in context menus work, e.g. hiding Lookup and Translate when on a link.
        contextParameters.types.remove(WebExtensionMenuItemContextType::Selection);

        contextParameters.types.add(WebExtensionMenuItemContextType::Link);
        contextParameters.linkURL = URL { hitTestData.absoluteLinkURL.impl() };
        contextParameters.linkText = hitTestData.linkLabel;
    }

    // The Page and Frame contexts only apply if there are no other contexts.
    if (contextParameters.types.isEmpty())
        contextParameters.types.add(isMainFrame ? WebExtensionMenuItemContextType::Page : WebExtensionMenuItemContextType::Frame);

    if (auto *menuItem = singleMenuItemOrExtensionItemWithSubmenu(contextParameters))
        [menu addItem:menuItem];
}
#endif

void WebExtensionContext::addInjectedContent(const InjectedContentVector& injectedContents, WebExtensionTab& tab, WebExtensionMatchPattern& pattern)
{
    RetainPtr webView = tab.webView();
    if (!webView)
        return;

    RefPtr page = webView->_page;
    if (!page)
        return;

    TabInjectionTarget injectionTarget { tab.identifier(), *page };
    addInjectedContent(injectedContents, pattern, injectionTarget);
}

void WebExtensionContext::addTemporaryInjectedContent(const InjectedContentVector& injectedContents)
{
    // Registering or updating scripts only adds content for the granted patterns, which don't include a tab's temporary
    // activeTab pattern, so add the content for each tab with a temporary grant.
    for (Ref tab : openTabs()) {
        if (RefPtr pattern = tab->temporaryPermissionMatchPattern())
            addInjectedContent(injectedContents, tab, *pattern);
    }
}

void WebExtensionContext::userGesturePerformed(WebExtensionTab& tab)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return;

    // A private tab is hidden from the extension while it has no private access, so nothing can be granted for it.
    if (!tab.extensionHasAccess())
        return;

    tab.setActiveUserGesture(true);

    // Nothing else to do if the extension does not have the activeTab permission.
    if (!hasPermission(WebExtensionPermission::activeTab()))
        return;

    if (!tab.shouldGrantPermissionsOnUserGesture())
        return;

    auto currentURL = tab.url();
    if (currentURL.isEmpty())
        return;

    switch (permissionState(currentURL, &tab)) {
    case PermissionState::DeniedImplicitly:
    case PermissionState::DeniedExplicitly:
    case PermissionState::GrantedImplicitly:
    case PermissionState::GrantedExplicitly:
        // The extension already has permission, or permission was denied, so there is nothing to do.
        return;

    case PermissionState::Unknown:
    case PermissionState::RequestedImplicitly:
    case PermissionState::RequestedExplicitly:
        // The temporary permission should be granted.
        break;
    }

    // A pattern should not exist, since it should be cleared in clearUserGesture
    // on any navigation between different hosts.
    ASSERT(!tab.temporaryPermissionMatchPattern());

    // Grant the tab a temporary permission to access to a pattern matching the current URL, excluding subdomains.
    RefPtr pattern = WebExtensionMatchPattern::getOrCreate(currentURL, { WebExtensionMatchPattern::CreateOptions::MatchAllPaths });
    if (!pattern)
        return;

    tab.setTemporaryPermissionMatchPattern(pattern.copyRef(), WebCore::SecurityOriginData::fromURL(currentURL));

    // Notify the app that a temporary grant was given for the tab.
    temporaryPermissionMatchPatternsDidChange(PermissionNotification::PermissionMatchPatternsWereGranted, MatchPatternSet { *pattern }, tab);

    // Inject the content scripts into this tab only.
    addInjectedContent(injectedContents(), tab, *pattern);

    // Fire the updated event now that the extension has permission to see the URL and title.
    didChangeTabProperties(tab, { WebExtensionTab::ChangedProperties::URL, WebExtensionTab::ChangedProperties::Title });
}

bool WebExtensionContext::hasActiveUserGesture(WebExtensionTab& tab) const
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return false;

    return tab.hasActiveUserGesture();
}

void WebExtensionContext::clearUserGesture(WebExtensionTab& tab)
{
    ASSERT(isLoaded());
    if (!isLoaded())
        return;

    RefPtr oldTemporaryPermissionMatchPattern = tab.temporaryPermissionMatchPattern();

    tab.setActiveUserGesture(false);
    tab.setTemporaryPermissionMatchPattern(nullptr);

    removeInjectedContent(tab);

    // Notify the app that the extension lost access to the tab.
    if (oldTemporaryPermissionMatchPattern)
        temporaryPermissionMatchPatternsDidChange(PermissionNotification::GrantedPermissionMatchPatternsWereRemoved, MatchPatternSet { *oldTemporaryPermissionMatchPattern }, tab);
}

std::optional<WebCore::PageIdentifier> WebExtensionContext::backgroundPageIdentifier(WebProcessProxy& destinationProcess) const
{
    if (!m_backgroundWebView || protect(extension())->backgroundContentIsServiceWorker())
        return std::nullopt;

    Ref backgroundPage = *m_backgroundWebView.get()._page;
    return backgroundPage->webPageIDInProcess(destinationProcess);
}

std::optional<WebCore::PageIdentifier> WebExtensionContext::backgroundPageIdentifierInOwnProcess() const
{
    if (!m_backgroundWebView || protect(extension())->backgroundContentIsServiceWorker())
        return std::nullopt;

    Ref backgroundPage = *m_backgroundWebView.get()._page;
    RefPtr mainFrame = backgroundPage->mainFrame();
    if (!mainFrame)
        return std::nullopt;

    return mainFrame->webPageIDInCurrentProcess();
}

#if ENABLE(INSPECTOR_EXTENSIONS)
Vector<WebExtensionContext::PageIdentifierTuple> WebExtensionContext::inspectorBackgroundPageIdentifiers() const
{
    Vector<PageIdentifierTuple> result;

    for (auto entry : m_inspectorContextMap) {
        RefPtr tab = getTab(entry.value.tabIdentifier.value());
        RefPtr window = tab ? tab->window() : nullptr;

        auto tabIdentifier = tab ? std::optional(tab->identifier()) : std::nullopt;
        auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

        auto *webView = entry.value.backgroundWebView.get();
        result.append({ webView._page->webPageIDInMainFrameProcess(), tabIdentifier, windowIdentifier });
    }

    return result;
}

Vector<WebExtensionContext::PageIdentifierTuple> WebExtensionContext::inspectorPageIdentifiers() const
{
    Vector<PageIdentifierTuple> result;

    for (auto [inspector, tab] : loadedInspectors()) {
        RefPtr window = tab ? tab->window() : nullptr;

        auto tabIdentifier = tab ? std::optional(tab->identifier()) : std::nullopt;
        auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

        Ref protectedInspector = inspector;
        result.append({ protectedInspector->inspectorPage()->webPageIDInMainFrameProcess(), tabIdentifier, windowIdentifier });
    }

    return result;
}
#endif // ENABLE(INSPECTOR_EXTENSIONS)

Vector<WebExtensionContext::PageIdentifierTuple> WebExtensionContext::popupPageIdentifiers(WebProcessProxy& destinationProcess) const
{
    Vector<PageIdentifierTuple> result;

    for (auto entry : m_popupPageActionMap) {
        Ref page = entry.key;
        Ref value = entry.value;
        RefPtr tab = value->tab();
        RefPtr window = tab ? tab->window() : value->window();

        auto tabIdentifier = tab ? std::optional(tab->identifier()) : std::nullopt;
        auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

        result.append({ page->webPageIDInProcess(destinationProcess), tabIdentifier, windowIdentifier });
    }

    return result;
}

Vector<WebExtensionContext::PageIdentifierTuple> WebExtensionContext::tabPageIdentifiers(WebProcessProxy& destinationProcess) const
{
    Vector<PageIdentifierTuple> result;

    for (auto entry : m_extensionPageTabMap) {
        RefPtr tab = getTab(entry.value);
        if (!tab)
            continue;

        Ref page = entry.key;
        RefPtr window = tab->window();
        auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

        result.append({ page->webPageIDInProcess(destinationProcess), tab->identifier(), windowIdentifier });
    }

    return result;
}

void WebExtensionContext::addPopupPage(WebPageProxy& page, WebExtensionAction& action)
{
    m_popupPageActionMap.set(page, action);

    RefPtr tab = action.tab();
    RefPtr window = tab ? tab->window() : action.window();

    auto tabIdentifier = tab ? std::optional(tab->identifier()) : std::nullopt;
    auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

    Ref protectedPage = page;
    protectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebExtensionContextProxy::AddPopupPageIdentifier(pageID, tabIdentifier, windowIdentifier), identifier());
    });
}

void WebExtensionContext::addExtensionTabPage(WebPageProxy& page, WebExtensionTab& tab)
{
    m_extensionPageTabMap.set(page, tab.identifier());

    RefPtr window = tab.window();

    auto tabIdentifier = tab.identifier();
    auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

    Ref protectedPage = page;
    protectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebExtensionContextProxy::AddTabPageIdentifier(pageID, tabIdentifier, windowIdentifier), identifier());
    });
}

void WebExtensionContext::enumerateExtensionPages(NOESCAPE const Function<void(WebPageProxy&, bool&)>& action)
{
    if (!isLoaded())
        return;

    bool stop = false;
    for (Ref page : extensionController()->allPages()) {
        auto* webView = page->cocoaView().get();
        if (isURLForThisExtension(webView._requiredWebExtensionBaseURL)) {
            action(page, stop);
            if (stop)
                return;
        }
    }
}

WKWebView *WebExtensionContext::relatedWebView()
{
    ASSERT(isLoaded());

    if (m_backgroundWebView)
        return m_backgroundWebView.get();

    WKWebView *extensionWebView;
    enumerateExtensionPages([&](auto& page, bool& stop) {
        auto *webView = page.cocoaView().get();

#if ENABLE(INSPECTOR_EXTENSIONS)
        // Inspector pages use a different process pool, and should not be related to other extension web views.
        if (isInspectorBackgroundPage(webView))
            return;
#endif

        extensionWebView = webView;
        stop = true;
    });

    return extensionWebView;
}

void WebExtensionContext::updateCORSDisablingPatternsOnAllExtensionPages()
{
    auto *patterns = createNSArray(corsDisablingPatterns()).get();
    enumerateExtensionPages([&](auto& page, bool& stop) {
        auto *webView = page.cocoaView().get();
        webView._corsDisablingPatterns = patterns;
    });
}

WKWebViewConfiguration *WebExtensionContext::webViewConfiguration(WebViewPurpose purpose)
{
    if (!isLoaded())
        return nil;

    bool isManifestVersion3 = protect(extension())->supportsManifestVersion(3);

    WKWebViewConfiguration *configuration = [protect(extensionController()->configuration())->webViewConfiguration() copy];
    configuration._contentSecurityPolicyModeForExtension = isManifestVersion3 ? _WKContentSecurityPolicyModeForExtensionManifestV3 : _WKContentSecurityPolicyModeForExtensionManifestV2;
    configuration._corsDisablingPatterns = createNSArray(corsDisablingPatterns()).get();
    configuration._crossOriginAccessControlCheckEnabled = NO;
    configuration._processDisplayName = processDisplayName().createNSString().get();
    configuration._requiredWebExtensionBaseURL = baseURL().createNSURL().get();
    configuration._shouldRelaxThirdPartyCookieBlocking = YES;

    if (!configuration.siteIsolationEnabled) {
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        configuration._relatedWebView = relatedWebView();
        ALLOW_DEPRECATED_DECLARATIONS_END
    }

    // By default extension URLs are masked, for extension pages we can relax this.
    configuration._maskedURLSchemes = [NSSet set];

    Ref pageConfiguration = *configuration->_pageConfiguration;
    pageConfiguration->setDefaultWebsitePolicies(protect(pageConfiguration->defaultWebsitePolicies())->copy());
    [configuration.defaultWebpagePreferences _setContentRuleListsEnabled:NO exceptions:[NSSet setWithObject:uniqueIdentifier().createNSString().get()]];

    configuration.defaultWebpagePreferences._autoplayPolicy = _WKWebsiteAutoplayPolicyAllow;

    if (purpose == WebViewPurpose::Tab) {
        configuration.webExtensionController = extensionController()->wrapper();
        configuration._weakWebExtensionController = nil;
    } else {
        // Use the weak property to avoid a reference cycle while an extension web view is owned by the context.
        configuration._weakWebExtensionController = extensionController()->wrapper();
        configuration.webExtensionController = nil;
    }

#if PLATFORM(MAC)
    if (purpose == WebViewPurpose::Popup || purpose == WebViewPurpose::Sidebar)
        configuration._drawsBackground = NO;
#endif

    auto *preferences = configuration.preferences;
    preferences._javaScriptCanAccessClipboard = hasPermission(WebExtensionPermission::clipboardWrite());

    bool shouldDisableThrottling = purpose == WebViewPurpose::Background || purpose == WebViewPurpose::Inspector;
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    shouldDisableThrottling = shouldDisableThrottling || purpose == WebViewPurpose::Offscreen;
#endif
    if (shouldDisableThrottling) {
        // FIXME: <https://webkit.org/b/263286> Consider allowing the background page to throttle or be suspended.
        preferences._hiddenPageDOMTimerThrottlingEnabled = NO;
        preferences._pageVisibilityBasedProcessSuppressionEnabled = NO;
        preferences.inactiveSchedulingPolicy = WKInactiveSchedulingPolicyNone;
    }

    if (purpose == WebViewPurpose::Inspector) {
        // Match the Web Inspector's own AllowAll policy (see WKInspectorViewController.mm) so that
        // the extension inspector background page shares the same process as the inspector web view.
        preferences._storageBlockingPolicy = _WKStorageBlockingPolicyAllowAll;
    }

    return configuration;
}

WebsiteDataStore* WebExtensionContext::websiteDataStore(std::optional<PAL::SessionID> sessionID) const
{
    RefPtr extensionController = this->extensionController();
    if (!extensionController)
        return nullptr;

    WeakPtr weakDataStore = extensionController->websiteDataStore(sessionID);
    if (weakDataStore && !weakDataStore->isPersistent() && !hasAccessToPrivateData()) {
        if (weakDataStore.get() != &extensionController->configuration().defaultWebsiteDataStore())
            return nullptr;
    }

    return weakDataStore.get();
}

void WebExtensionContext::cookiesDidChange(API::HTTPCookieStore&)
{
    // FIXME: <https://webkit.org/b/267514> Add support for changeInfo.

    fireCookiesChangedEventIfNeeded();
}

bool WebExtensionContext::isBackgroundPage(WebPageProxyIdentifier pageProxyIdentifier) const
{
    if (!m_backgroundWebView)
        return false;

    RefPtr<WebPageProxy> page { m_backgroundWebView.get()._page };
    return page && page->identifier() == pageProxyIdentifier;
}

bool WebExtensionContext::isOffscreenPage(WebPageProxyIdentifier pageProxyIdentifier) const
{
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (!m_offscreenWebView)
        return false;

    RefPtr<WebPageProxy> page { m_offscreenWebView.get()._page };
    return page && page->identifier() == pageProxyIdentifier;
#else
    UNUSED_PARAM(pageProxyIdentifier);
    return false;
#endif
}

std::optional<WebExtensionContext::WebViewPurpose> WebExtensionContext::purposeOfExtensionPage(WebPageProxyIdentifier pageProxyIdentifier) const
{
    if (isBackgroundPage(pageProxyIdentifier))
        return WebViewPurpose::Background;

    for (auto entry : m_popupPageActionMap) {
        if (entry.key.identifier() == pageProxyIdentifier)
            return WebViewPurpose::Popup;
    }

    for (auto entry : m_extensionPageTabMap) {
        if (entry.key.identifier() == pageProxyIdentifier)
            return WebViewPurpose::Tab;
    }

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    for (auto entry : m_sidebarPageMap) {
        if (entry.key.identifier() == pageProxyIdentifier)
            return WebViewPurpose::Sidebar;
    }
#endif

#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (isOffscreenPage(pageProxyIdentifier))
        return WebViewPurpose::Offscreen;
#endif

#if ENABLE(INSPECTOR_EXTENSIONS)
    for (auto entry : m_inspectorContextMap) {
        WKWebView *backgroundWebView = entry.value.backgroundWebView.get();
        if (backgroundWebView && backgroundWebView._page->identifier() == pageProxyIdentifier)
            return WebViewPurpose::Inspector;
    }

    for (auto entry : openInspectors()) {
        if (entry.first->inspectorPage()->identifier() == pageProxyIdentifier)
            return WebViewPurpose::Inspector;
    }
#endif

    return std::nullopt;
}

bool WebExtensionContext::isExtensionPage(WebPageProxyIdentifier pageProxyIdentifier) const
{
    return !!purposeOfExtensionPage(pageProxyIdentifier);
}

bool WebExtensionContext::backgroundContentIsLoaded() const
{
    return m_backgroundWebView && m_backgroundContentIsLoaded && m_actionsToPerformAfterBackgroundContentLoads.isEmpty();
}

void WebExtensionContext::loadBackgroundWebViewIfNeeded()
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasBackgroundContent() || m_backgroundWebView || !safeToLoadBackgroundContent())
        return;

    loadBackgroundWebView();
}

void WebExtensionContext::loadBackgroundWebView()
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasBackgroundContent())
        return;

    RefPtr extensionController = this->extensionController();
    if (!extensionController)
        return;

    RELEASE_LOG_DEBUG(Extensions, "Loading background content");

    ASSERT(safeToLoadBackgroundContent());

    ASSERT(!m_backgroundContentIsLoaded);
    m_backgroundContentIsLoaded = false;
    m_backgroundContentLoadStartTime = MonotonicTime::now();

    ASSERT(!m_backgroundWebView);
    m_backgroundWebView = [[WKWebView alloc] initWithFrame:CGRectZero configuration:webViewConfiguration(WebViewPurpose::Background)];
    m_backgroundWebView.get().UIDelegate = m_delegate.get();
    m_backgroundWebView.get().navigationDelegate = m_delegate.get();
    m_backgroundWebView.get().inspectable = m_inspectable;

    auto delegate = extensionController->delegate();
    if ([delegate respondsToSelector:@selector(_webExtensionController:didCreateBackgroundWebView:forExtensionContext:)])
        [delegate _webExtensionController:extensionController->wrapper() didCreateBackgroundWebView:m_backgroundWebView.get() forExtensionContext:wrapper()];

    m_backgroundWebView.get()._remoteInspectionNameOverride = backgroundWebViewInspectionName().createNSString().get();
    clearError(Error::BackgroundContentFailedToLoad);
    m_backgroundContentLoadError = nullptr;

    Ref backgroundPage = *m_backgroundWebView.get()._page;

    constexpr ASCIILiteral activityName = "Web Extension background content"_s;

    // Use foreground activity to keep background content responsive to events.
    m_backgroundWebViewActivity = protect(backgroundPage->activityGroupContext())->foregroundProcessActivityGroup(activityName);

    if (!protect(extension())->backgroundContentIsServiceWorker()) {
        backgroundPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
            webProcess.send(Messages::WebExtensionContextProxy::SetBackgroundPageIdentifier(pageID), identifier());
        });

        [m_backgroundWebView loadRequest:[NSURLRequest requestWithURL:backgroundContentURL().createNSURL().get()]];
        return;
    }

    [m_backgroundWebView _loadServiceWorker:backgroundContentURL().createNSURL().get() usingModules:protect(extension())->backgroundContentUsesModules() completionHandler:makeBlockPtr([this, protectedThis = Ref { *this }](BOOL success) {
        if (!success) {
            m_backgroundContentLoadError = createError(Error::BackgroundContentFailedToLoad);
            recordErrorIfNeeded(backgroundContentLoadError());
            return;
        }

        performTasksAfterBackgroundContentLoads();
    }).get()];
}

void WebExtensionContext::unloadBackgroundWebView()
{
    if (!m_backgroundWebView)
        return;

    m_backgroundContentIsLoaded = false;
    m_unloadBackgroundWebViewTimer = nullptr;
    m_backgroundWebViewActivity = { };

    [m_backgroundWebView _close];
    m_backgroundWebView = nil;

    if (RefPtr controller = extensionController())
        controller->updateEventListenerState();
}

void WebExtensionContext::setBackgroundWebViewInspectionName(const String& name)
{
    m_backgroundWebViewInspectionName = name;
    m_backgroundWebView.get()._remoteInspectionNameOverride = name.createNSString().get();
}

bool WebExtensionContext::isNotRunningInTestRunner()
{
    return applicationBundleIdentifier() != "com.apple.WebKit.TestWebKitAPI"_s;
}

uint64_t WebExtensionContext::beginPendingRuntimeMessageReply()
{
    auto identifier = ++m_lastRuntimeMessageReplyIdentifier;
    m_pendingRuntimeMessageReplyDispatchTimes.add(identifier, MonotonicTime::now());
    return identifier;
}

void WebExtensionContext::endPendingRuntimeMessageReply(uint64_t identifier)
{
    m_pendingRuntimeMessageReplyDispatchTimes.remove(identifier);
}

bool WebExtensionContext::hasUnexpiredPendingRuntimeMessageReply() const
{
    // This matches how long Chrome keeps an extension service worker alive for a single request.
    static constexpr auto maximumDelayForReply = 5_min;

    auto now = MonotonicTime::now();
    return std::ranges::any_of(m_pendingRuntimeMessageReplyDispatchTimes.values(), [&](auto dispatchTime) {
        return now - dispatchTime < maximumDelayForReply;
    });
}

void WebExtensionContext::unloadBackgroundContentIfPossible()
{
    if (!m_backgroundWebView || protect(extension())->backgroundContentIsPersistent())
        return;

    static const auto delayForInactivePorts = isNotRunningInTestRunner() ? 2_min : 6_s;

    if (backgroundContentIsStillLoading()) {
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because it is still loading");
        scheduleBackgroundContentToUnload();
        return;
    }

    if (m_pendingPermissionRequests) {
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because it has pending permission requests");
        scheduleBackgroundContentToUnload();
        return;
    }

    Ref backgroundPage = *m_backgroundWebView.get()._page;
    if (pageHasOpenPorts(backgroundPage) && MonotonicTime::now() - m_lastBackgroundPortActivityTime < delayForInactivePorts) {
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because it has open, active ports");
        scheduleBackgroundContentToUnload();
        return;
    }

    if (hasUnexpiredPendingRuntimeMessageReply()) {
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because it has pending message replies");
        scheduleBackgroundContentToUnload();
        return;
    }

    if (m_backgroundWebView.get()._isBeingInspected) {
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because it is being inspected");
        scheduleBackgroundContentToUnload();
        return;
    }

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (!m_inspectorContextMap.computeIsEmpty()) {
        scheduleBackgroundContentToUnload();
        RELEASE_LOG_DEBUG(Extensions, "Not unloading background content because an inspector background page is open");
        return;
    }
#endif

    RELEASE_LOG_DEBUG(Extensions, "Unloading non-persistent background content");

    unloadBackgroundWebView();
}

void WebExtensionContext::determineInstallReasonDuringLoad()
{
    ASSERT(isLoaded());

    RefPtr extension = m_extension;
    String currentVersion = extension->version();
    m_previousVersion = objectForKey<NSString>(m_state, lastSeenVersionStateKey);
    m_state.get()[lastSeenVersionStateKey] = currentVersion.createNSString().get();

    bool extensionVersionDidChange = !m_previousVersion.isEmpty() && m_previousVersion != currentVersion;

    auto *lastSeenBundleHash = objectForKey<NSData>(m_state, lastSeenBundleHashStateKey);
    auto *currentBundleHash = extension->bundleHash();
    m_state.get()[lastSeenBundleHashStateKey] = currentBundleHash;

    bool extensionDidChange = lastSeenBundleHash && currentBundleHash && ![lastSeenBundleHash isEqualToData:currentBundleHash];

    m_shouldFireStartupEvent = extensionController()->isFreshlyCreated();

    if (extensionDidChange || extensionVersionDidChange) {
        // Clear background event listeners on extension update.
        [m_state removeObjectForKey:backgroundContentEventListenersKey];
        [m_state removeObjectForKey:backgroundContentEventListenersVersionKey];

        // Clear other state that is not persistent between extension updates.
        clearDeclarativeNetRequestRulesetState();
        clearRegisteredContentScripts();

        RELEASE_LOG_DEBUG(Extensions, "Queued installed event with extension update reason");
        m_installReason = InstallReason::ExtensionUpdate;
    } else if (!m_shouldFireStartupEvent) {
        RELEASE_LOG_DEBUG(Extensions, "Queued installed event with extension install reason");
        m_installReason = InstallReason::ExtensionInstall;
    } else
        m_installReason = InstallReason::None;
}

void WebExtensionContext::loadBackgroundPageListenersFromStorage()
{
    if (!storageIsPersistent() || protect(extension())->backgroundContentIsPersistent())
        return;

    m_backgroundContentEventListeners.clear();

    auto backgroundContentListenersVersionNumber = objectForKey<NSNumber>(m_state, backgroundContentEventListenersVersionKey).unsignedLongValue;
    if (backgroundContentListenersVersionNumber != currentBackgroundContentListenerStateVersion) {
        RELEASE_LOG_DEBUG(Extensions, "Background listener version mismatch %{public}zu != %{public}zu", backgroundContentListenersVersionNumber, currentBackgroundContentListenerStateVersion);

        [m_state removeObjectForKey:backgroundContentEventListenersKey];
        [m_state removeObjectForKey:backgroundContentEventListenersVersionKey];

        writeStateToStorage();
        return;
    }

    auto *listenersData = objectForKey<NSData>(m_state, backgroundContentEventListenersKey);
    NSCountedSet *savedListeners = [NSKeyedUnarchiver _strictlyUnarchivedObjectOfClasses:[NSSet setWithObjects:NSCountedSet.class, NSNumber.class, nil] fromData:listenersData error:nil];

    for (NSNumber *entry in savedListeners)
        m_backgroundContentEventListeners.add(static_cast<WebExtensionEventListenerType>(entry.unsignedIntValue), [savedListeners countForObject:entry]);

    if (RefPtr controller = extensionController())
        controller->updateEventListenerState();
}

void WebExtensionContext::saveBackgroundPageListenersToStorage()
{
    if (!storageIsPersistent() || protect(extension())->backgroundContentIsPersistent())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Saving %{public}u background content event listeners to storage", m_backgroundContentEventListeners.size());

    auto *listeners = [NSCountedSet set];
    for (auto& entry : m_backgroundContentEventListeners)
        [listeners addObject:@(static_cast<unsigned>(entry.key))];

    auto *newBackgroundPageListenersAsData = [NSKeyedArchiver archivedDataWithRootObject:listeners requiringSecureCoding:YES error:nil];
    auto *savedBackgroundPageListenersAsData = objectForKey<NSData>(m_state, backgroundContentEventListenersKey);
    [m_state setObject:newBackgroundPageListenersAsData forKey:backgroundContentEventListenersKey];

    auto *savedListenerVersionNumber = objectForKey<NSNumber>(m_state, backgroundContentEventListenersVersionKey);
    [m_state setObject:@(currentBackgroundContentListenerStateVersion) forKey:backgroundContentEventListenersVersionKey];

    bool hasListenerStateChanged = ![newBackgroundPageListenersAsData isEqualToData:savedBackgroundPageListenersAsData];
    bool hasVersionNumberChanged = savedListenerVersionNumber.unsignedLongValue != currentBackgroundContentListenerStateVersion;
    if (hasListenerStateChanged || hasVersionNumberChanged)
        writeStateToStorage();
}

void WebExtensionContext::performTasksAfterBackgroundContentLoads()
{
    if (!isLoaded())
        return;

    RELEASE_LOG_DEBUG(Extensions, "Background content loaded");

    if (m_shouldFireStartupEvent) {
        fireRuntimeStartupEventIfNeeded();
        m_shouldFireStartupEvent = false;
    }

    if (m_installReason != InstallReason::None) {
        fireRuntimeInstalledEventIfNeeded();

        m_installReason = InstallReason::None;
        m_previousVersion = nullString();
    }

    RELEASE_LOG_DEBUG(Extensions, "Performing %{public}zu task(s) after background content loaded", m_actionsToPerformAfterBackgroundContentLoads.size());

    for (auto& action : borrow(m_actionsToPerformAfterBackgroundContentLoads))
        action();

    m_backgroundContentIsLoaded = true;
    m_backgroundContentHasLoadedOnce = true;
    m_actionsToPerformAfterBackgroundContentLoads.clear();

    if (RefPtr controller = extensionController())
        controller->updateEventListenerState();

    saveBackgroundPageListenersToStorage();
    scheduleBackgroundContentToUnload();
}

#ifndef NDEBUG
// This is only defined in debug builds since it has a performance impact with little benefit to release builds.
void WebExtensionContext::reportWebViewConfigurationErrorIfNeeded(const WebExtensionTab& tab) const
{
    if (!isLoaded())
        return;

    // Access the method(s) below to trigger time-of-use logging with this stack trace
    // so it is easy to catch errors where they are actionable by the app.

    tab.webView();
}
#endif

bool WebExtensionContext::decidePolicyForNavigationAction(WKWebView *webView, WKNavigationAction *navigationAction)
{
#ifndef NDEBUG
    bool isValidWebView = (webView == m_backgroundWebView);
#if ENABLE(INSPECTOR_EXTENSIONS)
    isValidWebView |= isInspectorBackgroundPage(webView);
#endif
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    isValidWebView |= isOffscreenWebView(webView);
#endif

    ASSERT(isValidWebView);
#endif

    NSURL *url = navigationAction.request.URL;
    if (!navigationAction.targetFrame.isMainFrame || isURLForThisExtension(url))
        return true;

    return false;
}

void WebExtensionContext::didFinishDocumentLoad(WKWebView *webView)
{
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (isOffscreenWebView(webView)) {
        performTasksAfterOffscreenContentLoads();
        return;
    }
#endif

    if (webView != m_backgroundWebView)
        return;

    // The service worker will notify the load via a completion handler instead.
    if (protect(extension())->backgroundContentIsServiceWorker())
        return;

    performTasksAfterBackgroundContentLoads();
}

void WebExtensionContext::didFailNavigation(WKWebView *webView, RefPtr<API::Error> error)
{
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (isOffscreenWebView(webView)) {
        unloadOffscreenWebView();
        return;
    }
#endif

    if (webView != m_backgroundWebView)
        return;

    m_backgroundContentLoadError = createError(Error::BackgroundContentFailedToLoad, nullString(), error);
    recordErrorIfNeeded(backgroundContentLoadError());

    unloadBackgroundWebView();
}

void WebExtensionContext::webViewWebContentProcessDidTerminate(WKWebView *webView)
{
    if (webView == m_backgroundWebView) {
        unloadBackgroundWebView();

        if (protect(extension())->backgroundContentIsPersistent())
            loadBackgroundWebView();

        return;
    }

#if ENABLE(INSPECTOR_EXTENSIONS)
    if (isInspectorBackgroundPage(webView)) {
        [webView loadRequest:[NSURLRequest requestWithURL:inspectorBackgroundPageURL().createNSURL().get()]];
        return;
    }
#endif

#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (isOffscreenWebView(webView)) {
        unloadOffscreenWebView();
        return;
    }
#endif

    ASSERT_NOT_REACHED();
}

void WebExtensionContext::webViewDidClose(WKWebView *webView)
{
#if ENABLE(WK_WEB_EXTENSIONS_OFFSCREEN)
    if (isOffscreenWebView(webView)) {
        unloadOffscreenWebView();
        return;
    }
#endif
}

#if PLATFORM(MAC)
void WebExtensionContext::runOpenPanel(WKWebView *, WKOpenPanelParameters *parameters, void (^completionHandler)(NSArray *URLs))
{
    auto *panel = [NSOpenPanel openPanel];
    panel.allowsMultipleSelection = parameters.allowsMultipleSelection;
    panel.canChooseDirectories = parameters.allowsDirectories;
    panel.canChooseFiles = YES;

    panel.allowedContentTypes = WebKit::mapObjects((NSArray *)parameters._allowedFileExtensions, ^(id, NSString *fileExtension) {
        return [UTType typeWithFilenameExtension:fileExtension];
    });

    [panel beginWithCompletionHandler:^(NSModalResponse result) {
        completionHandler(result == NSModalResponseOK ? panel.URLs : nil);
    }];
}
#endif // PLATFORM(MAC)

#if ENABLE(INSPECTOR_EXTENSIONS)
WebExtensionContext::InspectorTabVector WebExtensionContext::openInspectors(NOESCAPE const Function<bool(WebExtensionTab&, WebInspectorUIProxy&)>& predicate) const
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return { };

    InspectorTabVector result;

    for (Ref tab : openTabs()) {
        if (WKWebView *webView = tab->webView()) {
            auto *webInspector = webView._inspector;
            if (!webInspector)
                continue;

            Ref inspector = *webInspector->_inspector;
            if (inspector->isVisible() && (!predicate || predicate(tab, inspector)))
                result.append({ inspector, tab.ptr() });
        }
    }

    return result;
}

WebExtensionContext::InspectorTabVector WebExtensionContext::loadedInspectors() const
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return { };

    InspectorTabVector result;

    for (auto entry : m_inspectorContextMap)
        result.append({ entry.key, getTab(entry.value.tabIdentifier.value()) });

    return result;
}

RefPtr<API::InspectorExtension> WebExtensionContext::inspectorExtension(WebPageProxyIdentifier webPageProxyIdentifier) const
{
    ASSERT(isLoaded());
    ASSERT(protect(extension())->hasInspectorBackgroundPage());

    RefPtr<WebInspectorUIProxy> foundInspector;

    for (auto entry : m_inspectorContextMap) {
        auto *webView = entry.value.backgroundWebView.get();
        if (webView._page->identifier() == webPageProxyIdentifier)
            return entry.value.extension;
    }

    for (auto [inspector, tab] : openInspectors()) {
        Ref protectedInspector = inspector;
        if (protectedInspector->inspectorPage()->identifier() == webPageProxyIdentifier) {
            const auto& inspectorContext = m_inspectorContextMap.get(inspector);
            return inspectorContext.extension;
        }
    }

    return nullptr;
}

HashSet<Ref<WebProcessProxy>> WebExtensionContext::processes(const API::InspectorExtension& inspectorExtension) const
{
    ASSERT(isLoaded());
    ASSERT(protect(extension())->hasInspectorBackgroundPage());

    HashSet<Ref<WebProcessProxy>> result;

    RefPtr inspectorProxy = inspector(inspectorExtension);
    if (!inspectorProxy)
        return result;

    ASSERT(m_inspectorContextMap.contains(*inspectorProxy));

    const auto& inspectorContext = m_inspectorContextMap.get(*inspectorProxy);
    if (auto *backgroundWebView = inspectorContext.backgroundWebView.get()) {
        Ref backgroundPage = *backgroundWebView._page;
        backgroundPage->forEachWebContentProcess([&](auto& webProcess, auto) {
            result.addVoid(webProcess);
        });
    }

    if (RefPtr inspectorFrontendPage = inspectorProxy->inspectorPage()) {
        inspectorFrontendPage->forEachWebContentProcess([&](auto& webProcess, auto) {
            result.addVoid(webProcess);
        });
    }

    return result;
}

bool WebExtensionContext::isInspectorBackgroundPage(WKWebView *webView) const
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return false;

    for (auto entry : m_inspectorContextMap) {
        if (webView == entry.value.backgroundWebView)
            return true;
    }

    return false;
}

bool WebExtensionContext::isDevToolsMessageAllowed(IPC::Decoder& message)
{
    return isLoadedAndPrivilegedMessage(message) && protect(extension())->hasInspectorBackgroundPage();
}

void WebExtensionContext::loadInspectorBackgroundPagesDuringLoad()
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    for (auto [inspector, tab] : openInspectors())
        loadInspectorBackgroundPage(Ref { inspector }, *tab);
}

void WebExtensionContext::unloadInspectorBackgroundPages()
{
    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    for (auto [inspector, tab] : loadedInspectors())
        unloadInspectorBackgroundPage(inspector);
}

void WebExtensionContext::loadInspectorBackgroundPagesForPrivateBrowsing()
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    auto predicate = [](WebExtensionTab& tab, WebInspectorUIProxy&) -> bool {
        return tab.isPrivate();
    };

    for (auto [inspector, tab] : openInspectors(WTF::move(predicate)))
        loadInspectorBackgroundPage(inspector, *tab);
}

void WebExtensionContext::unloadInspectorBackgroundPagesForPrivateBrowsing()
{
    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    for (auto [inspector, tab] : loadedInspectors()) {
        if (!tab || !tab->isPrivate())
            continue;

        unloadInspectorBackgroundPage(inspector);
    }
}

void WebExtensionContext::loadInspectorBackgroundPage(WebInspectorUIProxy& inspector, WebExtensionTab& tab)
{
    ASSERT(isLoaded());
    ASSERT(protect(extension())->hasInspectorBackgroundPage());

    ASSERT(!m_inspectorContextMap.contains(inspector));
    if (m_inspectorContextMap.contains(inspector))
        return;

    class InspectorExtensionClient : public API::InspectorExtensionClient {
        IGNORE_CLANG_WARNINGS_BEGIN("unused-local-typedef")
        WTF_MAKE_TZONE_ALLOCATED_INLINE(InspectorExtensionClient);
        IGNORE_CLANG_WARNINGS_END
    public:
        explicit InspectorExtensionClient(API::InspectorExtension& inspectorExtension, WebExtensionContext& extensionContext)
            : m_inspectorExtension(inspectorExtension)
            , m_extensionContext(extensionContext)
        {
        }

    private:
        void didShowExtensionTab(const Inspector::ExtensionTabID& identifier, WebCore::FrameIdentifier frameIdentifier) override
        {
            if (RefPtr extensionContext = m_extensionContext.get())
                extensionContext->didShowInspectorExtensionPanel(Ref { m_inspectorExtension }, identifier, frameIdentifier);
        }

        void didHideExtensionTab(const Inspector::ExtensionTabID& identifier) override
        {
            if (RefPtr extensionContext = m_extensionContext.get())
                extensionContext->didHideInspectorExtensionPanel(Ref { m_inspectorExtension }, identifier);
        }

        void inspectedPageDidNavigate(const WTF::URL& url) override
        {
            if (RefPtr extensionContext = m_extensionContext.get())
                extensionContext->inspectedPageDidNavigate(Ref { m_inspectorExtension }, url);
        }

        void effectiveAppearanceDidChange(Inspector::ExtensionAppearance appearance) override
        {
            if (RefPtr extensionContext = m_extensionContext.get())
                extensionContext->inspectorEffectiveAppearanceDidChange(Ref { m_inspectorExtension }, appearance);
        }

        const WeakRef<API::InspectorExtension> m_inspectorExtension;
        WeakPtr<WebExtensionContext> m_extensionContext;
    };

    protect(inspector.extensionController())->registerExtension(uniqueIdentifier(), uniqueIdentifier(), protect(extension())->displayName(), [this, protectedThis = Ref { *this }, inspector = Ref { inspector }, tab = Ref { tab }](std::expected<Ref<API::InspectorExtension>, Inspector::ExtensionError> result) {
        if (!result) {
            RELEASE_LOG_ERROR(Extensions, "Failed to register Inspector extension (error %{public}hhu)", std::to_underlying(result.error()));
            return;
        }

        auto *inspectorWebView = protect(inspector->inspectorPage())->cocoaView().get();
        auto *configuration = webViewConfiguration(WebViewPurpose::Inspector);

        bool siteIsolationEnabled = configuration.siteIsolationEnabled;
        if (!siteIsolationEnabled) {
            // The devtools_page needs to load in the Inspector's process instead of the extension's web process.
            // Force this by relating the web view to the Inspector's web view and sharing the same process pool and data store.
            ALLOW_DEPRECATED_DECLARATIONS_BEGIN
            configuration._relatedWebView = inspectorWebView;
            ALLOW_DEPRECATED_DECLARATIONS_END

            auto *inspectorWebViewConfiguration = inspectorWebView.configuration;
            ALLOW_DEPRECATED_DECLARATIONS_BEGIN
            configuration.processPool = inspectorWebViewConfiguration.processPool;
            ALLOW_DEPRECATED_DECLARATIONS_END
            configuration.websiteDataStore = inspectorWebViewConfiguration.websiteDataStore;
            configuration._processDisplayName = inspectorWebViewConfiguration._processDisplayName;
        }

        auto *inspectorBackgroundWebView = [[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration];
        inspectorBackgroundWebView.UIDelegate = m_delegate.get();
        inspectorBackgroundWebView.navigationDelegate = m_delegate.get();
        inspectorBackgroundWebView.inspectable = m_inspectable;

        if (!siteIsolationEnabled) {
            // In order for new web view to use the same process as _relatedWebView we need to force it here. Otherwise a process swap
            // will happen because the Inspector URL scheme and Web Extension scheme don't match.
            inspectorBackgroundWebView._page->setAlwaysUseRelatedPageProcess();
        }

        Ref inspectorExtension = result.value();
        inspectorExtension->setClient(makeUniqueRef<InspectorExtensionClient>(inspectorExtension, *this));

        // Use foreground activity to keep background content responsive to events. A ProcessActivityGroup
        // also covers processes the page later spreads to.
        Ref inspectorBackgroundPage = *inspectorBackgroundWebView._page;

        constexpr ASCIILiteral activityName = "Web Extension Inspector background content"_s;
        Variant<std::monostate, Ref<ProcessThrottlerActivity>, Ref<ProcessActivityGroup>> inspectorBackgroundWebViewActivity = protect(inspectorBackgroundPage->activityGroupContext())->foregroundProcessActivityGroup(activityName);

        InspectorContext inspectorContext {
            tab->identifier(),
            inspectorExtension.ptr(),
            inspectorBackgroundWebView,
            WTF::move(inspectorBackgroundWebViewActivity)
        };

        m_inspectorContextMap.set(inspector.get(), WTF::move(inspectorContext));

        RefPtr window = tab->window();
        auto windowIdentifier = window ? std::optional(window->identifier()) : std::nullopt;

        auto appearance = protect(inspector->inspectorPage())->useDarkAppearance() ? Inspector::ExtensionAppearance::Dark : Inspector::ExtensionAppearance::Light;

        Ref inspectorFrontendPage = *inspectorWebView._page;
        inspectorFrontendPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
            webProcess.send(Messages::WebExtensionContextProxy::AddInspectorPageIdentifier(pageID, tab->identifier(), windowIdentifier), identifier());
        });

        inspectorBackgroundPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
            webProcess.send(Messages::WebExtensionContextProxy::AddInspectorBackgroundPageIdentifier(pageID, tab->identifier(), windowIdentifier), identifier());
        });

        sendToProcesses(processes(inspectorExtension.get()), Messages::WebExtensionContextProxy::DispatchDevToolsPanelsThemeChangedEvent(appearance));

        [inspectorBackgroundWebView loadRequest:[NSURLRequest requestWithURL:inspectorBackgroundPageURL().createNSURL().get()]];
    });
}

void WebExtensionContext::unloadInspectorBackgroundPage(WebInspectorUIProxy& inspector)
{
    ASSERT(m_inspectorContextMap.contains(inspector));

    auto inspectorContext = m_inspectorContextMap.take(inspector);
    [inspectorContext.backgroundWebView _close];

    protect(inspector.extensionController())->unregisterExtension(uniqueIdentifier(), [](std::expected<void, Inspector::ExtensionError> result) {
        if (!result)
            RELEASE_LOG_ERROR(Extensions, "Failed to unregister Inspector extension (error %{public}hhu)", std::to_underlying(result.error()));
    });
}

void WebExtensionContext::inspectorWillOpen(WebInspectorUIProxy& inspector, WebPageProxy& inspectedPage)
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    RefPtr tab = getTab(inspectedPage.identifier());
    if (!tab)
        return;

    loadInspectorBackgroundPage(inspector, *tab);
}

void WebExtensionContext::inspectorWillClose(WebInspectorUIProxy& inspector, WebPageProxy& inspectedPage)
{
    ASSERT(isLoaded());

    if (!protect(extension())->hasInspectorBackgroundPage())
        return;

    unloadInspectorBackgroundPage(inspector);
}

void WebExtensionContext::didShowInspectorExtensionPanel(API::InspectorExtension& inspectorExtension, const Inspector::ExtensionTabID& identifier, WebCore::FrameIdentifier frameIdentifier) const
{
    sendToProcesses(processes(inspectorExtension), Messages::WebExtensionContextProxy::DispatchDevToolsExtensionPanelShownEvent(identifier, frameIdentifier));
}

void WebExtensionContext::didHideInspectorExtensionPanel(API::InspectorExtension& inspectorExtension, const Inspector::ExtensionTabID& identifier) const
{
    sendToProcesses(processes(inspectorExtension), Messages::WebExtensionContextProxy::DispatchDevToolsExtensionPanelHiddenEvent(identifier));
}

void WebExtensionContext::inspectedPageDidNavigate(API::InspectorExtension& inspectorExtension, const URL& url)
{
    if (!hasPermission(url))
        return;

    sendToProcesses(processes(inspectorExtension), Messages::WebExtensionContextProxy::DispatchDevToolsNetworkNavigatedEvent(url));
}

void WebExtensionContext::inspectorEffectiveAppearanceDidChange(API::InspectorExtension& inspectorExtension, Inspector::ExtensionAppearance appearance)
{
    sendToProcesses(processes(inspectorExtension), Messages::WebExtensionContextProxy::DispatchDevToolsPanelsThemeChangedEvent(appearance));
}
#endif // ENABLE(INSPECTOR_EXTENSIONS)

void WebExtensionContext::unloadDeclarativeNetRequestState()
{
    removeDeclarativeNetRequestRules();

    m_sessionRulesIDs.clear();
    m_dynamicRulesIDs.clear();
    m_matchedRules.clear();
    m_enabledStaticRulesetIDs.clear();

    m_declarativeNetRequestDynamicRulesStore = nullptr;
    m_declarativeNetRequestSessionRulesStore = nullptr;
}

String WebExtensionContext::declarativeNetRequestContentRuleListFilePath()
{
    if (!m_declarativeNetRequestContentRuleListFilePath.isEmpty())
        return m_declarativeNetRequestContentRuleListFilePath;

    auto directoryPath = storageIsPersistent() ? storageDirectory() : String(FileSystem::createTemporaryDirectory(@"DeclarativeNetRequest"));
    m_declarativeNetRequestContentRuleListFilePath = FileSystem::pathByAppendingComponent(directoryPath, "DeclarativeNetRequestContentRuleList.data"_s);

    return m_declarativeNetRequestContentRuleListFilePath;
}

void WebExtensionContext::removeDeclarativeNetRequestRules()
{
    if (!isLoaded())
        return;

    // Use all user content controllers in case the extension was briefly allowed in private browsing
    // and content was injected into any of those content controllers.
    for (Ref userContentController : extensionController()->allUserContentControllers())
        userContentController->removeContentRuleList(uniqueIdentifier());
}

static NSString *computeStringHashForContentBlockerRules(NSString *rules)
{
    SHA1 sha1;
    sha1.addUTF8Bytes(rules);

    SHA1::Digest digest;
    sha1.computeHash(digest);

    RetainPtr hashAsString = SHA1::hexDigest(digest).createNSString();
    return [hashAsString stringByAppendingString:[NSString stringWithFormat:@"-%zu", currentDeclarativeNetRequestRuleTranslatorVersion]];
}

void WebExtensionContext::compileDeclarativeNetRequestRules(NSDictionary *rulesData, CompletionHandler<void(bool)>&& completionHandler)
{
    dispatch_async(globalDispatchQueueSingleton(DISPATCH_QUEUE_PRIORITY_HIGH, 0), makeBlockPtr([this, protectedThis = Ref { *this }, rulesData = RetainPtr { rulesData }, completionHandler = WTF::move(completionHandler)]() mutable {
        NSArray<NSString *> *jsonDeserializationErrorStrings;
        auto *allJSONObjects = [_WKWebExtensionDeclarativeNetRequestTranslator jsonObjectsFromData:rulesData.get() errorStrings:&jsonDeserializationErrorStrings];

        NSArray<NSString *> *parsingErrorStrings;
        auto *allConvertedRules = [_WKWebExtensionDeclarativeNetRequestTranslator translateRules:allJSONObjects errorStrings:&parsingErrorStrings];

        NSArray<NSString *> *errorStringsToRecord = jsonDeserializationErrorStrings;
#if ENABLE(DNR_ON_RULE_MATCHED_DEBUG)
        errorStringsToRecord = [errorStringsToRecord arrayByAddingObjectsFromArray:parsingErrorStrings];
#endif

        if (errorStringsToRecord.count) {
            dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }, errorStringsToRecord = RetainPtr { errorStringsToRecord }] {
                RefPtr extension = m_extension;
                for (NSString *errorString in errorStringsToRecord.get())
                    recordError(extension->createError(WebExtension::Error::InvalidDeclarativeNetRequest, errorString));
            }).get());
        }

        auto *webKitRules = encodeJSONString(allConvertedRules, JSONOptions::FragmentsAllowed);
        if (!webKitRules) {
            dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([completionHandler = WTF::move(completionHandler)]() mutable {
                completionHandler(false);
            }).get());
            return;
        }

        RetainPtr hashOfWebKitRules = computeStringHashForContentBlockerRules(webKitRules);

        dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), hashOfWebKitRules = WTF::move(hashOfWebKitRules), webKitRules = String { webKitRules }] mutable {
            API::ContentRuleListStore::defaultStoreSingleton().lookupContentRuleListFile(declarativeNetRequestContentRuleListFilePath(), String { uniqueIdentifier() }, WebCore::ContentExtensions::CSSSelectorsAllowed::No, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), hashOfWebKitRules = WTF::move(hashOfWebKitRules), webKitRules](RefPtr<API::ContentRuleList> foundRuleList, std::error_code) mutable {
                // The extension could have been unloaded before this was called.
                if (!isLoaded()) {
                    completionHandler(false);
                    return;
                }

                if (foundRuleList) {
                    RetainPtr previouslyLoadedHash = objectForKey<NSString>(m_state, lastLoadedDeclarativeNetRequestHashStateKey);
                    if ([previouslyLoadedHash isEqualToString:hashOfWebKitRules.get()]) {
                        // The permission could have been removed while the rules were loading.
                        if (hasDeclarativeNetRequestPermission()) {
                            for (Ref userContentController : userContentControllers())
                                userContentController->addContentRuleList(*foundRuleList, m_baseURL);
                        }

                        completionHandler(true);
                        return;
                    }
                }

                API::ContentRuleListStore::defaultStoreSingleton().compileContentRuleListFile(declarativeNetRequestContentRuleListFilePath(), String { uniqueIdentifier() }, String(webKitRules), WebCore::ContentExtensions::CSSSelectorsAllowed::No, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), hashOfWebKitRules](RefPtr<API::ContentRuleList> ruleList, std::error_code error) mutable {
                    if (error) {
                        RELEASE_LOG_ERROR(Extensions, "Error compiling declarativeNetRequest rules: %{public}s", error.message().c_str());
                        completionHandler(false);
                        return;
                    }

                    // The extension could have been unloaded before this was called.
                    if (!isLoaded()) {
                        completionHandler(false);
                        return;
                    }

                    [m_state setObject:hashOfWebKitRules.get() forKey:lastLoadedDeclarativeNetRequestHashStateKey];
                    writeStateToStorage();

                    if (hasDeclarativeNetRequestPermission()) {
                        for (Ref userContentController : userContentControllers())
                            userContentController->addContentRuleList(*ruleList, m_baseURL);
                    }

                    completionHandler(true);
                });
            });
        }).get());
    }).get());
}

void WebExtensionContext::loadDeclarativeNetRequestRules(CompletionHandler<void(bool)>&& completionHandler)
{
    if (!hasDeclarativeNetRequestPermission()) {
        completionHandler(false);
        return;
    }

    auto *allJSONData = [NSMutableDictionary dictionary];

    auto applyDeclarativeNetRequestRules = [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), allJSONData = RetainPtr { allJSONData }] () mutable {
        if (!allJSONData.get().allKeys.count) {
            removeDeclarativeNetRequestRules();
            API::ContentRuleListStore::defaultStoreSingleton().removeContentRuleListFile(declarativeNetRequestContentRuleListFilePath(), [completionHandler = WTF::move(completionHandler)](std::error_code error) mutable {
                completionHandler(!error);
            });
            return;
        }

        compileDeclarativeNetRequestRules(allJSONData.get(), WTF::move(completionHandler));
    };

    auto addStaticRulesets = [this, protectedThis = Ref { *this }, applyDeclarativeNetRequestRules = WTF::move(applyDeclarativeNetRequestRules), allJSONData = RetainPtr { allJSONData }] () mutable {
        RefPtr extension = m_extension;
        for (auto& ruleset : borrow(extension->declarativeNetRequestRulesets())) {
            if (!m_enabledStaticRulesetIDs.contains(ruleset.rulesetID))
                continue;

            auto jsonDataResult = extension->resourceDataForPath(ruleset.jsonPath);
            if (!jsonDataResult) {
                recordErrorIfNeeded(jsonDataResult.error());
                continue;
            }

            Ref jsonData = jsonDataResult.value();
            allJSONData.get()[ruleset.rulesetID.createNSString().get()] = jsonData->wrapper();
        }

        applyDeclarativeNetRequestRules();
    };

    auto addDynamicAndStaticRules = [this, protectedThis = Ref { *this }, addStaticRulesets = WTF::move(addStaticRulesets), allJSONData = RetainPtr { allJSONData }] () mutable {
        declarativeNetRequestDynamicRulesStore()->getRulesWithRuleIDs({ }, [this, protectedThis = Ref { *this }, addStaticRulesets = WTF::move(addStaticRulesets), allJSONData = RetainPtr { allJSONData }](RefPtr<JSON::Array> rules, const String& errorMessage) mutable {
            if (!rules || !rules->length()) {
                m_dynamicRulesIDs.clear();
                addStaticRulesets();
                return;
            }

            NSError *serializationError;
            NSData *dynamicRulesAsData = ::WebKit::wrapper(API::Data::create(utf8Bytes(rules->toJSONString()))).autorelease();
            if (serializationError)
                RELEASE_LOG_ERROR(Extensions, "Unable to serialize dynamic declarativeNetRequest rules for extension with identifier %{private}@ with error: %{public}@", uniqueIdentifier().createNSString().get(), privacyPreservingDescription(serializationError));
            else
                allJSONData.get()[dynamicRulesetID] = dynamicRulesAsData;

            HashSet<double> dynamicRuleIDs;
            for (Ref rule : *rules)
                dynamicRuleIDs.add(*(rule->asObject()->getDouble("id"_s)));

            m_dynamicRulesIDs = WTF::move(dynamicRuleIDs);

            addStaticRulesets();
        });
    };

    declarativeNetRequestSessionRulesStore()->getRulesWithRuleIDs({ }, [this, protectedThis = Ref { *this }, addDynamicAndStaticRules = WTF::move(addDynamicAndStaticRules), allJSONData = RetainPtr { allJSONData }](RefPtr<JSON::Array> rules, const String& errorMessage) mutable {
        if (!rules || !rules->length()) {
            m_sessionRulesIDs.clear();
            addDynamicAndStaticRules();
            return;
        }

        NSError *serializationError;
        NSData *sessionRulesAsData = ::WebKit::wrapper(API::Data::create(utf8Bytes(rules->toJSONString()))).autorelease();
        if (serializationError)
            RELEASE_LOG_ERROR(Extensions, "Unable to serialize session declarativeNetRequest rules for extension with identifier %{private}@ with error: %{public}@", uniqueIdentifier().createNSString().get(), privacyPreservingDescription(serializationError));
        else
            allJSONData.get()[sessionRulesetID] = sessionRulesAsData;

        HashSet<double> sessionRuleIDs;
        for (Ref rule : *rules)
            sessionRuleIDs.add(*(rule->asObject()->getDouble("id"_s)));

        m_sessionRulesIDs = WTF::move(sessionRuleIDs);

        addDynamicAndStaticRules();
    });
}

void WebExtensionContext::loadStorageAccessLevelsFromStorage()
{
    auto *savedLevels = objectForKey<NSDictionary>(m_state.get(), storageAccessLevelsKey);
    bool legacySessionStorageAllowed = boolForKey(m_state.get(), sessionStorageAllowedInContentScriptsKey, false);

    // Remove the legacy key.
    [m_state removeObjectForKey:sessionStorageAllowedInContentScriptsKey];

    if (savedLevels) {
        for (auto dataType : allWebExtensionDataTypes()) {
            auto *accessLevelString = objectForKey<NSString>(savedLevels, toAPIString(dataType).createNSString().get());
            if (auto accessLevel = toWebExtensionStorageAccessLevel(String { accessLevelString }))
                m_storageAccessLevels.set(dataType, *accessLevel);
        }

        return;
    }

    // Migrate the existing value.
    if (legacySessionStorageAllowed) {
        m_storageAccessLevels.set(WebExtensionDataType::Session, WebExtensionStorageAccessLevel::TrustedAndUntrustedContexts);

        saveStorageAccessLevelsToStorage();
    }
}

void WebExtensionContext::saveStorageAccessLevelsToStorage()
{
    auto *savedLevels = [NSMutableDictionary dictionaryWithCapacity:m_storageAccessLevels.size()];

    for (auto [dataType, accessLevel] : m_storageAccessLevels)
        [savedLevels setObject:toAPIString(accessLevel).createNSString().get() forKey:toAPIString(dataType).createNSString().get()];

    [m_state setObject:savedLevels forKey:storageAccessLevelsKey];
    writeStateToStorage();
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
