/*
 * Copyright (C) 2013-2024 Apple Inc. All rights reserved.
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

#import "config.h"
#import "APIObject.h"

#import "WKBackForwardListInternal.h"
#import "WKBackForwardListItemInternal.h"
#import "WKContentRuleListInternal.h"
#import "WKContentRuleListStoreInternal.h"
#import "WKContentWorldConfigurationInternal.h"
#import "WKContentWorldInternal.h"
#import "WKContextMenuElementInfoInternal.h"
#import "WKDOMNodeSnapshotInternal.h"
#import "WKDownloadInternal.h"
#import "WKFormInfoInternal.h"
#import "WKFrameInfoInternal.h"
#import "WKHTTPCookieStoreInternal.h"
#import "WKJSHandleInternal.h"
#import "WKNSURLAuthenticationChallenge.h"
#import "WKNavigationActionInternal.h"
#import "WKNavigationDataInternal.h"
#import "WKNavigationInternal.h"
#import "WKNavigationResponseInternal.h"
#import "WKOpenPanelParametersInternal.h"
#import "WKPreferencesInternal.h"
#import "WKProcessPoolInternal.h"
#import "WKScriptMessageInternal.h"
#import "WKURLSchemeTaskInternal.h"
#import "WKUserContentControllerInternal.h"
#import "WKUserScriptInternal.h"
#import "WKWebViewConfigurationInternal.h"
#import "WKWebpagePreferencesInternal.h"
#import "WKWebsiteDataRecordInternal.h"
#import "WKWebsiteDataStoreInternal.h"
#import "WKWindowFeaturesInternal.h"
#import "_WKApplicationManifestInternal.h"
#import "_WKAttachmentInternal.h"
#import "_WKAutomationSessionInternal.h"
#import "_WKContentRuleListActionInternal.h"
#import "_WKContextMenuElementInfoInternal.h"
#import "_WKCustomHeaderFieldsInternal.h"
#import "_WKDataTaskInternal.h"
#import "_WKFeatureInternal.h"
#import "_WKFrameTreeNodeInternal.h"
#import "_WKGeolocationPositionInternal.h"
#import "_WKHitTestResultInternal.h"
#import "_WKInspectorConfigurationInternal.h"
#import "_WKInspectorDebuggableInfoInternal.h"
#import "_WKInspectorInternal.h"
#import "_WKJSHandle.h"
#import "_WKProcessPoolConfigurationInternal.h"
#import "_WKResourceLoadInfoInternal.h"
#import "_WKResourceLoadStatisticsFirstPartyInternal.h"
#import "_WKResourceLoadStatisticsThirdPartyInternal.h"
#import "_WKTargetedElementInfoInternal.h"
#import "_WKTargetedElementRequestInternal.h"
#import "_WKTextRunInternal.h"
#import "_WKUserContentWorldInternal.h"
#import "_WKUserInitiatedActionInternal.h"
#import "_WKUserStyleSheetInternal.h"
#import "_WKVisitedLinkStoreInternal.h"
#import "_WKWebAuthenticationAssertionResponseInternal.h"
#import "_WKWebAuthenticationPanelInternal.h"
#import "_WKWebPushDaemonConnectionInternal.h"
#import "_WKWebPushMessageInternal.h"
#import "_WKWebPushSubscriptionDataInternal.h"
#import "_WKWebsiteDataStoreConfigurationInternal.h"

#if ENABLE(INSPECTOR_EXTENSIONS)
#import "_WKInspectorExtensionInternal.h"
#endif

#if ENABLE(WK_WEB_EXTENSIONS)
#import "WKWebExtensionActionInternal.h"
#import "WKWebExtensionCommandInternal.h"
#import "WKWebExtensionContextInternal.h"
#import "WKWebExtensionControllerConfigurationInternal.h"
#import "WKWebExtensionControllerInternal.h"
#import "WKWebExtensionDataRecordInternal.h"
#import "WKWebExtensionInternal.h"
#import "WKWebExtensionMatchPatternInternal.h"
#import "WKWebExtensionMessagePortInternal.h"
#import "_WKWebExtensionSidebarInternal.h"
#endif

namespace API {

void* Object::newUIProcessObject(size_t size, Type type)
{
    SUPPRESS_UNRETAINED_LOCAL CFTypeRef wrapper = nullptr;

    switch (type) {
#if ENABLE(APPLICATION_MANIFEST)
    case Type::ApplicationManifest:
        static_assert(wrapperOwner(Type::ApplicationManifest) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKApplicationManifest.class);
        break;
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    case Type::Attachment:
        static_assert(wrapperOwner(Type::Attachment) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKAttachment.class);
        break;
#endif

    case Type::AuthenticationChallenge:
        static_assert(wrapperOwner(Type::AuthenticationChallenge) == WrapperOwner::UIProcess);
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        wrapper = allocateWKObject([WKNSURLAuthenticationChallenge class], size);
        ALLOW_DEPRECATED_DECLARATIONS_END
        break;

    case Type::AutomationSession:
        static_assert(wrapperOwner(Type::AutomationSession) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKAutomationSession.class);
        break;

    case Type::BackForwardList:
        static_assert(wrapperOwner(Type::BackForwardList) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKBackForwardList.class);
        break;

    case Type::BackForwardListItem:
        static_assert(wrapperOwner(Type::BackForwardListItem) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKBackForwardListItem.class);
        break;

    case Type::DebuggableInfo:
        static_assert(wrapperOwner(Type::DebuggableInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKInspectorDebuggableInfo.class);
        break;

    case Type::Preferences:
        static_assert(wrapperOwner(Type::Preferences) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKPreferences.class);
        break;

    case Type::ProcessPool:
        static_assert(wrapperOwner(Type::ProcessPool) == WrapperOwner::UIProcess);
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        wrapper = allocateWrapper(WKProcessPool.class);
        ALLOW_DEPRECATED_DECLARATIONS_END
        break;

    case Type::ProcessPoolConfiguration:
        static_assert(wrapperOwner(Type::ProcessPoolConfiguration) == WrapperOwner::UIProcess);
        ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        wrapper = allocateWrapper(_WKProcessPoolConfiguration.class);
        ALLOW_DEPRECATED_DECLARATIONS_END
        break;

    case Type::PageConfiguration:
        static_assert(wrapperOwner(Type::PageConfiguration) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebViewConfiguration.class);
        break;

    case Type::DataTask:
        static_assert(wrapperOwner(Type::DataTask) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKDataTask.class);
        break;

    case Type::Download:
        static_assert(wrapperOwner(Type::Download) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKDownload.class);
        break;

    case Type::Feature:
        static_assert(wrapperOwner(Type::Feature) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKFeature.class);
        break;

    case Type::FrameInfo:
        static_assert(wrapperOwner(Type::FrameInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKFrameInfo.class);
        break;

    case Type::FrameTreeNode:
        static_assert(wrapperOwner(Type::FrameTreeNode) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKFrameTreeNode.class);
        break;

#if PLATFORM(IOS_FAMILY)
    case Type::GeolocationPosition:
        static_assert(wrapperOwner(Type::GeolocationPosition) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKGeolocationPosition.class);
        break;
#endif

    case Type::HTTPCookieStore:
        static_assert(wrapperOwner(Type::HTTPCookieStore) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKHTTPCookieStore.class);
        break;

#if PLATFORM(MAC) || HAVE(UIKIT_WITH_MOUSE_SUPPORT)
    case Type::HitTestResult:
        static_assert(wrapperOwner(Type::HitTestResult) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKHitTestResult.class);
        break;
#endif

    case Type::Inspector:
        static_assert(wrapperOwner(Type::Inspector) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKInspector.class);
        break;

    case Type::InspectorConfiguration:
        static_assert(wrapperOwner(Type::InspectorConfiguration) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKInspectorConfiguration.class);
        break;

#if ENABLE(INSPECTOR_EXTENSIONS)
    case Type::InspectorExtension:
        static_assert(wrapperOwner(Type::InspectorExtension) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKInspectorExtension.class);
        break;
#endif

    case Type::Navigation:
        static_assert(wrapperOwner(Type::Navigation) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKNavigation.class);
        break;

    case Type::NavigationAction:
        static_assert(wrapperOwner(Type::NavigationAction) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKNavigationAction.class);
        break;

    case Type::NavigationData:
        static_assert(wrapperOwner(Type::NavigationData) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKNavigationData.class);
        break;

    case Type::NavigationResponse:
        static_assert(wrapperOwner(Type::NavigationResponse) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKNavigationResponse.class);
        break;

    case Type::OpenPanelParameters:
        static_assert(wrapperOwner(Type::OpenPanelParameters) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKOpenPanelParameters.class);
        break;

    case Type::URLSchemeTask:
        static_assert(wrapperOwner(Type::URLSchemeTask) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKURLSchemeTaskImpl.class);
        break;

    case Type::UserContentController:
        static_assert(wrapperOwner(Type::UserContentController) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKUserContentController.class);
        break;

    case Type::ContentRuleList:
        static_assert(wrapperOwner(Type::ContentRuleList) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKContentRuleList.class);
        break;

    case Type::ContentRuleListAction:
        static_assert(wrapperOwner(Type::ContentRuleListAction) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKContentRuleListAction.class);
        break;

    case Type::ContentRuleListStore:
        static_assert(wrapperOwner(Type::ContentRuleListStore) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKContentRuleListStore.class);
        break;

#if PLATFORM(IOS_FAMILY)
    case Type::ContextMenuElementInfo:
        static_assert(wrapperOwner(Type::ContextMenuElementInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKContextMenuElementInfo.class);
        break;
#endif

#if PLATFORM(MAC)
    case Type::ContextMenuElementInfoMac:
        static_assert(wrapperOwner(Type::ContextMenuElementInfoMac) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKContextMenuElementInfo.class);
        break;
#endif

    case Type::CustomHeaderFields:
        static_assert(wrapperOwner(Type::CustomHeaderFields) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKCustomHeaderFields.class);
        break;

    case Type::ResourceLoadInfo:
        static_assert(wrapperOwner(Type::ResourceLoadInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKResourceLoadInfo.class);
        break;

    case Type::ResourceLoadStatisticsFirstParty:
        static_assert(wrapperOwner(Type::ResourceLoadStatisticsFirstParty) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKResourceLoadStatisticsFirstParty.class);
        break;

    case Type::ResourceLoadStatisticsThirdParty:
        static_assert(wrapperOwner(Type::ResourceLoadStatisticsThirdParty) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKResourceLoadStatisticsThirdParty.class);
        break;

    case Type::ContentWorld:
        static_assert(wrapperOwner(Type::ContentWorld) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKContentWorld.class);
        break;

    case Type::ContentWorldConfiguration:
        static_assert(wrapperOwner(Type::ContentWorldConfiguration) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKContentWorldConfiguration.class);
        break;

    case Type::TargetedElementInfo:
        static_assert(wrapperOwner(Type::TargetedElementInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKTargetedElementInfo.class);
        break;

    case Type::TargetedElementRequest:
        static_assert(wrapperOwner(Type::TargetedElementRequest) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKTargetedElementRequest.class);
        break;

    case Type::TextRun:
        static_assert(wrapperOwner(Type::TextRun) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKTextRun.class);
        break;

    case Type::UserInitiatedAction:
        static_assert(wrapperOwner(Type::UserInitiatedAction) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKUserInitiatedAction.class);
        break;

    case Type::UserScript:
        static_assert(wrapperOwner(Type::UserScript) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKUserScript.class);
        break;

    case Type::UserStyleSheet:
        static_assert(wrapperOwner(Type::UserStyleSheet) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKUserStyleSheet.class);
        break;

    case Type::VisitedLinkStore:
        static_assert(wrapperOwner(Type::VisitedLinkStore) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKVisitedLinkStore.class);
        break;

#if ENABLE(WK_WEB_EXTENSIONS)
    case Type::WebExtension:
        static_assert(wrapperOwner(Type::WebExtension) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtension.class);
        break;

    case Type::WebExtensionContext:
        static_assert(wrapperOwner(Type::WebExtensionContext) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionContext.class);
        break;

    case Type::WebExtensionAction:
        static_assert(wrapperOwner(Type::WebExtensionAction) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionAction.class);
        break;

    case Type::WebExtensionCommand:
        static_assert(wrapperOwner(Type::WebExtensionCommand) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionCommand.class);
        break;

    case Type::WebExtensionController:
        static_assert(wrapperOwner(Type::WebExtensionController) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionController.class);
        break;

    case Type::WebExtensionControllerConfiguration:
        static_assert(wrapperOwner(Type::WebExtensionControllerConfiguration) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionControllerConfiguration.class);
        break;

    case Type::WebExtensionDataRecord:
        static_assert(wrapperOwner(Type::WebExtensionDataRecord) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionDataRecord.class);
        break;

    case Type::WebExtensionMatchPattern:
        static_assert(wrapperOwner(Type::WebExtensionMatchPattern) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionMatchPattern.class);
        break;

    case Type::WebExtensionMessagePort:
        static_assert(wrapperOwner(Type::WebExtensionMessagePort) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebExtensionMessagePort.class);
        break;

#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    case Type::WebExtensionSidebar:
        static_assert(wrapperOwner(Type::WebExtensionSidebar) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebExtensionSidebar.class);
        break;
#endif
#endif // ENABLE(WK_WEB_EXTENSIONS)

    case Type::WebPushDaemonConnection:
        static_assert(wrapperOwner(Type::WebPushDaemonConnection) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebPushDaemonConnection.class);
        break;

    case Type::WebPushMessage:
        static_assert(wrapperOwner(Type::WebPushMessage) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebPushMessage.class);
        break;

    case Type::WebPushSubscriptionData:
        static_assert(wrapperOwner(Type::WebPushSubscriptionData) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebPushSubscriptionData.class);
        break;

    case Type::WebsiteDataRecord:
        static_assert(wrapperOwner(Type::WebsiteDataRecord) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebsiteDataRecord.class);
        break;

    case Type::WebsiteDataStore:
        static_assert(wrapperOwner(Type::WebsiteDataStore) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebsiteDataStore.class);
        break;

    case Type::WebsiteDataStoreConfiguration:
        static_assert(wrapperOwner(Type::WebsiteDataStoreConfiguration) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebsiteDataStoreConfiguration.class);
        break;

    case Type::WebsitePolicies:
        static_assert(wrapperOwner(Type::WebsitePolicies) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWebpagePreferences.class);
        break;

    case Type::WindowFeatures:
        static_assert(wrapperOwner(Type::WindowFeatures) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKWindowFeatures.class);
        break;

#if ENABLE(WEB_AUTHN)
    case Type::WebAuthenticationPanel:
        static_assert(wrapperOwner(Type::WebAuthenticationPanel) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebAuthenticationPanel.class);
        break;
    case Type::WebAuthenticationAssertionResponse:
        static_assert(wrapperOwner(Type::WebAuthenticationAssertionResponse) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKWebAuthenticationAssertionResponse.class);
        break;
#endif

    case Type::ScriptMessage:
        static_assert(wrapperOwner(Type::ScriptMessage) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKScriptMessage.class);
        break;

    case Type::SerializedNode:
        static_assert(wrapperOwner(Type::SerializedNode) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKDOMNodeSnapshot.class);
        break;

    case Type::JSHandle:
        static_assert(wrapperOwner(Type::JSHandle) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(_WKJSHandle.class);
        break;

    case Type::FormInfo:
        static_assert(wrapperOwner(Type::FormInfo) == WrapperOwner::UIProcess);
        wrapper = allocateWrapper(WKFormInfo.class);
        break;

    default:
        ASSERT_NOT_REACHED();
        wrapper = allocateWKObject([WKObject class], size);
        break;
    }

    return registerWrapperUnderConstruction(wrapper);
}

} // namespace API
