set(_webkit_c_api_headers
    Shared/API/c/WKArray.h
    Shared/API/c/WKBase.h
    Shared/API/c/WKContextMenuItem.h
    Shared/API/c/WKContextMenuItemTypes.h
    Shared/API/c/WKData.h
    Shared/API/c/WKDeclarationSpecifiers.h
    Shared/API/c/WKDeprecated.h
    Shared/API/c/WKDiagnosticLoggingResultType.h
    Shared/API/c/WKDictionary.h
    Shared/API/c/WKErrorRef.h
    Shared/API/c/WKEvent.h
    Shared/API/c/WKFindOptions.h
    Shared/API/c/WKGeometry.h
    Shared/API/c/WKImage.h
    Shared/API/c/WKMutableArray.h
    Shared/API/c/WKMutableDictionary.h
    Shared/API/c/WKNumber.h
    Shared/API/c/WKPageLoadTypes.h
    Shared/API/c/WKPageVisibilityTypes.h
    Shared/API/c/WKPluginInformation.h
    Shared/API/c/WKSecurityOriginRef.h
    Shared/API/c/WKSerializedScriptValue.h
    Shared/API/c/WKString.h
    Shared/API/c/WKStringPrivate.h
    Shared/API/c/WKType.h
    Shared/API/c/WKURL.h
    Shared/API/c/WKURLRequest.h
    Shared/API/c/WKURLResponse.h
    Shared/API/c/WKUserContentInjectedFrames.h
    Shared/API/c/WKUserScriptInjectionTime.h

    UIProcess/API/C/WKAuthenticationChallenge.h
    UIProcess/API/C/WKAuthenticationDecisionListener.h
    UIProcess/API/C/WKBackForwardListItemRef.h
    UIProcess/API/C/WKBackForwardListRef.h
    UIProcess/API/C/WKContext.h
    UIProcess/API/C/WKContextConfigurationRef.h
    UIProcess/API/C/WKContextDownloadClient.h
    UIProcess/API/C/WKContextHistoryClient.h
    UIProcess/API/C/WKContextInjectedBundleClient.h
    UIProcess/API/C/WKContextPrivate.h
    UIProcess/API/C/WKCookieManager.h
    UIProcess/API/C/WKCredential.h
    UIProcess/API/C/WKCredentialTypes.h
    UIProcess/API/C/WKDownloadClient.h
    UIProcess/API/C/WKDownloadRef.h
    UIProcess/API/C/WKFeature.h
    UIProcess/API/C/WKFormSubmissionListener.h
    UIProcess/API/C/WKFrame.h
    UIProcess/API/C/WKFrameHandleRef.h
    UIProcess/API/C/WKFrameInfoRef.h
    UIProcess/API/C/WKFramePolicyListener.h
    UIProcess/API/C/WKGeolocationManager.h
    UIProcess/API/C/WKGeolocationPermissionRequest.h
    UIProcess/API/C/WKGeolocationPosition.h
    UIProcess/API/C/WKHTTPCookieStoreRef.h
    UIProcess/API/C/WKHitTestResultRef.h
    UIProcess/API/C/WKIconDatabase.h
    UIProcess/API/C/WKInspector.h
    UIProcess/API/C/WKJSHandleRef.h
    UIProcess/API/C/WKLayoutMode.h
    UIProcess/API/C/WKMediaKeySystemPermissionCallback.h
    UIProcess/API/C/WKMessageListener.h
    UIProcess/API/C/WKMockMediaDevice.h
    UIProcess/API/C/WKNativeEvent.h
    UIProcess/API/C/WKNavigationActionRef.h
    UIProcess/API/C/WKNavigationDataRef.h
    UIProcess/API/C/WKNavigationResponseRef.h
    UIProcess/API/C/WKNotification.h
    UIProcess/API/C/WKNotificationManager.h
    UIProcess/API/C/WKNotificationPermissionRequest.h
    UIProcess/API/C/WKNotificationProvider.h
    UIProcess/API/C/WKOpenPanelParametersRef.h
    UIProcess/API/C/WKOpenPanelResultListener.h
    UIProcess/API/C/WKPage.h
    UIProcess/API/C/WKPageConfigurationRef.h
    UIProcess/API/C/WKPageContextMenuClient.h
    UIProcess/API/C/WKPageDiagnosticLoggingClient.h
    UIProcess/API/C/WKPageFindClient.h
    UIProcess/API/C/WKPageFindMatchesClient.h
    UIProcess/API/C/WKPageFormClient.h
    UIProcess/API/C/WKPageFullScreenClient.h
    UIProcess/API/C/WKPageInjectedBundleClient.h
    UIProcess/API/C/WKPageLoaderClient.h
    UIProcess/API/C/WKPageNavigationClient.h
    UIProcess/API/C/WKPagePolicyClient.h
    UIProcess/API/C/WKPagePrivate.h
    UIProcess/API/C/WKPageRenderingProgressEvents.h
    UIProcess/API/C/WKPageResourceLoadClient.h
    UIProcess/API/C/WKPageStateClient.h
    UIProcess/API/C/WKPageUIClient.h
    UIProcess/API/C/WKPluginLoadPolicy.h
    UIProcess/API/C/WKPreferencesRef.h
    UIProcess/API/C/WKPreferencesRefPrivate.h
    UIProcess/API/C/WKProcessTerminationReason.h
    UIProcess/API/C/WKProtectionSpace.h
    UIProcess/API/C/WKProtectionSpaceTypes.h
    UIProcess/API/C/WKQueryPermissionResultCallback.h
    UIProcess/API/C/WKResourceCacheManager.h
    UIProcess/API/C/WKScriptMessageRef.h
    UIProcess/API/C/WKSessionStateRef.h
    UIProcess/API/C/WKTestingSupport.h
    UIProcess/API/C/WKTextChecker.h
    UIProcess/API/C/WKUserContentControllerRef.h
    UIProcess/API/C/WKUserContentExtensionStoreRef.h
    UIProcess/API/C/WKUserMediaPermissionRequest.h
    UIProcess/API/C/WKUserScriptRef.h
    UIProcess/API/C/WKWebsiteDataStoreConfigurationRef.h
    UIProcess/API/C/WKWebsiteDataStoreRef.h
    UIProcess/API/C/WKWebsitePolicies.h
    UIProcess/API/C/WebKit2_C.h

    UIProcess/API/cpp/WKCast.h
    UIProcess/API/cpp/WKRetainPtr.h

    WebProcess/InjectedBundle/API/c/WKBundle.h
    WebProcess/InjectedBundle/API/c/WKBundleDOMWindowExtension.h
    WebProcess/InjectedBundle/API/c/WKBundleFrame.h
    WebProcess/InjectedBundle/API/c/WKBundleFramePrivate.h
    WebProcess/InjectedBundle/API/c/WKBundleHitTestResult.h
    WebProcess/InjectedBundle/API/c/WKBundleInitialize.h
    WebProcess/InjectedBundle/API/c/WKBundleNavigationAction.h
    WebProcess/InjectedBundle/API/c/WKBundleNodeHandle.h
    WebProcess/InjectedBundle/API/c/WKBundleNodeHandlePrivate.h
    WebProcess/InjectedBundle/API/c/WKBundlePage.h
    WebProcess/InjectedBundle/API/c/WKBundlePageBanner.h
    WebProcess/InjectedBundle/API/c/WKBundlePageContextMenuClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePageEditorClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePageFormClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePageLoaderClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePageOverlay.h
    WebProcess/InjectedBundle/API/c/WKBundlePagePolicyClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePagePrivate.h
    WebProcess/InjectedBundle/API/c/WKBundlePageResourceLoadClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePageUIClient.h
    WebProcess/InjectedBundle/API/c/WKBundlePrivate.h
    WebProcess/InjectedBundle/API/c/WKBundleRangeHandle.h
    WebProcess/InjectedBundle/API/c/WKBundleRangeHandlePrivate.h
    WebProcess/InjectedBundle/API/c/WKBundleScriptWorld.h
)

# The low-level WebKit C API is the public API on non-Cocoa ports (Windows, PlayStation),
# but is shipped as SPI (in PrivateHeaders) on Cocoa.
if (APPLE)
    list(APPEND WebKit_PRIVATE_FRAMEWORK_HEADERS ${_webkit_c_api_headers})
else ()
    list(APPEND WebKit_PUBLIC_FRAMEWORK_HEADERS ${_webkit_c_api_headers})
endif ()
unset(_webkit_c_api_headers)

# The Cocoa Objective-C SPI (and the C API relocated above) is only installed on Cocoa.
if (APPLE)
list(APPEND WebKit_PUBLIC_FRAMEWORK_HEADERS
    Shared/API/Cocoa/WKDataDetectorTypes.h
    Shared/API/Cocoa/WKFoundation.h
    Shared/API/Cocoa/WKSecurityOrigin.h
    Shared/API/Cocoa/WebKit.apinotes
    Shared/API/Cocoa/WebKit.h

    UIProcess/API/Cocoa/NSAttributedString.h
    UIProcess/API/Cocoa/WKBackForwardList.h
    UIProcess/API/Cocoa/WKBackForwardListItem.h
    UIProcess/API/Cocoa/WKContentRuleList.h
    UIProcess/API/Cocoa/WKContentRuleListStore.h
    UIProcess/API/Cocoa/WKContentWorld.h
    UIProcess/API/Cocoa/WKContentWorldConfiguration.h
    UIProcess/API/Cocoa/WKContextMenuElementInfo.h
    UIProcess/API/Cocoa/WKDOMNodeSnapshot.h
    UIProcess/API/Cocoa/WKDownload.h
    UIProcess/API/Cocoa/WKDownloadDelegate.h
    UIProcess/API/Cocoa/WKError.h
    UIProcess/API/Cocoa/WKFindConfiguration.h
    UIProcess/API/Cocoa/WKFindResult.h
    UIProcess/API/Cocoa/WKFormInfo.h
    UIProcess/API/Cocoa/WKFrameInfo.h
    UIProcess/API/Cocoa/WKHTTPCookieStore.h
    UIProcess/API/Cocoa/WKHitTestResult.h
    UIProcess/API/Cocoa/WKImmersiveEnvironment.h
    UIProcess/API/Cocoa/WKImmersiveEnvironmentDelegate.h
    UIProcess/API/Cocoa/WKJSHandle.h
    UIProcess/API/Cocoa/WKNavigation.h
    UIProcess/API/Cocoa/WKNavigationAction.h
    UIProcess/API/Cocoa/WKNavigationDelegate.h
    UIProcess/API/Cocoa/WKNavigationResponse.h
    UIProcess/API/Cocoa/WKOpenPanelParameters.h
    UIProcess/API/Cocoa/WKPDFConfiguration.h
    UIProcess/API/Cocoa/WKPreferences.h
    UIProcess/API/Cocoa/WKPreviewActionItem.h
    UIProcess/API/Cocoa/WKPreviewActionItemIdentifiers.h
    UIProcess/API/Cocoa/WKPreviewElementInfo.h
    UIProcess/API/Cocoa/WKProcessPool.h
    UIProcess/API/Cocoa/WKScriptMessage.h
    UIProcess/API/Cocoa/WKScriptMessageHandler.h
    UIProcess/API/Cocoa/WKScriptMessageHandlerWithReply.h
    UIProcess/API/Cocoa/WKSnapshotConfiguration.h
    UIProcess/API/Cocoa/WKUIDelegate.h
    UIProcess/API/Cocoa/WKURLSchemeHandler.h
    UIProcess/API/Cocoa/WKURLSchemeTask.h
    UIProcess/API/Cocoa/WKUserContentController.h
    UIProcess/API/Cocoa/WKUserScript.h
    UIProcess/API/Cocoa/WKWebExtension.h
    UIProcess/API/Cocoa/WKWebExtensionAction.h
    UIProcess/API/Cocoa/WKWebExtensionCommand.h
    UIProcess/API/Cocoa/WKWebExtensionContext.h
    UIProcess/API/Cocoa/WKWebExtensionController.h
    UIProcess/API/Cocoa/WKWebExtensionControllerConfiguration.h
    UIProcess/API/Cocoa/WKWebExtensionControllerDelegate.h
    UIProcess/API/Cocoa/WKWebExtensionDataRecord.h
    UIProcess/API/Cocoa/WKWebExtensionDataType.h
    UIProcess/API/Cocoa/WKWebExtensionMatchPattern.h
    UIProcess/API/Cocoa/WKWebExtensionMessagePort.h
    UIProcess/API/Cocoa/WKWebExtensionPermission.h
    UIProcess/API/Cocoa/WKWebExtensionTab.h
    UIProcess/API/Cocoa/WKWebExtensionTabConfiguration.h
    UIProcess/API/Cocoa/WKWebExtensionWindow.h
    UIProcess/API/Cocoa/WKWebExtensionWindowConfiguration.h
    UIProcess/API/Cocoa/WKWebView.h
    UIProcess/API/Cocoa/WKWebViewConfiguration.h
    UIProcess/API/Cocoa/WKWebpagePreferences.h
    UIProcess/API/Cocoa/WKWebsiteDataRecord.h
    UIProcess/API/Cocoa/WKWebsiteDataStore.h
    UIProcess/API/Cocoa/WKWindowFeatures.h
    UIProcess/API/Cocoa/WebKitLegacy.h
)

list(APPEND WebKit_PRIVATE_FRAMEWORK_HEADERS
    Platform/cocoa/CocoaObjectForKeyHelpers.h
    Platform/cocoa/WKCrashReporter.h

    Platform/unix/EnvironmentUtilities.h

    Shared/WebPushDaemonConstants.h

    Shared/API/Cocoa/WKBrowsingContextHandle.h
    Shared/API/Cocoa/WKBrowsingContextHandlePrivate.h
    Shared/API/Cocoa/WKDragDestinationAction.h
    Shared/API/Cocoa/WKMain.h
    Shared/API/Cocoa/WKSecurityOriginPrivate.h
    Shared/API/Cocoa/WebKitPrivate.h
    Shared/API/Cocoa/_WKErrorRecoveryAttempting.h
    Shared/API/Cocoa/_WKFrameHandle.h
    Shared/API/Cocoa/_WKNSFileManagerExtras.h
    Shared/API/Cocoa/_WKRemoteObjectInterface.h
    Shared/API/Cocoa/_WKRemoteObjectRegistry.h
    Shared/API/Cocoa/_WKRenderingProgressEvents.h
    Shared/API/Cocoa/_WKSameDocumentNavigationType.h

    Shared/API/c/WKActionMenuItemTypes.h
    Shared/API/c/WKActionMenuTypes.h
    Shared/API/c/WKImmediateActionTypes.h
    Shared/API/c/WKUserContentURLPattern.h

    Shared/API/c/cf/WKErrorCF.h
    Shared/API/c/cf/WKStringCF.h
    Shared/API/c/cf/WKURLCF.h

    Shared/API/c/cg/WKImageCG.h

    Shared/API/c/cocoa/WKBaseMac.h
    Shared/API/c/cocoa/WKCertificateInfoMac.h
    Shared/API/c/cocoa/WKObjCTypeWrapperRef.h
    Shared/API/c/cocoa/WKURLRequestNS.h
    Shared/API/c/cocoa/WKURLResponseNS.h
    Shared/API/c/cocoa/WKWebArchiveRef.h
    Shared/API/c/cocoa/WKWebArchiveResource.h

    UIProcess/_WKWebViewPrintFormatter.h

    UIProcess/API/C/cg/WKIconDatabaseCG.h

    UIProcess/API/C/cocoa/WKContextPrivateMac.h
    UIProcess/API/C/cocoa/WKFrameMac.h
    UIProcess/API/C/cocoa/WKNotificationPrivateMac.h
    UIProcess/API/C/cocoa/WKPagePrivateMac.h
    UIProcess/API/C/mac/WKInspectorPrivateMac.h

    UIProcess/API/Cocoa/NSAttributedStringPrivate.h
    UIProcess/API/Cocoa/WKBackForwardListItemPrivate.h
    UIProcess/API/Cocoa/WKBackForwardListPrivate.h
    UIProcess/API/Cocoa/WKBrowsingContextController.h
    UIProcess/API/Cocoa/WKBrowsingContextControllerPrivate.h
    UIProcess/API/Cocoa/WKBrowsingContextGroup.h
    UIProcess/API/Cocoa/WKBrowsingContextGroupPrivate.h
    UIProcess/API/Cocoa/WKBrowsingContextHistoryDelegate.h
    UIProcess/API/Cocoa/WKBrowsingContextLoadDelegate.h
    UIProcess/API/Cocoa/WKBrowsingContextLoadDelegatePrivate.h
    UIProcess/API/Cocoa/WKBrowsingContextPolicyDelegate.h
    UIProcess/API/Cocoa/WKContentRuleListPrivate.h
    UIProcess/API/Cocoa/WKContentRuleListStorePrivate.h
    UIProcess/API/Cocoa/WKContentWorldPrivate.h
    UIProcess/API/Cocoa/WKContextMenuElementInfoPrivate.h
    UIProcess/API/Cocoa/WKDownloadDelegatePrivate.h
    UIProcess/API/Cocoa/WKErrorPrivate.h
    UIProcess/API/Cocoa/WKFrameInfoPrivate.h
    UIProcess/API/Cocoa/WKHTTPCookieStorePrivate.h
    UIProcess/API/Cocoa/WKHistoryDelegatePrivate.h
    UIProcess/API/Cocoa/WKImmersiveEnvironmentPrivate.h
    UIProcess/API/Cocoa/WKMenuItemIdentifiersPrivate.h
    UIProcess/API/Cocoa/WKNavigationActionPrivate.h
    UIProcess/API/Cocoa/WKNavigationData.h
    UIProcess/API/Cocoa/WKNavigationDelegatePrivate.h
    UIProcess/API/Cocoa/WKNavigationPrivate.h
    UIProcess/API/Cocoa/WKNavigationPrivateForTesting.h
    UIProcess/API/Cocoa/WKNavigationResponsePrivate.h
    UIProcess/API/Cocoa/WKOpenPanelParametersPrivate.h
    UIProcess/API/Cocoa/WKPreferencesPrivate.h
    UIProcess/API/Cocoa/WKProcessPoolPrivate.h
    UIProcess/API/Cocoa/WKSnapshotConfigurationPrivate.h
    UIProcess/API/Cocoa/WKUIDelegatePrivate.h
    UIProcess/API/Cocoa/WKURLSchemeTaskPrivate.h
    UIProcess/API/Cocoa/WKUserContentControllerPrivate.h
    UIProcess/API/Cocoa/WKUserScriptPrivate.h
    UIProcess/API/Cocoa/WKView.h
    UIProcess/API/Cocoa/WKViewPrivate.h
    UIProcess/API/Cocoa/WKWebArchive.h
    UIProcess/API/Cocoa/WKWebExtensionActionPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionCommandPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionContextPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionControllerConfigurationPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionControllerDelegatePrivate.h
    UIProcess/API/Cocoa/WKWebExtensionControllerPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionDataRecordPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionMatchPatternPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionMessagePortPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionPermissionPrivate.h
    UIProcess/API/Cocoa/WKWebExtensionPrivate.h
    UIProcess/API/Cocoa/WKWebViewConfigurationPrivate.h
    UIProcess/API/Cocoa/WKWebViewPrivate.h
    UIProcess/API/Cocoa/WKWebViewPrivateForTesting.h
    UIProcess/API/Cocoa/WKWebpagePreferencesPrivate.h
    UIProcess/API/Cocoa/WKWebsiteDataRecordPrivate.h
    UIProcess/API/Cocoa/WKWebsiteDataStorePrivate.h
    UIProcess/API/Cocoa/WKWindowFeaturesPrivate.h
    UIProcess/API/Cocoa/_WKActivatedElementInfo.h
    UIProcess/API/Cocoa/_WKAppHighlight.h
    UIProcess/API/Cocoa/_WKAppHighlightDelegate.h
    UIProcess/API/Cocoa/_WKApplicationManifest.h
    UIProcess/API/Cocoa/_WKArchiveConfiguration.h
    UIProcess/API/Cocoa/_WKArchiveExclusionRule.h
    UIProcess/API/Cocoa/_WKAttachment.h
    UIProcess/API/Cocoa/_WKAuthenticationExtensionsClientInputs.h
    UIProcess/API/Cocoa/_WKAuthenticationExtensionsClientOutputs.h
    UIProcess/API/Cocoa/_WKAuthenticatorAssertionResponse.h
    UIProcess/API/Cocoa/_WKAuthenticatorAttachment.h
    UIProcess/API/Cocoa/_WKAuthenticatorAttestationResponse.h
    UIProcess/API/Cocoa/_WKAuthenticatorResponse.h
    UIProcess/API/Cocoa/_WKAuthenticatorSelectionCriteria.h
    UIProcess/API/Cocoa/_WKAutomationDelegate.h
    UIProcess/API/Cocoa/_WKAutomationSession.h
    UIProcess/API/Cocoa/_WKAutomationSessionConfiguration.h
    UIProcess/API/Cocoa/_WKAutomationSessionDelegate.h
    UIProcess/API/Cocoa/_WKAutomationSessionPrivateForTesting.h
    UIProcess/API/Cocoa/_WKContentRuleListAction.h
    UIProcess/API/Cocoa/_WKContentWorldConfiguration.h
    UIProcess/API/Cocoa/_WKContextMenuElementInfo.h
    UIProcess/API/Cocoa/_WKCustomHeaderFields.h
    UIProcess/API/Cocoa/_WKDataTask.h
    UIProcess/API/Cocoa/_WKDataTaskDelegate.h
    UIProcess/API/Cocoa/_WKDiagnosticLoggingDelegate.h
    UIProcess/API/Cocoa/_WKDownload.h
    UIProcess/API/Cocoa/_WKDownloadDelegate.h
    UIProcess/API/Cocoa/_WKElementAction.h
    UIProcess/API/Cocoa/_WKExperimentalFeature.h
    UIProcess/API/Cocoa/_WKFeature.h
    UIProcess/API/Cocoa/_WKFindDelegate.h
    UIProcess/API/Cocoa/_WKFindOptions.h
    UIProcess/API/Cocoa/_WKFocusedElementInfo.h
    UIProcess/API/Cocoa/_WKFormInputSession.h
    UIProcess/API/Cocoa/_WKFrameTreeNode.h
    UIProcess/API/Cocoa/_WKFullscreenDelegate.h
    UIProcess/API/Cocoa/_WKGeolocationCoreLocationProvider.h
    UIProcess/API/Cocoa/_WKGeolocationPosition.h
    UIProcess/API/Cocoa/_WKHitTestResult.h
    UIProcess/API/Cocoa/_WKIconLoadingDelegate.h
    UIProcess/API/Cocoa/_WKInputDelegate.h
    UIProcess/API/Cocoa/_WKInspector.h
    UIProcess/API/Cocoa/_WKInspectorConfiguration.h
    UIProcess/API/Cocoa/_WKInspectorDebuggableInfo.h
    UIProcess/API/Cocoa/_WKInspectorDelegate.h
    UIProcess/API/Cocoa/_WKInspectorExtension.h
    UIProcess/API/Cocoa/_WKInspectorExtensionDelegate.h
    UIProcess/API/Cocoa/_WKInspectorExtensionHost.h
    UIProcess/API/Cocoa/_WKInspectorIBActions.h
    UIProcess/API/Cocoa/_WKInspectorPrivate.h
    UIProcess/API/Cocoa/_WKInspectorPrivateForTesting.h
    UIProcess/API/Cocoa/_WKInspectorWindow.h
    UIProcess/API/Cocoa/_WKInternalDebugFeature.h
    UIProcess/API/Cocoa/_WKJSHandle.h
    UIProcess/API/Cocoa/_WKLayoutMode.h
    UIProcess/API/Cocoa/_WKLinkIconParameters.h
    UIProcess/API/Cocoa/_WKMediaCapturePermissionPromptConfiguration.h
    UIProcess/API/Cocoa/_WKModalContainerInfo.h
    UIProcess/API/Cocoa/_WKNSStringExtras.h
    UIProcess/API/Cocoa/_WKNSURLExtras.h
    UIProcess/API/Cocoa/_WKNSWindowExtras.h
    UIProcess/API/Cocoa/_WKNotificationData.h
    UIProcess/API/Cocoa/_WKOverlayScrollbarStyle.h
    UIProcess/API/Cocoa/_WKPageLoadTiming.h
    UIProcess/API/Cocoa/_WKProcessPoolConfiguration.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialCreationOptions.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialDescriptor.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialEntity.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialParameters.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialRelyingPartyEntity.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialRequestOptions.h
    UIProcess/API/Cocoa/_WKPublicKeyCredentialUserEntity.h
    UIProcess/API/Cocoa/_WKRectEdge.h
    UIProcess/API/Cocoa/_WKRemoteWebInspectorViewController.h
    UIProcess/API/Cocoa/_WKRemoteWebInspectorViewControllerPrivate.h
    UIProcess/API/Cocoa/_WKResidentKeyRequirement.h
    UIProcess/API/Cocoa/_WKResourceLoadDelegate.h
    UIProcess/API/Cocoa/_WKResourceLoadInfo.h
    UIProcess/API/Cocoa/_WKResourceLoadStatisticsFirstParty.h
    UIProcess/API/Cocoa/_WKResourceLoadStatisticsThirdParty.h
    UIProcess/API/Cocoa/_WKSessionState.h
    UIProcess/API/Cocoa/_WKSystemPreferences.h
    UIProcess/API/Cocoa/_WKTapHandlingResult.h
    UIProcess/API/Cocoa/_WKTargetedElementInfo.h
    UIProcess/API/Cocoa/_WKTargetedElementRequest.h
    UIProcess/API/Cocoa/_WKTextExtraction.h
    UIProcess/API/Cocoa/_WKTextInputContext.h
    UIProcess/API/Cocoa/_WKTextManipulationConfiguration.h
    UIProcess/API/Cocoa/_WKTextManipulationDelegate.h
    UIProcess/API/Cocoa/_WKTextManipulationExclusionRule.h
    UIProcess/API/Cocoa/_WKTextManipulationItem.h
    UIProcess/API/Cocoa/_WKTextManipulationToken.h
    UIProcess/API/Cocoa/_WKTextPreview.h
    UIProcess/API/Cocoa/_WKTextRun.h
    UIProcess/API/Cocoa/_WKThumbnailView.h
    UIProcess/API/Cocoa/_WKTouchEventGenerator.h
    UIProcess/API/Cocoa/_WKTranslationDelegate.h
    UIProcess/API/Cocoa/_WKUserContentExtensionStore.h
    UIProcess/API/Cocoa/_WKUserContentExtensionStorePrivate.h
    UIProcess/API/Cocoa/_WKUserContentFilter.h
    UIProcess/API/Cocoa/_WKUserContentFilterPrivate.h
    UIProcess/API/Cocoa/_WKUserContentWorld.h
    UIProcess/API/Cocoa/_WKUserInitiatedAction.h
    UIProcess/API/Cocoa/_WKUserStyleSheet.h
    UIProcess/API/Cocoa/_WKUserVerificationRequirement.h
    UIProcess/API/Cocoa/_WKViewportFitEdges.h
    UIProcess/API/Cocoa/_WKVisitedLinkStore.h
    UIProcess/API/Cocoa/_WKWebAuthenticationAssertionResponse.h
    UIProcess/API/Cocoa/_WKWebAuthenticationPanel.h
    UIProcess/API/Cocoa/_WKWebAuthenticationPanelForTesting.h
    UIProcess/API/Cocoa/_WKWebExtension.h
    UIProcess/API/Cocoa/_WKWebExtensionAction.h
    UIProcess/API/Cocoa/_WKWebExtensionBookmarkConfiguration.h
    UIProcess/API/Cocoa/_WKWebExtensionBookmarks.h
    UIProcess/API/Cocoa/_WKWebExtensionCommand.h
    UIProcess/API/Cocoa/_WKWebExtensionCommandPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionContext.h
    UIProcess/API/Cocoa/_WKWebExtensionContextPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionController.h
    UIProcess/API/Cocoa/_WKWebExtensionControllerConfiguration.h
    UIProcess/API/Cocoa/_WKWebExtensionControllerConfigurationPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionControllerPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionDataRecord.h
    UIProcess/API/Cocoa/_WKWebExtensionDataType.h
    UIProcess/API/Cocoa/_WKWebExtensionMatchPattern.h
    UIProcess/API/Cocoa/_WKWebExtensionMatchPatternPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionMessagePort.h
    UIProcess/API/Cocoa/_WKWebExtensionMessagePortPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionNotification.h
    UIProcess/API/Cocoa/_WKWebExtensionPrivate.h
    UIProcess/API/Cocoa/_WKWebExtensionSidebar.h
    UIProcess/API/Cocoa/_WKWebExtensionTab.h
    UIProcess/API/Cocoa/_WKWebExtensionTabCreationOptions.h
    UIProcess/API/Cocoa/_WKWebExtensionWindow.h
    UIProcess/API/Cocoa/_WKWebExtensionWindowCreationOptions.h
    UIProcess/API/Cocoa/_WKWebPushAction.h
    UIProcess/API/Cocoa/_WKWebPushDaemonConnection.h
    UIProcess/API/Cocoa/_WKWebPushMessage.h
    UIProcess/API/Cocoa/_WKWebPushSubscriptionData.h
    UIProcess/API/Cocoa/_WKWebsiteDataSize.h
    UIProcess/API/Cocoa/_WKWebsiteDataStoreConfiguration.h
    UIProcess/API/Cocoa/_WKWebsiteDataStoreDelegate.h

    UIProcess/API/ios/WKWebViewPrivateForTestingIOS.h

    UIProcess/API/mac/WKWebViewPrivateForTestingMac.h

    UIProcess/Cocoa/PreferenceObserver.h
    UIProcess/Cocoa/_WKCaptionStyleMenuController.h

    UIProcess/Cocoa/SOAuthorization/SOAuthorizationNSURLExtras.h

    UIProcess/Extensions/Cocoa/_WKWebExtensionDeclarativeNetRequestRule.h
    UIProcess/Extensions/Cocoa/_WKWebExtensionDeclarativeNetRequestTranslator.h

    UIProcess/ios/fullscreen/FullscreenTouchSecheuristic.h
    UIProcess/ios/fullscreen/FullscreenTouchSecheuristicParameters.h

    WebProcess/API/Cocoa/WKWebProcess.h

    WebProcess/Extensions/Cocoa/_WKWebExtensionWebNavigationURLFilter.h
    WebProcess/Extensions/Cocoa/_WKWebExtensionWebRequestFilter.h

    WebProcess/InjectedBundle/API/Cocoa/WKDOMDocument.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMElement.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMNode.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMNodePrivate.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMRange.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMRangePrivate.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMText.h
    WebProcess/InjectedBundle/API/Cocoa/WKDOMTextIterator.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugIn.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInBrowserContextController.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInBrowserContextControllerPrivate.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInCSSStyleDeclarationHandle.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInEditingDelegate.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInFrame.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInFramePrivate.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInHitTestResult.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInLoadDelegate.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInNodeHandle.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInPageGroup.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInPrivate.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInRangeHandle.h
    WebProcess/InjectedBundle/API/Cocoa/WKWebProcessPlugInScriptWorld.h

    WebProcess/InjectedBundle/API/c/cocoa/WKBundleMac.h
    WebProcess/InjectedBundle/API/c/cocoa/WKBundlePageMac.h
    WebProcess/InjectedBundle/API/c/mac/WKBundlePageBannerMac.h
)
endif ()

# FIXME: Eventually add all non-installed headers to this list, so that the
# per-directory -I paths can be removed.
set(WebKit_PROJECT_HEADERS
    GPUProcess/graphics/Model/Float3.h
    GPUProcess/graphics/Model/Float4x4.h
    GPUProcess/graphics/Model/ModelTypes.h

    Platform/Logging.h

    Shared/Cocoa/DigitalCredentialsRequestValidatorBridge.h
    Shared/Cocoa/SecItemRequestData.h

    UIProcess/Cocoa/WKShareSheet.h

    UIProcess/DigitalCredentials/WKDigitalCredentialsPicker.h

    UIProcess/PhoneNumberPossession/Cocoa/WKPhoneNumberPossessionPlatformManaging.h

    WebKitSwift/WebKitSwift.h

    WebKitSwift/AVKit/WKSExperienceController.h

    WebKitSwift/GroupActivities/WKGroupSession.h

    WebKitSwift/IdentityDocumentServices/WKISO18013Request.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentController.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentDelegate.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentError.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentMobileDocumentRequest.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentOpenID4VPRequest.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentRawRequest.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentRequest.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentPresentmentResponse.h
    WebKitSwift/IdentityDocumentServices/WKIdentityDocumentRawRequestValidator.h

    WebKitSwift/LinearMediaKit/WKSLinearMediaPlayer.h
    WebKitSwift/LinearMediaKit/WKSLinearMediaTypes.h

    WebKitSwift/MarketplaceKit/WKMarketplaceKit.h

    WebKitSwift/Preview/WKPreviewWindowController.h

    WebKitSwift/RealityKit/WKRKEntity.h

    WebKitSwift/StageMode/WKStageMode.h

    WebKitSwift/TextAnimation/WKSTextStyleSourceDelegate.h
    WebKitSwift/TextAnimation/WKTextAnimationManagerIOS.h

    WebKitSwift/WebXR/WKWebXRImmersiveSpaceHost.h

    WebKitSwift/WritingTools/WKIntelligenceReplacementTextEffectCoordinator.h
    WebKitSwift/WritingTools/WKIntelligenceSmartReplyTextEffectCoordinator.h
    WebKitSwift/WritingTools/WKIntelligenceTextEffectCoordinator.h

)

if (WEBKIT_SDK_IS_IOS_FAMILY)
set(_webkit_ios_headers
    Shared/Cocoa/WebKitSwiftSoftLink.h

    UIProcess/Cocoa/AppKitSoftLink.h
    UIProcess/Cocoa/AutomationClient.h
    UIProcess/Cocoa/AutomationSessionClient.h
    UIProcess/Cocoa/CSPExtensionUtilities.h
    UIProcess/Cocoa/CapturePreviewDeviceSelection.h
    UIProcess/Cocoa/CapturePreviewLevelMeterState.h
    UIProcess/Cocoa/CapturePreviewPromptModel.h
    UIProcess/Cocoa/CoreTelephonyUtilities.h
    UIProcess/Cocoa/DiagnosticLoggingClient.h
    UIProcess/Cocoa/DisplayCaptureSessionManager.h
    UIProcess/Cocoa/ExtensionCapabilityGranter.h
    UIProcess/Cocoa/FindClient.h
    UIProcess/Cocoa/FullscreenClient.h
    UIProcess/Cocoa/GlobalFindInPageState.h
    UIProcess/Cocoa/IconLoadingDelegate.h
    UIProcess/Cocoa/LegacyCustomProtocolManagerClient.h
    UIProcess/Cocoa/LegacyDownloadClient.h
    UIProcess/Cocoa/LegacyWebArchiveCallbackAggregator.h
    UIProcess/Cocoa/MediaUtilities.h
    UIProcess/Cocoa/NavigationState.h
    UIProcess/Cocoa/PageClientImplCocoa.h
    UIProcess/Cocoa/PickerDismissalReason.h
    UIProcess/Cocoa/PlatformWritingToolsUtilities.h
    UIProcess/Cocoa/PlaybackSessionManagerProxy.h
    UIProcess/Cocoa/PreferenceObserver.h
    UIProcess/Cocoa/ResourceLoadDelegate.h
    UIProcess/Cocoa/SafeBrowsingUtilities.h
    UIProcess/Cocoa/SecItemShimProxy.h
    UIProcess/Cocoa/SessionStateCoding.h
    UIProcess/Cocoa/TextCheckingController.h
    UIProcess/Cocoa/TransientZoomState.h
    UIProcess/Cocoa/UIDelegate.h
    UIProcess/Cocoa/UIRemoteObjectRegistry.h
    UIProcess/Cocoa/UIWindowScene+Extras.h
    UIProcess/Cocoa/UserMediaPermissionRequestProxyCocoa.h
    UIProcess/Cocoa/VideoPresentationManagerProxy.h
    UIProcess/Cocoa/WKCapturePreviewPrompting.h
    UIProcess/Cocoa/WKClickHighlightController.h
    UIProcess/Cocoa/WKClickHighlightView.h
    UIProcess/Cocoa/WKColorExtensionView.h
    UIProcess/Cocoa/WKContactPicker.h
    UIProcess/Cocoa/WKDeferringGestureRecognizer.h
    UIProcess/Cocoa/WKEditCommand.h
    UIProcess/Cocoa/WKFullKeyboardAccessWatcher.h
    UIProcess/Cocoa/WKPortalVolumetricGestureController.h
    UIProcess/Cocoa/WKReloadFrameErrorRecoveryAttempter.h
    UIProcess/Cocoa/WKScreenTimeConfigurationObserver.h
    UIProcess/Cocoa/WKShareSheet.h
    UIProcess/Cocoa/WKStorageAccessAlert.h
    UIProcess/Cocoa/WKTextEffectManager.h
    UIProcess/Cocoa/WKTextPlaceholder.h
    UIProcess/Cocoa/WKTextSelectionRect.h
    UIProcess/Cocoa/WKWebViewContentProvider.h
    UIProcess/Cocoa/WKWebViewContentProviderRegistry.h
    UIProcess/Cocoa/WebInspectorPreferenceObserver.h
    UIProcess/Cocoa/WebKitSwiftOverlayMacros.h
    UIProcess/Cocoa/WebPagePreferencesLockdownModeObserver.h
    UIProcess/Cocoa/WebURLSchemeHandlerCocoa.h
    UIProcess/Cocoa/XPCEventHandler.h
    UIProcess/Cocoa/_WKCaptionStyleMenuController.h
    UIProcess/Cocoa/_WKCaptionStyleMenuControllerInternal.h
    UIProcess/Cocoa/_WKWarningView.h

    UIProcess/ios/CompactContextMenuPresenter.h
    UIProcess/ios/DragDropInteractionState.h
    UIProcess/ios/GestureRecognizerConsistencyEnforcer.h
    UIProcess/ios/LayerHostingVisibilityPropagator.h
    UIProcess/ios/PageClientImplIOS.h
    UIProcess/ios/PointerTouchCompatibilitySimulator.h
    UIProcess/ios/ProcessStateMonitor.h
    UIProcess/ios/RevealFocusedElementDeferrer.h
    UIProcess/ios/ScrollPerfIntervalState.h
    UIProcess/ios/SmartMagnificationController.h
    UIProcess/ios/UIKitUtilities.h
    UIProcess/ios/WKActionSheet.h
    UIProcess/ios/WKActionSheetAssistant.h
    UIProcess/ios/WKApplicationStateTrackingView.h
    UIProcess/ios/WKBaseScrollView.h
    UIProcess/ios/WKBrowserEngineDefinitions.h
    UIProcess/ios/WKCapturePreviewViewController.h
    UIProcess/ios/WKContentView.h
    UIProcess/ios/WKContentViewInteraction.h
    UIProcess/ios/WKDragDropController.h
    UIProcess/ios/WKExtendedTextInputTraits.h
    UIProcess/ios/WKExtrinsicButton.h
    UIProcess/ios/WKFormInputSession.h
    UIProcess/ios/WKFoundTextRange.h
    UIProcess/ios/WKGeolocationProviderIOS.h
    UIProcess/ios/WKHighlightLongPressGestureRecognizer.h
    UIProcess/ios/WKImageAnalysisGestureRecognizer.h
    UIProcess/ios/WKKeyboardScrollingAnimator.h
    UIProcess/ios/WKMouseDeviceObserver.h
    UIProcess/ios/WKMouseInteraction.h
    UIProcess/ios/WKPageHostedPortalView.h
    UIProcess/ios/WKPasswordView.h
    UIProcess/ios/WKPickerPresenter.h
    UIProcess/ios/WKPointerInteractionController.h
    UIProcess/ios/WKPortalVolumetricSceneController.h
    UIProcess/ios/WKQuickboardPresenter.h
    UIProcess/ios/WKScribbleController.h
    UIProcess/ios/WKScrollView.h
    UIProcess/ios/WKScrollViewTrackingTapGestureRecognizer.h
    UIProcess/ios/WKStylusDeviceObserver.h
    UIProcess/ios/WKSyntheticFlagsChangedWebEvent.h
    UIProcess/ios/WKSyntheticTapGestureRecognizer.h
    UIProcess/ios/WKTextInteractionWrapper.h
    UIProcess/ios/WKTextRange.h
    UIProcess/ios/WKTouchActionGestureRecognizer.h
    UIProcess/ios/WKTouchEventsGestureRecognizer.h
    UIProcess/ios/WKTouchEventsGestureRecognizerTypes.h
    UIProcess/ios/WKUIScrollEdgeEffect.h
    UIProcess/ios/WKUSDPreviewView.h
    UIProcess/ios/WKVideoView.h
    UIProcess/ios/WKVisibilityPropagationView.h
    UIProcess/ios/WKVisualSearchPreviewPresenter.h
    UIProcess/ios/WKWebGeolocationPolicyDecider.h
    UIProcess/ios/WebDataListSuggestionsDropdownIOS.h
    UIProcess/ios/WebDeviceOrientationUpdateProviderProxy.h
    UIProcess/ios/_WKCaptionStyleMenuControllerAVKit.h

    UIProcess/ios/forms/WKAirPlayRoutePicker.h
    UIProcess/ios/forms/WKDatePickerPopoverController.h
    UIProcess/ios/forms/WKDatePickerViewController.h
    UIProcess/ios/forms/WKDateTimeInputControl.h
    UIProcess/ios/forms/WKFileUploadPanel.h
    UIProcess/ios/forms/WKFocusedFormControlView.h
    UIProcess/ios/forms/WKFormAccessoryView.h
    UIProcess/ios/forms/WKFormColorControl.h
    UIProcess/ios/forms/WKFormPeripheral.h
    UIProcess/ios/forms/WKFormPeripheralBase.h
    UIProcess/ios/forms/WKFormPopover.h
    UIProcess/ios/forms/WKFormSelectControl.h
    UIProcess/ios/forms/WKFormSelectPicker.h
    UIProcess/ios/forms/WKFormSelectPopover.h
    UIProcess/ios/forms/WKNumberPadView.h
    UIProcess/ios/forms/WKNumberPadViewController.h
    UIProcess/ios/forms/WKQuickboardViewControllerDelegate.h
    UIProcess/ios/forms/WKSelectMenuListViewController.h
    UIProcess/ios/forms/WKTextInputListViewController.h
    UIProcess/ios/forms/WKTimePickerViewController.h
)
set(_webkit_ios_private_headers
    ${CMAKE_SOURCE_DIR}/Source/WebKitLegacy/ios/WebCoreSupport/WebSelectionRect.h
    ${CMAKE_SOURCE_DIR}/Source/WebKitLegacy/mac/Misc/WebNSURLExtras.h
    ${CMAKE_SOURCE_DIR}/Source/WebKitLegacy/mac/WebView/WebFeature.h
)
# Mac Catalyst's WebKit.framework ships the macOS headers, so the iOS ones are only the project's there.
if (WEBKIT_SDK_IS_MACCATALYST)
    list(APPEND WebKit_PROJECT_HEADERS ${_webkit_ios_headers} ${_webkit_ios_private_headers} Platform/spi/ios/UIKitSPI.h)
else ()
    list(APPEND WebKit_PRIVATE_HEADERS ${_webkit_ios_headers})
    list(APPEND WebKit_PRIVATE_FRAMEWORK_HEADERS ${_webkit_ios_private_headers})
endif ()
unset(_webkit_ios_headers)
unset(_webkit_ios_private_headers)
endif ()
