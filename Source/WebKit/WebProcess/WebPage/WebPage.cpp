/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2012 Intel Corporation. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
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
#include "WebPage.h"

#include "APIArray.h"
#include "APIGeometry.h"
#include "APIInjectedBundleEditorClient.h"
#include "APIInjectedBundleFormClient.h"
#include "APIInjectedBundlePageContextMenuClient.h"
#include "APIInjectedBundlePageLoaderClient.h"
#include "APIInjectedBundlePageResourceLoadClient.h"
#include "APIInjectedBundlePageUIClient.h"
#include "Connection.h"
#include "ContentInversion.h"
#include "DragControllerAction.h"
#include "DragEventForwardingData.h"
#include "DrawingArea.h"
#include "DrawingAreaMessages.h"
#include "EditorState.h"
#include "EmulationManager.h"
#include "EventDispatcher.h"
#include "FindController.h"
#include "FocusedElementInformation.h"
#include "FormDataReference.h"
#include "FrameTreeNodeData.h"
#include "GeolocationPermissionRequestManager.h"
#include "GoToBackForwardItemParameters.h"
#include "ImageOptions.h"
#include "InjectUserScriptImmediately.h"
#include "InjectedBundle.h"
#include "InjectedBundleHitTestResult.h"
#include "InjectedBundleScriptWorld.h"
#include "JavaScriptEvaluationResultWebProcess.h"
#include "LibWebRTCCodecs.h"
#include "LibWebRTCProvider.h"
#include "LoadParameters.h"
#include "Logging.h"
#include "LoginDetectionMethod.h"
#include "MediaKeySystemPermissionRequestManager.h"
#include "MediaPlaybackState.h"
#include "MessageSenderInlines.h"
#include "NetworkConnectionToWebProcessMessages.h"
#include "NetworkInterceptionSink.h"
#include "NetworkProcessConnection.h"
#include "NodeHitTestResult.h"
#include "NotificationPermissionRequestManager.h"
#include "PageBanner.h"
#include "PageInspectorTarget.h"
#include "PageScaleFactor.h"
#include "PlaybackSessionContextIdentifier.h"
#include "PluginView.h"
#include "PolicyDecision.h"
#include "PrintInfo.h"
#include "ProvisionalFrameCreationParameters.h"
#include "RemoteRenderingBackendProxy.h"
#include "RemoteScrollingCoordinator.h"
#include "RemoteSnapshotRecorderProxy.h"
#include "RemoteWebInspectorUI.h"
#include "RemoteWebInspectorUIMessages.h"
#include "RunJavaScriptParameters.h"
#include "SessionState.h"
#include "SessionStateConversion.h"
#include "SharedBufferReference.h"
#include "TextRecognitionUpdateResult.h"
#include "UserMediaPermissionRequestManager.h"
#include "ViewGestureGeometryCollector.h"
#include "VisitedLinkTableController.h"
#include "WKBundleAPICast.h"
#include "WKRetainPtr.h"
#include "WKSharedAPICast.h"
#include "WebAlternativeTextClient.h"
#include "WebAttachmentElementClient.h"
#include "WebBackForwardListItem.h"
#include "WebBackForwardListProxy.h"
#include "WebBadgeClient.h"
#include "WebBroadcastChannelRegistry.h"
#include "WebCacheStorageProvider.h"
#include "WebChromeClient.h"
#include "WebColorChooser.h"
#include "WebContextMenu.h"
#include "WebContextMenuClient.h"
#include "WebCookieJar.h"
#include "WebCryptoClient.h"
#include "WebDataListSuggestionPicker.h"
#include "WebDatabaseProvider.h"
#include "WebDateTimeChooser.h"
#include "WebDiagnosticLoggingClient.h"
#include "WebDocumentSyncClient.h"
#include "WebDragClient.h"
#include "WebEditorClient.h"
#include "WebErrors.h"
#include "WebEventConversion.h"
#include "WebEventFactory.h"
#include "WebFoundTextRange.h"
#include "WebFoundTextRangeController.h"
#include "WebFrame.h"
#include "WebFrameMetrics.h"
#include "WebFullScreenManager.h"
#include "WebFullScreenManagerMessages.h"
#include "WebFullScreenManagerProxyMessages.h"
#include "WebGamepadProvider.h"
#include "WebGeolocationClient.h"
#include "WebHistoryItemClient.h"
#include "WebHitTestResultDataWebProcess.h"
#include "WebImage.h"
#include "WebInspectorBackend.h"
#include "WebInspectorBackendClient.h"
#include "WebInspectorBackendMessages.h"
#include "WebInspectorUI.h"
#include "WebInspectorUIMessages.h"
#include "WebKeyboardEvent.h"
#include "WebLoaderStrategy.h"
#include "WebLocalFrameLoaderClient.h"
#include "WebMediaKeyStorageManager.h"
#include "WebMediaKeySystemClient.h"
#include "WebModelPlayerProvider.h"
#include "WebMouseEvent.h"
#include "WebNotificationClient.h"
#include "WebOpenPanelResultListener.h"
#include "WebPageCreationParameters.h"
#include "WebPageGroupProxy.h"
#include "WebPageInlines.h"
#include "WebPageInternals.h"
#include "WebPageMessages.h"
#include "WebPageOverlay.h"
#include "WebPageProxyMessages.h"
#include "WebPageTesting.h"
#include "WebPaymentCoordinator.h"
#include "WebPerformanceLoggingClient.h"
#include "WebPluginInfoProvider.h"
#include "WebPopupMenu.h"
#include "WebPreferencesDefinitions.h"
#include "WebPreferencesKeys.h"
#include "WebPreferencesStore.h"
#include "WebProcess.h"
#include "WebProcessPoolMessages.h"
#include "WebProcessProxyMessages.h"
#include "WebProgressTrackerClient.h"
#include "WebRemoteFrameClient.h"
#include "WebScreenOrientationManager.h"
#include "WebServiceWorkerProvider.h"
#include "WebSocketProvider.h"
#include "WebSpeechRecognitionProvider.h"
#include "WebSpeechSynthesisClient.h"
#include "WebStorageNamespaceProvider.h"
#include "WebStorageProvider.h"
#include "WebTouchEvent.h"
#include "WebURLSchemeHandlerProxy.h"
#include "WebUndoStep.h"
#include "WebUserContentController.h"
#include "WebUserMediaClient.h"
#include "WebValidationMessageClient.h"
#include "WebWheelEvent.h"
#include "WebsiteDataStoreParameters.h"
#include "WebsitePoliciesData.h"
#include "WebsitePoliciesDataWebProcess.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSCJSValue.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/ProfilerDatabase.h>
#include <JavaScriptCore/SamplingProfiler.h>
#include <WebCore/AXObjectCache.h>
#include <WebCore/AnimationTimelinesController.h>
#include <WebCore/AppHighlight.h>
#include <WebCore/ArchiveResource.h>
#include <WebCore/AudioSession.h>
#include <WebCore/BackForwardCache.h>
#include <WebCore/BackForwardController.h>
#include <WebCore/CSSValueKeywords.h>
#include <WebCore/CachedImage.h>
#include <WebCore/CachedPage.h>
#include <WebCore/CaptionUserPreferences.h>
#include <WebCore/Chrome.h>
#include <WebCore/ColorAppearance.h>
#include <WebCore/CommonVM.h>
#include <WebCore/ContactsRequestData.h>
#include <WebCore/ContainerNodeInlines.h>
#include <WebCore/ContextMenuController.h>
#include <WebCore/CrossOriginEmbedderPolicy.h>
#include <WebCore/CrossOriginMode.h>
#include <WebCore/CrossOriginOpenerPolicy.h>
#include <WebCore/DOMPasteAccess.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/DataTransfer.h>
#include <WebCore/DefaultSizing.h>
#include <WebCore/DeprecatedGlobalSettings.h>
#include <WebCore/DisplayListRecorderImpl.h>
#include <WebCore/Document.h>
#include <WebCore/DocumentFragment.h>
#include <WebCore/DocumentFullscreen.h>
#include <WebCore/DocumentImmersive.h>
#include <WebCore/DocumentInlines.h>
#include <WebCore/DocumentLoader.h>
#include <WebCore/DocumentMarkerController.h>
#include <WebCore/DocumentMarkers.h>
#include <WebCore/DocumentPage.h>
#include <WebCore/DocumentQuirks.h>
#include <WebCore/DocumentStorageAccess.h>
#include <WebCore/DocumentSyncData.h>
#include <WebCore/DocumentView.h>
#include <WebCore/DragController.h>
#include <WebCore/DragData.h>
#include <WebCore/DragEventTargetData.h>
#include <WebCore/DrawableImage.h>
#include <WebCore/Editing.h>
#include <WebCore/Editor.h>
#include <WebCore/ElementAncestorIteratorInlines.h>
#include <WebCore/ElementChildIteratorInlines.h>
#include <WebCore/ElementTargetingController.h>
#include <WebCore/EventHandler.h>
#include <WebCore/EventNames.h>
#include <WebCore/ExceptionCode.h>
#include <WebCore/File.h>
#include <WebCore/FocusController.h>
#include <WebCore/FocusControllerTypes.h>
#include <WebCore/FocusOptions.h>
#include <WebCore/FontAttributeChanges.h>
#include <WebCore/FontAttributes.h>
#include <WebCore/FormState.h>
#include <WebCore/FragmentDirectiveParser.h>
#include <WebCore/FragmentDirectiveRangeFinder.h>
#include <WebCore/FragmentDirectiveUtilities.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/FrameInlines.h>
#include <WebCore/FrameInspectorController.h>
#include <WebCore/FrameLoadRequest.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/GeometryUtilities.h>
#include <WebCore/HTMLAttachmentElement.h>
#include <WebCore/HTMLBodyElement.h>
#include <WebCore/HTMLCanvasElement.h>
#include <WebCore/HTMLFormElement.h>
#include <WebCore/HTMLFrameOwnerElement.h>
#include <WebCore/HTMLIFrameElement.h>
#include <WebCore/HTMLImageElement.h>
#include <WebCore/HTMLInputElement.h>
#include <WebCore/HTMLModelElement.h>
#include <WebCore/HTMLObjectElement.h>
#include <WebCore/HTMLPictureElement.h>
#include <WebCore/HTMLPlugInElement.h>
#include <WebCore/HTMLSelectElement.h>
#include <WebCore/HTMLTextAreaElement.h>
#include <WebCore/HTMLTextFormControlElement.h>
#include <WebCore/HTTPParsers.h>
#include <WebCore/HTTPStatusCodes.h>
#include <WebCore/HandleUserInputEventResult.h>
#include <WebCore/Highlight.h>
#include <WebCore/HighlightRegistry.h>
#include <WebCore/HistoryController.h>
#include <WebCore/HistoryItem.h>
#include <WebCore/HitTestResult.h>
#include <WebCore/ImageAnalysisQueue.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageBufferParameters.h>
#include <WebCore/ImageOverlay.h>
#include <WebCore/InteractiveModelElementHitTestResult.h>
#include <WebCore/JSDOMExceptionHandling.h>
#include <WebCore/JSNode.h>
#include <WebCore/KeyboardEvent.h>
#include <WebCore/LegacySchemeRegistry.h>
#include <WebCore/LocalDOMWindow.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/LocalizedStrings.h>
#include <WebCore/LoginStatus.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/MediaDocument.h>
#include <WebCore/MediaPlayer.h>
#include <WebCore/MouseEvent.h>
#include <WebCore/NativeImage.h>
#include <WebCore/NavigationScheduler.h>
#include <WebCore/NotImplemented.h>
#include <WebCore/NotificationController.h>
#include <WebCore/OriginAccessPatterns.h>
#include <WebCore/Page.h>
#include <WebCore/PageColorSampler.h>
#include <WebCore/PageConfiguration.h>
#include <WebCore/PageGroup.h>
#include <WebCore/PageInspectorController.h>
#include <WebCore/PingLoader.h>
#include <WebCore/PlatformKeyboardEvent.h>
#include <WebCore/PlatformMediaSessionManager.h>
#include <WebCore/PlatformMouseEvent.h>
#include <WebCore/PlatformRenderTheme.h>
#include <WebCore/PlatformStrategies.h>
#include <WebCore/PluginDocument.h>
#include <WebCore/PointerCaptureController.h>
#include <WebCore/PopupMenuClient.h>
#include <WebCore/PrintContext.h>
#include <WebCore/PromisedAttachmentInfo.h>
#include <WebCore/Quirks.h>
#include <WebCore/Range.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/RemoteDOMWindow.h>
#include <WebCore/RemoteFrame.h>
#include <WebCore/RemoteFrameClient.h>
#include <WebCore/RemoteFrameGeometryTransformer.h>
#include <WebCore/RemoteFrameView.h>
#include <WebCore/RemoteUserInputEventData.h>
#include <WebCore/RenderImage.h>
#include <WebCore/RenderLayer.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/RenderTheme.h>
#include <WebCore/RenderTreeAsText.h>
#include <WebCore/RenderVideoInlines.h>
#include <WebCore/RenderView.h>
#include <WebCore/Report.h>
#include <WebCore/ReportingScope.h>
#include <WebCore/ResourceLoadStatistics.h>
#include <WebCore/ResourceMonitor.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/ResourceTiming.h>
#include <WebCore/ResourceTimingInformation.h>
#include <WebCore/RunJavaScriptParameters.h>
#include <WebCore/SWClientConnection.h>
#include <WebCore/ScriptController.h>
#include <WebCore/ScriptDisallowedScope.h>
#include <WebCore/ScriptExecutionContext.h>
#include <WebCore/SecurityPolicy.h>
#include <WebCore/SelectionRestorationMode.h>
#include <WebCore/SerializedScriptValue.h>
#include <WebCore/Settings.h>
#include <WebCore/ShadowRoot.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/StaticRange.h>
#include <WebCore/StorageAccessQuirks.h>
#include <WebCore/StyleProperties.h>
#include <WebCore/SubframeLoader.h>
#include <WebCore/SubresourceLoader.h>
#include <WebCore/SubstituteData.h>
#include <WebCore/SystemPreviewInfo.h>
#include <WebCore/TextExtraction.h>
#include <WebCore/TextExtractionScriptFiltering.h>
#include <WebCore/TextIterator.h>
#include <WebCore/TextManipulationController.h>
#include <WebCore/TextRecognitionOptions.h>
#include <WebCore/TranslationContextMenuInfo.h>
#include <WebCore/UserContentURLPattern.h>
#include <WebCore/UserGestureIndicator.h>
#include <WebCore/UserScript.h>
#include <WebCore/UserStyleSheet.h>
#include <WebCore/UserTypingGestureIndicator.h>
#include <WebCore/ViolationReportType.h>
#include <WebCore/VisiblePosition.h>
#include <WebCore/VisibleUnits.h>
#include <WebCore/WebKitJSHandle.h>
#include <WebCore/WritingDirection.h>
#include <WebCore/markup.h>
#include <algorithm>
#include <pal/SessionID.h>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/CoroutineUtilities.h>
#include <wtf/ProcessID.h>
#include <wtf/RunLoop.h>
#include <wtf/SaturatingArithmetic.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextStream.h>

#if ENABLE(APP_HIGHLIGHTS)
#include <WebCore/AppHighlightStorage.h>
#endif

#if ENABLE(DATA_DETECTION)
#include "DataDetectionResult.h"
#endif

#if ENABLE(MHTML)
#include <WebCore/MHTMLArchive.h>
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#include "ImmersiveElementDetails.h"
#endif

#if ENABLE(POINTER_LOCK)
#include <WebCore/PointerLockController.h>
#endif

#if PLATFORM(COCOA)
#include "DefaultWebBrowserChecks.h"
#include "FindMatchRectsCollector.h"
#include "InsertTextOptions.h"
#include "PlaybackSessionManager.h"
#include "RemoteLayerTreeDrawingArea.h"
#include "RemoteObjectRegistryMessages.h"
#include "TextAnimationController.h"
#include "TextCheckingControllerProxy.h"
#include "VideoPresentationManager.h"
#include "WKStringCF.h"
#include "WebRemoteObjectRegistry.h"
#include <WebCore/LegacyWebArchive.h>
#include <WebCore/VP9UtilitiesCocoa.h>
#include <wtf/MachSendRight.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#include <wtf/spi/darwin/SandboxSPI.h>
#endif

#if PLATFORM(GTK)
#include "WebPrintOperationGtk.h"
#include <WebCore/SelectionData.h>
#include <gtk/gtk.h>
#endif

#if PLATFORM(IOS_FAMILY)
#include "InteractionInformationAtPosition.h"
#include "InteractionInformationRequest.h"
#include "WebAutocorrectionContext.h"
#include <CoreGraphics/CoreGraphics.h>
#include <WebCore/Icon.h>
#include <pal/spi/cf/CoreTextSPI.h>
#endif

#if PLATFORM(MAC)
#include <WebCore/LocalDefaultSystemAppearance.h>
#include <pal/spi/cf/CFUtilitiesSPI.h>
#endif

#if ENABLE(DATA_DETECTION)
#include <WebCore/DataDetection.h>
#include <WebCore/DataDetectionResultsStorage.h>
#endif

#if ENABLE(MEDIA_STREAM) && USE(GSTREAMER)
#include <WebCore/MockRealtimeMediaSourceCenter.h>
#endif

#if ENABLE(WEB_AUTHN)
#include "DigitalCredentialsCoordinator.h"
#include "WebAuthenticatorCoordinator.h"
#include <WebCore/AuthenticatorCoordinator.h>
#include <WebCore/DigitalCredentialsRequestData.h>
#include <WebCore/DigitalCredentialsResponseData.h>
#include <WebCore/ExceptionData.h>
#endif // ENABLE(WEB_AUTHN)

#if ENABLE(PHONE_NUMBER_POSSESSION)
#include "WebPhoneNumberPossessionCoordinator.h"
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
#include "WebDeviceOrientationUpdateProvider.h"
#endif

#if ENABLE(GPU_PROCESS)
#include "RemoteMediaPlayerManager.h"
#if ENABLE(ENCRYPTED_MEDIA)
#include "RemoteCDMFactory.h"
#endif
#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
#include "RemoteLegacyCDMFactory.h"
#endif
#if HAVE(AVASSETREADER)
#include "RemoteImageDecoderAVFManager.h"
#endif
#endif

#if ENABLE(IMAGE_ANALYSIS)
#include <WebCore/TextRecognitionResult.h>
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
#include "RemoteMediaSessionCoordinator.h"
#include <WebCore/MediaSessionCoordinator.h>
#include <WebCore/NavigatorMediaSession.h>
#endif


#if PLATFORM(IOS) || PLATFORM(VISION)
#include "WebPreferencesDefaultValuesIOS.h"
#endif

#if ENABLE(MODEL_PROCESS)
#include "ModelProcessConnection.h"
#include "ModelProcessModelPlayerManager.h"
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include "VolumetricSceneContentContext.h"
#include <WebCore/ElementVolumetricScene.h>
#include <WebCore/ModelPlayer.h>
#endif

#if USE(SKIA)
#include <WebCore/FontRenderOptions.h>
#endif

#if USE(CG)
// FIXME: Move the CG-specific PDF painting code out of WebPage.cpp.
#include <WebCore/GraphicsContextCG.h>
#endif

#if ENABLE(LOCKDOWN_MODE_API)
#import <pal/spi/cg/CoreGraphicsSPI.h>
#endif

#if ENABLE(WK_WEB_EXTENSIONS) && PLATFORM(COCOA)
#include "WebExtensionControllerProxy.h"
#endif

#if ENABLE(WEBXR)
#include "PlatformXRSystemProxy.h"
#endif

#if ENABLE(PDF_HUD)
#include "PDFPluginBase.h"
#endif

#if HAVE(AUDIT_TOKEN)
#include "CoreIPCAuditToken.h"
#endif

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
#include "RemoteMediaSessionManager.h"
#endif

#if __has_include(<WebKitAdditions/WebPreferencesDefaultValuesAdditions.h>)
#include <WebKitAdditions/WebPreferencesDefaultValuesAdditions.h>
#endif

namespace WebKit {
using namespace WebCore;

static const Seconds pageScrollHysteresisDuration { 300_ms };
static const Seconds initialLayerVolatilityTimerInterval { 20_ms };
static const Seconds maximumLayerVolatilityTimerInterval { 2_s };

#if PLATFORM(IOS_FAMILY)
static constexpr Seconds updateFocusedElementInformationDebounceInterval { 100_ms };
static constexpr Seconds updateLayoutViewportHeightExpansionTimerInterval { 200_ms };
#endif

#define WEBPAGE_RELEASE_LOG(channel, fmt, ...) RELEASE_LOG(channel, "%p - [webPageID=%" PRIu64 "] WebPage::" fmt, this, m_identifier.toUInt64(), ##__VA_ARGS__)
#define WEBPAGE_RELEASE_LOG_FORWARDABLE(channel, fmt, ...) RELEASE_LOG_FORWARDABLE(channel, fmt, m_identifier.toUInt64(), ##__VA_ARGS__)
#define WEBPAGE_RELEASE_LOG_ERROR(channel, fmt, ...) RELEASE_LOG_ERROR(channel, "%p - [webPageID=%" PRIu64 "] WebPage::" fmt, this, m_identifier.toUInt64(), ##__VA_ARGS__)

class SendStopResponsivenessTimer {
public:
    ~SendStopResponsivenessTimer()
    {
        protect(WebProcess::singleton().parentProcessConnection())->send(Messages::WebProcessProxy::StopResponsivenessTimer(), 0);
    }
};

Ref<WebPage> WebPage::create(PageIdentifier pageID, WebPageCreationParameters&& parameters)
{
    auto mainFrameOpenerIdentifier = parameters.mainFrameOpenerIdentifier;
    String openedMainFrameName = parameters.openedMainFrameName;
    auto page = adoptRef(*new WebPage(pageID, WTF::move(parameters)));

    if (RefPtr injectedBundle = WebProcess::singleton().injectedBundle())
        injectedBundle->didCreatePage(page);

    Ref mainFrame = page->corePage()->mainFrame();
    if (mainFrame->tree().specifiedName().isNull())
        mainFrame->tree().setSpecifiedName(AtomString(openedMainFrameName));

    if (mainFrameOpenerIdentifier && !mainFrame->opener())
        page->m_unresolvedMainFrameOpenerIdentifier = mainFrameOpenerIdentifier;

    for (Ref otherCorePage : protect(page->corePage())->group().pages()) {
        if (otherCorePage.ptr() == page->corePage())
            continue;
        RefPtr otherWebPage = WebPage::fromCorePage(otherCorePage);
        if (!otherWebPage || !otherWebPage->m_unresolvedMainFrameOpenerIdentifier)
            continue;
        if (*otherWebPage->m_unresolvedMainFrameOpenerIdentifier != mainFrame->frameID())
            continue;
        protect(otherCorePage->mainFrame())->updateOpener(mainFrame.get(), Frame::NotifyUIProcess::No);
        otherWebPage->m_unresolvedMainFrameOpenerIdentifier = std::nullopt;
    }

#if HAVE(SANDBOX_STATE_FLAGS)
    setHasLaunchedWebContentProcess();
#endif

    return page;
}

void WebPage::ref() const
{
    API::ObjectImpl<API::Object::Type::BundlePage>::ref();
}

void WebPage::deref() const
{
    API::ObjectImpl<API::Object::Type::BundlePage>::deref();
}

static Vector<UserContentURLPattern> parseAndAllowAccessToCORSDisablingPatterns(const Vector<String>& input)
{
    return WTF::compactMap(input, [](auto& pattern) -> std::optional<UserContentURLPattern> {
        UserContentURLPattern parsedPattern(pattern);
        if (!parsedPattern.isValid())
            return std::nullopt;
        WebCore::OriginAccessPatternsForWebProcess::singleton().allowAccessTo(parsedPattern);
        return parsedPattern;
    });
}

static PageConfiguration::MainFrameCreationParameters mainFrameCreationParameters(Ref<WebFrame>&& mainFrameMoveIn, auto frameType, auto initialSandboxFlags, auto initialReferrerPolicy)
{
    Ref mainFrame = WTF::move(mainFrameMoveIn);
    auto invalidator = mainFrame->makeInvalidator();
    switch (frameType) {
    case Frame::FrameType::Local:
        return PageConfiguration::LocalMainFrameCreationParameters {
            { [mainFrame = WTF::move(mainFrame), invalidator = WTF::move(invalidator)] (auto& localFrame, auto& frameLoader) mutable {
                return makeUniqueRefWithoutRefCountedCheck<WebLocalFrameLoaderClient>(localFrame, frameLoader, WTF::move(mainFrame), WTF::move(invalidator));
            } },
            initialSandboxFlags,
            initialReferrerPolicy
        };
    case Frame::FrameType::Remote:
        return CompletionHandler<UniqueRef<RemoteFrameClient>(RemoteFrame&)> { [mainFrame = WTF::move(mainFrame), invalidator = WTF::move(invalidator)] (auto&) mutable {
            return makeUniqueRef<WebRemoteFrameClient>(WTF::move(mainFrame), WTF::move(invalidator));
        } };
    }
    RELEASE_ASSERT_NOT_REACHED();
}

static RefPtr<Frame> frameFromIdentifier(std::optional<FrameIdentifier> identifier)
{
    if (!identifier)
        return nullptr;
    RefPtr webFrame = WebProcess::singleton().webFrame(*identifier);
    if (!webFrame)
        return nullptr;
    return webFrame->coreFrame();
}

WebPage::WebPage(PageIdentifier pageID, WebPageCreationParameters&& parameters)
    : m_internals(makeUniqueRef<Internals>())
    , m_identifier(pageID)
#if ENABLE(WEBDRIVER_BIDI)
    , m_bidiPreloadScripts(WTF::move(parameters.bidiPreloadScripts))
#endif
    , m_viewSize(parameters.viewSize)
    , m_drawingArea(DrawingArea::create(*this, parameters))
    , m_webPageTesting(WebPageTesting::create(*this))
    , m_mainFrame(WebFrame::create(*this, parameters.mainFrameIdentifier))
    , m_pageGroup(WebProcess::singleton().webPageGroup(WTF::move(parameters.pageGroupData)))
    , m_userAgent(WTF::move(parameters.userAgent))
    , m_hasCustomUserAgent(parameters.hasCustomUserAgent)
    , m_alwaysShowsHorizontalScroller { parameters.alwaysShowsHorizontalScroller }
    , m_alwaysShowsVerticalScroller { parameters.alwaysShowsVerticalScroller }
#if !PLATFORM(COCOA)
    , m_shouldRenderDOMInGPUProcess { parameters.shouldRenderDOMInGPUProcess }
#endif
    , m_shouldSendConsoleLogsToUIProcessForTesting(parameters.shouldSendConsoleLogsToUIProcessForTesting)
#if HAVE(NSVIEW_CORNER_CONFIGURATION)
    , m_scrollbarAvoidanceCornerRadii(parameters.scrollbarAvoidanceCornerRadii)
#endif
#if ENABLE(PLATFORM_DRIVEN_TEXT_CHECKING)
    , m_textCheckingControllerProxy(makeUniqueRefWithoutRefCountedCheck<TextCheckingControllerProxy>(*this))
#endif
#if PLATFORM(COCOA) || PLATFORM(GTK)
    , m_viewGestureGeometryCollector(ViewGestureGeometryCollector::create(*this))
#elif PLATFORM(GTK)
    , m_accessibilityObject(nullptr)
#endif
#if USE(GRAPHICS_LAYER_TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)
    , m_nativeWindowHandle(parameters.nativeWindowHandle)
#endif
    , m_setCanStartMediaTimer(RunLoop::mainSingleton(), "WebPage::SetCanStartMediaTimer"_s, this, &WebPage::setCanStartMediaTimerFired)
#if ENABLE(CONTEXT_MENUS)
    , m_contextMenuClient(makeUnique<API::InjectedBundle::PageContextMenuClient>())
#endif
    , m_editorClient { makeUnique<API::InjectedBundle::EditorClient>() }
    , m_formClient(makeUnique<API::InjectedBundle::FormClient>())
    , m_loaderClient(makeUnique<API::InjectedBundle::PageLoaderClient>())
    , m_resourceLoadClient(makeUnique<API::InjectedBundle::ResourceLoadClient>())
    , m_uiClient(makeUnique<API::InjectedBundle::PageUIClient>())
#if PLATFORM(COCOA)
    , m_findMatchRectsCollector { makeUniqueRef<FindMatchRectsCollector>(*this) }
#endif
    , m_findController(makeUniqueRef<FindController>(this))
    , m_foundTextRangeController(makeUniqueRef<WebFoundTextRangeController>(*this))
    , m_userContentController(WebUserContentController::getOrCreate(WTF::move(parameters.userContentControllerParameters)))
    , m_screenOrientationManager(makeUniqueRefWithoutRefCountedCheck<WebScreenOrientationManager>(*this))
#if ENABLE(GEOLOCATION)
    , m_geolocationPermissionRequestManager(makeUniqueRefWithoutRefCountedCheck<GeolocationPermissionRequestManager>(*this))
#endif
#if ENABLE(MEDIA_STREAM)
    , m_userMediaPermissionRequestManager { makeUniqueRefWithoutRefCountedCheck<UserMediaPermissionRequestManager>(*this) }
#endif
#if ENABLE(ENCRYPTED_MEDIA)
    , m_mediaKeySystemPermissionRequestManager { makeUniqueRefWithoutRefCountedCheck<MediaKeySystemPermissionRequestManager>(*this) }
#endif
    , m_pageScrolledHysteresis([weakThis = WeakPtr { *this }](PAL::HysteresisState state) {
        if (RefPtr protectedThis = weakThis; protectedThis && state == PAL::HysteresisState::Stopped)
            protectedThis->pageStoppedScrolling();
    }, pageScrollHysteresisDuration)
    , m_canRunBeforeUnloadConfirmPanel(parameters.canRunBeforeUnloadConfirmPanel)
    , m_canRunModal(parameters.canRunModal)
#if HAVE(TOUCH_BAR)
    , m_requiresUserActionForEditingControlsManager(parameters.requiresUserActionForEditingControlsManager)
#endif
#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    , m_isWindowResizingEnabled(parameters.hasResizableWindows)
#endif
#if PLATFORM(MAC)
    , m_overflowHeightForTopScrollEdgeEffect(parameters.overflowHeightForTopScrollEdgeEffect)
#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    , m_fullScreenTitlebarOverlayIsDisplayed(parameters.fullScreenTitlebarOverlayIsDisplayed)
#endif
#endif
#if ENABLE(META_VIEWPORT)
    , m_forceAlwaysUserScalable(parameters.ignoresViewportScaleLimits)
#endif
#if PLATFORM(IOS_FAMILY)
    , m_screenIsBeingCaptured(parameters.isCapturingScreen)
    , m_screenSize(parameters.screenSize)
    , m_availableScreenSize(parameters.availableScreenSize)
    , m_overrideScreenSize(parameters.overrideScreenSize)
    , m_overrideAvailableScreenSize(parameters.overrideAvailableScreenSize)
    , m_deviceOrientation(parameters.deviceOrientation)
    , m_keyboardIsAttached(parameters.hardwareKeyboardState.isAttached)
    , m_updateFocusedElementInformationTimer(*this, &WebPage::updateFocusedElementInformation, updateFocusedElementInformationDebounceInterval)
#endif
    , m_layerVolatilityTimer(*this, &WebPage::layerVolatilityTimerFired)
    , m_activityState(parameters.activityState)
    , m_userInterfaceLayoutDirection(parameters.userInterfaceLayoutDirection)
    , m_overrideContentSecurityPolicy { WTF::move(parameters.overrideContentSecurityPolicy) }
    , m_cpuLimit(parameters.cpuLimit)
#if USE(WPE_RENDERER)
    , m_hostFileDescriptor(WTF::move(parameters.hostFileDescriptor))
#endif
    , m_webPageProxyIdentifier(parameters.webPageProxyIdentifier)
    , m_textAutoSizingAdjustmentTimer(*this, &WebPage::textAutoSizingAdjustmentTimerFired)
    , m_overriddenMediaType { WTF::move(parameters.overriddenMediaType) }
    , m_processDisplayName { WTF::move(parameters.processDisplayName) }
#if PLATFORM(GTK) || PLATFORM(WPE)
#if USE(GBM) || OS(ANDROID)
    , m_preferredBufferFormats(WTF::move(parameters.preferredBufferFormats))
#endif
#endif
#if ENABLE(APP_BOUND_DOMAINS)
    , m_limitsNavigationsToAppBoundDomains(parameters.limitsNavigationsToAppBoundDomains)
#endif
    , m_lastNavigationWasAppInitiated(parameters.lastNavigationWasAppInitiated)
#if PLATFORM(IOS_FAMILY)
    , m_updateLayoutViewportHeightExpansionTimer(*this, &WebPage::updateLayoutViewportHeightExpansionTimerFired, updateLayoutViewportHeightExpansionTimerInterval)
#endif
#if ENABLE(IPC_TESTING_API)
    , m_visitedLinkTableID(parameters.visitedLinkTableID)
#endif
#if ENABLE(APP_HIGHLIGHTS)
    , m_appHighlightsVisible(parameters.appHighlightsVisible)
#endif
    , m_historyItemClient(WebHistoryItemClient::create(*this))
#if ENABLE(WRITING_TOOLS)
    , m_textAnimationController(makeUniqueRef<TextAnimationController>(*this))
#endif
    , m_backgroundTextExtractionEnabled(parameters.backgroundTextExtractionEnabled)
    , m_isPopup(parameters.isPopup)
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    , m_allowsImmersiveEnvironments(parameters.allowsImmersiveEnvironments)
#endif
{
    WEBPAGE_RELEASE_LOG(Loading, "constructor:");

#if PLATFORM(COCOA)
#if HAVE(SANDBOX_STATE_FLAGS)
    auto auditToken = WebProcess::singleton().auditTokenForSelf();
    auto unifiedPDFEnabled = parameters.store.getBoolValueForKey(WebPreferencesKey::unifiedPDFEnabledKey());
    if (unifiedPDFEnabled)
        sandbox_enable_state_flag("UnifiedPDFEnabled", *auditToken);
#if PLATFORM(MAC)
    auto shouldAllowInstalledFonts = parameters.store.getBoolValueForKey(WebPreferencesKey::shouldAllowUserInstalledFontsKey());
    if (!shouldAllowInstalledFonts || !WTF::MacApplication::isAppleMail())
        sandbox_enable_state_flag("BlockUserInstalledFonts", *auditToken);
#endif // PLATFORM(MAC)
#endif // HAVE(SANDBOX_STATE_FLAGS)
    auto shouldBlockIOKit = parameters.store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForCanvasRenderingEnabledKey())
        && parameters.store.getBoolValueForKey(WebPreferencesKey::useGPUProcessForMediaEnabledKey());

    if (shouldBlockIOKit)
        WebProcess::singleton().blockIOKit();
#endif

    auto frameType = parameters.remotePageParameters ? Frame::FrameType::Remote : Frame::FrameType::Local;
    ASSERT(!parameters.remotePageParameters || parameters.remotePageParameters->frameTreeParameters.frameID == parameters.mainFrameIdentifier);

    PageConfiguration pageConfiguration(
        pageID,
        WebProcess::singleton().sessionID(),
        makeUniqueRef<WebEditorClient>(*this),
        WebSocketProvider::create(parameters.webPageProxyIdentifier),
        createLibWebRTCProvider(*this),
        WebProcess::singleton().cacheStorageProvider(),
        m_userContentController,
        WebBackForwardListProxy::create(*this),
        WebProcess::singleton().cookieJar(),
        makeUniqueRef<WebProgressTrackerClient>(*this),
        mainFrameCreationParameters(m_mainFrame.copyRef(), frameType, parameters.initialSandboxFlags, parameters.initialReferrerPolicy),
        m_mainFrame->frameID(),
        frameFromIdentifier(parameters.mainFrameOpenerIdentifier),
        makeUniqueRef<WebSpeechRecognitionProvider>(pageID),
        WebProcess::singleton().broadcastChannelRegistry(),
        makeUniqueRef<WebStorageProvider>(parameters.webPageProxyIdentifier, WebProcess::singleton().mediaKeysStorageDirectory(), WebProcess::singleton().mediaKeysStorageSalt()),
        WebModelPlayerProvider::create(*this),
        WebProcess::singleton().badgeClient(),
        m_historyItemClient.copyRef(),
#if ENABLE(CONTEXT_MENUS)
        makeUniqueRef<WebContextMenuClient>(this),
#endif
#if ENABLE(APPLE_PAY)
        WebPaymentCoordinator::create(*this),
#endif
        makeUniqueRef<WebChromeClient>(*this),
        makeUniqueRef<WebCryptoClient>(this->identifier()),
        makeUniqueRef<WebDocumentSyncClient>(*this)
#if ENABLE(WEB_AUTHN)
        , DigitalCredentialsCoordinator::create(*this)
#endif
    );

#if ENABLE(DRAG_SUPPORT)
    pageConfiguration.dragClient = makeUnique<WebDragClient>(this);
#endif
    pageConfiguration.inspectorBackendClient = makeUnique<WebInspectorBackendClient>(this);
#if USE(AUTOCORRECTION_PANEL)
    pageConfiguration.alternativeTextClient = makeUnique<WebAlternativeTextClient>(this);
#endif

    pageConfiguration.diagnosticLoggingClient = makeUnique<WebDiagnosticLoggingClient>(*this);
    pageConfiguration.performanceLoggingClient = makeUnique<WebPerformanceLoggingClient>(*this);
    pageConfiguration.screenOrientationManager = m_screenOrientationManager.get();

#if ENABLE(SPEECH_SYNTHESIS) && !USE(GSTREAMER)
    pageConfiguration.speechSynthesisClient = WebSpeechSynthesisClient::create(*this);
#endif

#if PLATFORM(COCOA) || PLATFORM(GTK)
    pageConfiguration.validationMessageClient = makeUnique<WebValidationMessageClient>(*this);
#endif

    pageConfiguration.databaseProvider = WebDatabaseProvider::getOrCreate(m_pageGroup->pageGroupID());
    pageConfiguration.pluginInfoProvider = WebPluginInfoProvider::singleton();
    pageConfiguration.storageNamespaceProvider = WebStorageNamespaceProvider::getOrCreate();
    pageConfiguration.visitedLinkStore = VisitedLinkTableController::getOrCreate(parameters.visitedLinkTableID);

#if ENABLE(WEB_AUTHN)
    pageConfiguration.authenticatorCoordinatorClient = makeUnique<WebAuthenticatorCoordinator>(*this);
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
    pageConfiguration.phoneNumberPossessionCoordinatorClient = makeUnique<WebPhoneNumberPossessionCoordinator>(*this);
#endif

#if ENABLE(APPLICATION_MANIFEST)
    pageConfiguration.applicationManifest = WTF::move(parameters.applicationManifest);
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    pageConfiguration.deviceOrientationUpdateProvider = WebDeviceOrientationUpdateProvider::create(*this);
#endif

#if ENABLE(WK_WEB_EXTENSIONS) && PLATFORM(COCOA)
    if (parameters.webExtensionControllerParameters)
        lazyInitialize(m_webExtensionController, WebExtensionControllerProxy::getOrCreate(parameters.webExtensionControllerParameters.value(), this));
#endif

    m_corsDisablingPatterns = WTF::move(parameters.corsDisablingPatterns);
    pageConfiguration.corsDisablingPatterns = parseAndAllowAccessToCORSDisablingPatterns(m_corsDisablingPatterns);

    pageConfiguration.maskedURLSchemes = WTF::move(parameters.maskedURLSchemes);
    pageConfiguration.loadsSubresources = parameters.loadsSubresources;
    pageConfiguration.allowedNetworkHosts = WTF::move(parameters.allowedNetworkHosts);
    pageConfiguration.shouldRelaxThirdPartyCookieBlocking = parameters.shouldRelaxThirdPartyCookieBlocking;
    pageConfiguration.httpsUpgradeEnabled = parameters.httpsUpgradeEnabled;
    pageConfiguration.portsForUpgradingInsecureSchemeForTesting = parameters.portsForUpgradingInsecureSchemeForTesting;

    if (!parameters.crossOriginAccessControlCheckEnabled)
        CrossOriginAccessControlCheckDisabler::singleton().setCrossOriginAccessControlCheckEnabled(false);

#if ENABLE(ATTACHMENT_ELEMENT)
    pageConfiguration.attachmentElementClient = makeUnique<WebAttachmentElementClient>(*this);
#endif

    pageConfiguration.contentSecurityPolicyModeForExtension = parameters.contentSecurityPolicyModeForExtension;

#if PLATFORM(COCOA)
    static bool hasConsumedGPUExtensionHandles = false;
    if (!hasConsumedGPUExtensionHandles) {
        SandboxExtension::consumePermanently(parameters.gpuIOKitExtensionHandles);
        SandboxExtension::consumePermanently(parameters.gpuMachExtensionHandles);
        hasConsumedGPUExtensionHandles = true;
    }
#endif

#if HAVE(STATIC_FONT_REGISTRY) && !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
    if (parameters.fontMachExtensionHandles.size())
        WebProcess::singleton().switchFromStaticFontRegistryToUserFontRegistry(WTF::move(parameters.fontMachExtensionHandles));
#endif

#if PLATFORM(IOS_FAMILY)
    pageConfiguration.canShowWhileLocked = parameters.canShowWhileLocked;
#endif

#if PLATFORM(VISION) && ENABLE(GAMEPAD)
    pageConfiguration.gamepadAccessRequiresExplicitConsent = parameters.gamepadAccessRequiresExplicitConsent;
#endif

#if HAVE(AUDIT_TOKEN)
    pageConfiguration.presentingApplicationAuditToken = parameters.presentingApplicationAuditToken ? std::optional(parameters.presentingApplicationAuditToken->auditToken()) : std::nullopt;
#endif

#if PLATFORM(COCOA)
    pageConfiguration.presentingApplicationBundleIdentifier = WTF::move(parameters.presentingApplicationBundleIdentifier);
#endif

#if ENABLE(IMAGE_ANALYSIS)
    pageConfiguration.imageTranslationLanguageIdentifiers = WTF::move(parameters.imageTranslationLanguageIdentifiers);
#endif

    pageConfiguration.displayedTranslationLocaleIdentifier = WTF::move(parameters.displayedTranslationLocaleIdentifier);

    if (parameters.textManipulationParameters) {
        m_textManipulationIncludesSubframes = parameters.textManipulationParameters->includeSubframes;
        m_internals->textManipulationExclusionRules = WTF::move(parameters.textManipulationParameters->exclusionRules);
    }

#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (parameters.store.getBoolValueForKey(WebPreferencesKey::remoteMediaSessionManagerEnabledKey()) || parameters.store.getBoolValueForKey(WebPreferencesKey::siteIsolationEnabledKey())) {
        pageConfiguration.mediaSessionManagerFactory = [weakThis = WeakPtr { *this }](PageIdentifier) -> RefPtr<MediaSessionManagerInterface> {

            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return nullptr;

            Ref<PlatformMediaSessionManager> manager = RemoteMediaSessionManager::create(*protectedThis);
            manager->resetRestrictions();

            return manager;
        };
    }
#endif

    Ref page = Page::create(WTF::move(pageConfiguration));
    m_page = page.copyRef();
    m_mainFrameOpenerURL = parameters.mainFrameOpenerURL;

    updateAfterDrawingAreaCreation(parameters);

    if (parameters.displayID)
        windowScreenDidChange(*parameters.displayID, parameters.nominalFramesPerSecond);

    WebStorageNamespaceProvider::incrementUseCount(sessionStorageNamespaceIdentifier());

    if (parameters.defaultSiteIsolationEnabledOverrideForTesting)
        WebPreferences::setDefaultSiteIsolationEnabledOverrideForTesting(*parameters.defaultSiteIsolationEnabledOverrideForTesting);

#if ENABLE(GPU_PROCESS)
    WebProcess::singleton().setUseGPUProcessFromPreferences(parameters.store);
#endif
    updatePreferences(parameters.store);
    if (page->settings().siteIsolationEnabled()) {
        page->inspectorController().siteIsolationFirstEnabled();
        if (RefPtr frame = page->localMainFrame())
            frame->inspectorController().siteIsolationFirstEnabled();
    }

    if (parameters.shouldEnableNetworkInstrumentation) {
        // Enable network instrumentation before the frontend connects so that early
        // network events (e.g., the initial navigation) are captured. This registers
        // InstrumentingAgents in the WebProcess via connectRemoteInstrumentation().
        // The UIProcess-side ProxyingNetworkAgent lifecycle (didCreateFrontendAndBackend)
        // is managed separately in WebPageInspectorController::connectFrontend().
        if (RefPtr backend = inspector(LazyCreationPolicy::CreateIfNeeded))
            backend->enableNetworkInstrumentation();
    }

    if (parameters.shouldEnablePageInstrumentation) {
        // Mirror network: enable page instrumentation before the frontend connects so the
        // PageAgentProxy is live before this (possibly cross-origin, freshly-spawned) process's
        // first frame commit. This sets the gate so ensurePageInstrumentationForFrame() registers
        // a per-frame proxy when the provisional LocalFrame is created (WebFrame::createProvisionalFrame),
        // delivering the child's initial frameNavigated to the UIProcess ProxyingPageAgent.
        // The emulated-media override is stored as state only: no frame has committed yet, and
        // the per-frame PageAgentProxy reads it from the EmulationManager at first style resolution.
        if (RefPtr backend = inspector(LazyCreationPolicy::CreateIfNeeded)) {
            if (auto& media = parameters.emulationOverrides.emulatedMedia)
                backend->emulationManager().setEmulatedMedia(*media);
            backend->enablePageInstrumentation();
        }
    }

#if PLATFORM(IOS_FAMILY) || ENABLE(ROUTING_ARBITRATION)
    AudioSession::setShouldManageAudioSessionCategory(true);
#endif

    m_backgroundColor = parameters.backgroundColor;
    setUseColorAppearance(parameters.useDarkAppearance, parameters.useElevatedUserInterfaceLevel);
    setContentInversion(parameters.contentInversion);

    // We need to set the device scale factor before creating the drawing area
    // to ensure it's created with the right size.
    page->setDeviceScaleFactor(parameters.deviceScaleFactor);

#if USE(GRAPHICS_LAYER_WC) || USE(GRAPHICS_LAYER_TEXTURE_MAPPER)
    setIntrinsicDeviceScaleFactor(parameters.intrinsicDeviceScaleFactor);
#endif

#if USE(SKIA)
    FontRenderOptions::singleton().setUseSubpixelPositioning(parameters.deviceScaleFactor >= 2.);
#endif

    RefPtr drawingArea = m_drawingArea;
#if USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER)
    if (drawingArea->enterAcceleratedCompositingModeIfNeeded() && !parameters.isProcessSwap)
        drawingArea->sendEnterAcceleratedCompositingModeIfNeeded();
#endif
    drawingArea->setShouldScaleViewToFitDocument(parameters.shouldScaleViewToFitDocument);
    m_shouldDispatchFakeMouseMoveEvents = parameters.shouldDispatchFakeMouseMoveEvents;

    if (parameters.isProcessSwap)
        freezeLayerTree(LayerTreeFreezeReason::ProcessSwap);

#if ENABLE(ASYNC_SCROLLING)
    m_useAsyncScrolling = parameters.store.getBoolValueForKey(WebPreferencesKey::threadedScrollingEnabledKey());
    if (!drawingArea->supportsAsyncScrolling())
        m_useAsyncScrolling = false;
    page->settings().setScrollingCoordinatorEnabled(m_useAsyncScrolling);
#endif

    // Disable Back/Forward cache expiration in the WebContent process since management happens in the UIProcess
    // in modern WebKit.
    page->settings().setBackForwardCacheExpirationInterval(Seconds::infinity());

    m_mainFrame->initWithCoreMainFrame(*this, protect(page->mainFrame()));

    for (const auto& iterator : borrow(parameters.urlSchemeHandlers))
        registerURLSchemeHandler(iterator.value, iterator.key);
    for (auto& scheme : borrow(parameters.urlSchemesWithLegacyCustomProtocolHandlers))
        LegacySchemeRegistry::registerURLSchemeAsHandledBySchemeHandler({ scheme });

    if (auto& remotePageParameters = parameters.remotePageParameters) {
        m_mainFrame->coreFrame()->tree().setSpecifiedName(AtomString { remotePageParameters->frameTreeParameters.frameName });

        Ref frameTreeSyncData = remotePageParameters->frameTreeParameters.frameTreeSyncData;
        protect(page->mainFrame())->updateFrameTreeSyncData(WTF::move(frameTreeSyncData));

        for (auto& childParameters : borrow(remotePageParameters->frameTreeParameters.children))
            constructFrameTree(m_mainFrame.get(), childParameters);

        RefPtr remoteMainFrame = dynamicDowncast<RemoteFrame>(page->mainFrame());

        // The top document lives in another process, so adopt the state it has synchronized so far.
        // A page hosting the local main frame owns that state and shares it with its Document, so
        // it must keep the object it already has.
        if (remoteMainFrame) {
            Ref topDocumentSyncData = remotePageParameters->topDocumentSyncData;
            page->updateTopDocumentSyncData(WTF::move(topDocumentSyncData));
        }

        // Use the origin from FrameTreeSyncData so Page::mainFrameOrigin() reflects the inherited origin.
        RefPtr<SecurityOrigin> mainFrameOrigin = remoteMainFrame ? protect(page->mainFrame())->frameDocumentSecurityOrigin() : nullptr;
        page->setMainFrameURLAndOrigin(remotePageParameters->initialMainDocumentURL, WTF::move(mainFrameOrigin));

        if (auto websitePolicies = remotePageParameters->websitePoliciesData) {
            if (auto* remoteMainFrameClient = m_mainFrame->remoteFrameClient())
                remoteMainFrameClient->applyWebsitePolicies(WTF::move(*remotePageParameters->websitePoliciesData));
        }

        updateRemoteMainFrameViewDelegatedScrolling();
    }
    if (auto&& provisionalFrameCreationParameters = parameters.provisionalFrameCreationParameters) {
        ASSERT(page->settings().siteIsolationEnabled());
        createProvisionalFrame(WTF::move(*provisionalFrameCreationParameters));
    }

    drawingArea->updatePreferences(parameters.store);

    setBackgroundExtendsBeyondPage(parameters.backgroundExtendsBeyondPage);
    didSetPageZoomFactor(parameters.pageZoomFactor);
    didSetTextZoomFactor(parameters.textZoomFactor);

#if ENABLE(GEOLOCATION)
    WebCore::provideGeolocationTo(page.ptr(), WebGeolocationClient::create(*this));
#endif
    // FIXME: These should use makeUnique and makeUniqueRef instead of new.
#if ENABLE(NOTIFICATIONS)
    WebCore::provideNotification(page.ptr(), new WebNotificationClient(this));
#endif
#if ENABLE(MEDIA_STREAM)
    WebCore::provideUserMediaTo(page.ptr(), WebUserMediaClient::create(*this));
#endif
#if ENABLE(ENCRYPTED_MEDIA)
    WebCore::provideMediaKeySystemTo(page, WebMediaKeySystemClient::create(*this));
#endif

    page->setControlledByAutomation(parameters.controlledByAutomation);
    page->setNetworkInterception(Inspector::NetworkInterception { parameters.networkInterception });
    page->setResourceCachingDisabledByAutomation(parameters.resourceCachingDisabledByAutomation);
    page->setHasResourceLoadClient(parameters.hasResourceLoadClient);

    page->setCanStartMedia(false);
    m_mayStartMediaWhenInWindow = parameters.mayStartMediaWhenInWindow;
    if (parameters.mediaPlaybackIsSuspended)
        page->suspendAllMediaPlayback();
    if (parameters.areActiveDOMObjectsAndAnimationsSuspended)
        page->suspendActiveDOMObjectsAndAnimations();
    page->setShouldSuppressHDR(parameters.shouldSuppressHDR);
    page->setIsTakingSnapshotsForApplicationSuspension(parameters.isTakingSnapshotsForApplicationSuspension);

    if (parameters.openedByDOM)
        page->setOpenedByDOM();
    if (!parameters.openedByScriptDomain.isEmpty())
        page->setOpenedByScriptDomain(WTF::move(parameters.openedByScriptDomain));

    page->setGroupName(m_pageGroup->identifier());
    page->setUserInterfaceLayoutDirection(m_userInterfaceLayoutDirection);
#if PLATFORM(IOS_FAMILY)
    // Set hardware keyboard attached status
    page->didUpdateHardwareKeyboardAttachment(m_keyboardIsAttached);

    page->setTextAutosizingWidth(parameters.textAutosizingWidth);
    page->setUnobscuredSafeAreaInsets(parameters.unobscuredSafeAreaInsets);
    setOverrideViewportArguments(parameters.overrideViewportArguments);

    if (!parameters.contentSizeCategory.isNull())
        contentSizeCategoryDidChange(parameters.contentSizeCategory);
#endif

    platformInitialize(parameters);

    setUseFixedLayout(parameters.useFixedLayout);

    setDefaultUnobscuredSize(parameters.defaultUnobscuredSize);
    setMinimumUnobscuredSize(parameters.minimumUnobscuredSize);
    setMaximumUnobscuredSize(parameters.maximumUnobscuredSize);

    setUnderlayColor(parameters.underlayColor);
    setScrollbarStyleOverride(parameters.scrollbarStyleOverride);

    setPaginationMode(parameters.paginationMode);
    setPaginationBehavesLikeColumns(parameters.paginationBehavesLikeColumns);
    setPageLength(parameters.pageLength);
    setGapBetweenPages(parameters.gapBetweenPages);

    if (parameters.isEditable)
        setEditable(true);

#if PLATFORM(MAC)
    if (WebCore::AXObjectCache::shouldForceAccessibilityEnabled())
        WebCore::AXObjectCache::enableAccessibility(WebCore::AXObjectCache::AXThreadModePreconditions::None);
#endif // PLATFORM(MAC)

#if PLATFORM(MAC)
    setUseFormSemanticContext(parameters.useFormSemanticContext);
    m_wantsSelectionGeometryUpdates = parameters.wantsSelectionGeometryUpdates;
    setHeaderBannerHeight(parameters.headerBannerHeight);
    setFooterBannerHeight(parameters.footerBannerHeight);
    if (parameters.viewWindowCoordinates)
        windowAndViewFramesChanged(*parameters.viewWindowCoordinates);
#endif

    // If the page is created off-screen, its visibilityState should be prerender.
    page->setActivityState(m_activityState);
    if (!isVisible())
        page->setIsPrerender();

    updateIsInWindow(true);

    setMinimumSizeForAutoLayout(parameters.minimumSizeForAutoLayout);
    setSizeToContentAutoSizeMaximumSize(parameters.sizeToContentAutoSizeMaximumSize);
    setAutoSizingShouldExpandToViewHeight(parameters.autoSizingShouldExpandToViewHeight);
    setViewportSizeForCSSViewportUnits(parameters.viewportSizeForCSSViewportUnits);
    setViewportSegments(parameters.viewportSegments);

    setScrollPinningBehavior(parameters.scrollPinningBehavior);
    if (parameters.scrollbarOverlayStyle)
        m_scrollbarOverlayStyle = static_cast<ScrollbarOverlayStyle>(parameters.scrollbarOverlayStyle.value());
    else
        m_scrollbarOverlayStyle = std::optional<ScrollbarOverlayStyle>();

    setObscuredContentInsets(parameters.obscuredContentInsets);

#if HAVE(NSREFRESHCONTROLLER)
    setHasRefreshController(parameters.hasRefreshController);
#endif

    setMediaVolume(parameters.mediaVolume);

    setMuted(parameters.muted, [] { });

    // We use the DidFirstVisuallyNonEmptyLayout milestone to determine when to unfreeze the layer tree.
    // We use LayoutMilestone::DidFirstMeaningfulPaint to generte WKPageLoadTiming.
    page->addLayoutMilestones({ WebCore::LayoutMilestone::DidFirstLayout, WebCore::LayoutMilestone::DidFirstVisuallyNonEmptyLayout, LayoutMilestone::DidFirstMeaningfulPaint });

    auto& webProcess = WebProcess::singleton();
    webProcess.addMessageReceiver(Messages::WebPage::messageReceiverName(), m_identifier, *this);

    // FIXME: This should be done in the object constructors, and the objects themselves should be message receivers.
    webProcess.addMessageReceiver(Messages::WebInspectorBackend::messageReceiverName(), m_identifier, *this);
    webProcess.addMessageReceiver(Messages::WebInspectorUI::messageReceiverName(), m_identifier, *this);
    webProcess.addMessageReceiver(Messages::RemoteWebInspectorUI::messageReceiverName(), m_identifier, *this);
#if ENABLE(FULLSCREEN_API)
    webProcess.addMessageReceiver(Messages::WebFullScreenManager::messageReceiverName(), m_identifier, *this);
#endif

#if ENABLE(SCROLLING_THREAD)
    if (m_useAsyncScrolling)
        drawingArea->registerScrollingTree();
#endif

    for (auto& mimeType : borrow(parameters.mimeTypesWithCustomContentProviders))
        m_mimeTypesWithCustomContentProviders.add(mimeType);

    if (parameters.viewScaleFactor != 1)
        scaleView(parameters.viewScaleFactor);

    if (parameters.remotePageParameters && parameters.remotePageParameters->pageScaleFactor != 1)
        didScalePage(parameters.remotePageParameters->pageScaleFactor, { });

    if (parameters.remotePageParameters)
        foundTextRangeController().setTextSearchOperationIsActive(parameters.remotePageParameters->textSearchOperationIsActive);

    page->addLayoutMilestones(parameters.observedLayoutMilestones);

#if PLATFORM(COCOA)
    setSmartInsertDeleteEnabled(parameters.smartInsertDeleteEnabled);
#endif

#if HAVE(APP_ACCENT_COLORS)
    setAccentColor(parameters.accentColor);
#if PLATFORM(MAC)
    setAppUsesCustomAccentColor(parameters.appUsesCustomAccentColor);
#endif
#endif

    m_needsFontAttributes = parameters.needsFontAttributes;

    setNeedsScrollGeometryUpdates(parameters.needsScrollGeometryUpdates);

#if ENABLE(WEB_RTC)
    if (!parameters.store.getBoolValueForKey(WebPreferencesKey::iceCandidateFilteringEnabledKey()))
        page->disableICECandidateFiltering();
#if USE(LIBWEBRTC)
    if (parameters.store.getBoolValueForKey(WebPreferencesKey::enumeratingAllNetworkInterfacesEnabledKey()))
        downcast<LibWebRTCProvider>(page->webRTCProvider()).enableEnumeratingAllNetworkInterfaces();
    if (parameters.store.getBoolValueForKey(WebPreferencesKey::enumeratingVisibleNetworkInterfacesEnabledKey()))
        downcast<LibWebRTCProvider>(page->webRTCProvider()).enableEnumeratingVisibleNetworkInterfaces();
#endif
#endif

#if PLATFORM(IOS_FAMILY)
    setViewportConfigurationViewLayoutSize(parameters.viewportConfigurationViewLayoutSize, parameters.viewportConfigurationLayoutSizeScaleFactorFromClient, parameters.viewportConfigurationMinimumEffectiveDeviceWidth);
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    LayerHostingContextID contextID = 0;
#if !HAVE(NON_HOSTING_VISIBILITY_PROPAGATION_VIEW)
    lazyInitialize(m_contextForVisibilityPropagation, LayerHostingContext::create({
        canShowWhileLocked()
    }));
    WEBPAGE_RELEASE_LOG(Process, "WebPage: Created context with ID %u for visibility propagation from UIProcess", m_contextForVisibilityPropagation->contextID());
    contextID = m_contextForVisibilityPropagation->cachedContextID();
#endif // !HAVE(NON_HOSTING_VISIBILITY_PROPAGATION_VIEW)
    send(Messages::WebPageProxy::DidCreateContextInWebProcessForVisibilityPropagation(contextID));
#endif // HAVE(VISIBILITY_PROPAGATION_VIEW) && !HAVE(NON_HOSTING_VISIBILITY_PROPAGATION_VIEW)

#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().setShouldEnableVP9Decoder(parameters.store.getBoolValueForKey(WebPreferencesKey::vp9DecoderEnabledKey()));
#endif

    page->setCanUseCredentialStorage(parameters.canUseCredentialStorage);

#if HAVE(SANDBOX_STATE_FLAGS)
    auto experimentalSandbox = parameters.store.getBoolValueForKey(WebPreferencesKey::experimentalSandboxEnabledKey());
    if (experimentalSandbox)
        sandbox_enable_state_flag("EnableExperimentalSandbox", *auditToken);

#if HAVE(MACH_BOOTSTRAP_EXTENSION)
    SandboxExtension::consumePermanently(parameters.machBootstrapHandle);
#endif
#endif // HAVE(SANDBOX_STATE_FLAGS)

    updateThrottleState();
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    if (parameters.imageAnimationEnabledOverride)
        page->setImageAnimationEnabled(*parameters.imageAnimationEnabledOverride);
    else
        updateImageAnimationEnabled();
#endif
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    updateVideoAutoplayPreviewsEnabled();
#endif
#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    updatePrefersNonBlinkingCursor();
#endif
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    setLinkDecorationFilteringData(WTF::move(parameters.linkDecorationFilteringData));
    setAllowedQueryParametersForAdvancedPrivacyProtections(WTF::move(parameters.allowedQueryParametersForAdvancedPrivacyProtections));
    setDocumentURLMutationData(WTF::move(parameters.documentURLMutationData));
#endif
    if (parameters.windowFeatures) {
#if ENABLE(DOCUMENT_PIP)
        // The UI process sizes and positions document picture-in-picture windows itself.
        page->setIsDocumentPictureInPicture(parameters.windowFeatures->isDocumentPictureInPicture);
#endif
        if (!parameters.remotePageParameters) {
#if ENABLE(DOCUMENT_PIP)
            if (!parameters.windowFeatures->isDocumentPictureInPicture)
#endif
                page->applyWindowFeatures(*parameters.windowFeatures);
            page->chrome().show();
        }
        page->setOpenedByDOM();
    }

    if (parameters.allowPostingLegacySynchronousMessages)
        InjectedBundleScriptWorld::normalWorldSingleton().setAllowPostingLegacySynchronousMessages();

#if PLATFORM(IOS_FAMILY)
    RELEASE_ASSERT_IMPLIES(m_backgroundTextExtractionEnabled, isParentProcessAWebBrowser());
#endif
}

void WebPage::updateAfterDrawingAreaCreation(const WebPageCreationParameters& parameters)
{
#if PLATFORM(COCOA)
    m_page->settings().setForceCompositingMode(true);
#endif
}

void WebPage::constructFrameTree(WebFrame& parent, const FrameTreeCreationParameters& treeCreationParameters)
{
    auto frame = WebFrame::createRemoteSubframe(*this, parent, treeCreationParameters.frameID, treeCreationParameters.frameName, treeCreationParameters.openerFrameID, treeCreationParameters.hostingProcessID, Ref { treeCreationParameters.frameTreeSyncData });
    for (auto& parameters : borrow(treeCreationParameters.children))
        constructFrameTree(frame, parameters);
}

void WebPage::createRemoteSubframe(WebCore::FrameIdentifier parentID, WebCore::FrameIdentifier newChildID, const String& newChildFrameName, WebCore::ProcessIdentifier hostingProcessID, Ref<WebCore::FrameTreeSyncData>&& frameTreeSyncData)
{
    RefPtr parentFrame = WebProcess::singleton().webFrame(parentID);
    if (!parentFrame || parentFrame->page() != this)
        return;
    WebFrame::createRemoteSubframe(*this, *parentFrame, newChildID, newChildFrameName, std::nullopt, hostingProcessID, WTF::move(frameTreeSyncData));
}

Awaitable<std::optional<FrameTreeNodeData>> WebPage::getFrameTree()
{
    co_return m_mainFrame->frameTreeData();
}

Awaitable<URL> WebPage::getBackForwardCacheEntryTopDocumentURL(WebCore::BackForwardFrameItemIdentifier frameItemID)
{
    CheckedPtr cachedPage = WebCore::BackForwardCache::singleton().get(frameItemID);
    if (!cachedPage)
        co_return URL { };
    co_return URL { protect(cachedPage->page())->mainFrameURL() };
}

void WebPage::didFinishLoadInAnotherProcess(WebCore::FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != this)
        return;

    frame->didFinishLoadInAnotherProcess();
}

void WebPage::frameWasRemovedInAnotherProcess(WebCore::FrameIdentifier frameID, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return completionHandler();

    frame->markAsRemovedInAnotherProcess();

    if (frame->page() != this)
        return completionHandler();

    frame->removeFromTree();
    completionHandler();
}

void WebPage::topDocumentSyncDataChangedInAnotherProcess(const WebCore::DocumentSyncSerializationData& data)
{
    if (RefPtr page = corePage())
        page->updateTopDocumentSyncData(data);
}

void WebPage::allTopDocumentSyncDataChangedInAnotherProcess(Ref<WebCore::DocumentSyncData>&& data)
{
    if (RefPtr page = corePage())
        page->updateTopDocumentSyncData(WTF::move(data));
}

static RefPtr<WebFrame> webFrameInPage(WebPage& page, FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return nullptr;

    // Multi-process BFCache lifecycle can route a cross-process frame-tree sync message
    // to a WebPage that no longer owns this WebFrame (e.g. when a sibling WebPage in the
    // same process holds the frame after a suspend/restore transition). Silently ignore
    // such mis-routed updates rather than acting on a frame in a different WebPage.
    if (frame->page() != &page)
        return nullptr;

    return frame;
}

void WebPage::frameTreeSyncDataChangedInAnotherProcess(FrameIdentifier frameID, const WebCore::FrameTreeSyncSerializationData& data)
{
    ASSERT(m_page->settings().siteIsolationEnabled());

    RefPtr frame = webFrameInPage(*this, frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreFrame();
    if (!coreFrame)
        return;

    coreFrame->updateFrameTreeSyncData(data);

    // Frame geometry arrives through frameGeometryChangedInAnotherProcess instead.
    // FIXME: consider moving FrameRectAndZoom to FrameGeometryUpdate.
    if (data.value.index() != std::to_underlying(FrameTreeSyncDataType::FrameRectAndZoom))
        return;

    frame->updateFrameRectFromRemote(coreFrame->frameTreeSyncData().frameRectAndZoom.rect);
#if ENABLE(PDF_HUD)
    updatePDFHUDLocationsAfterRemoteFrameGeometryChange();
#endif
#if PLATFORM(MAC)
    frameInspectorHighlightsNeedUpdate();
#endif
}

void WebPage::frameGeometryChangedInAnotherProcess(Vector<FrameGeometryUpdate>&& updates)
{
    ASSERT(m_page->settings().siteIsolationEnabled());

    bool didApplyUpdate = false;
    for (auto& update : borrow(updates)) {
        RefPtr frame = webFrameInPage(*this, update.frameID);
        RefPtr coreFrame = frame ? frame->coreFrame() : nullptr;
        if (!coreFrame)
            continue;

        if (update.viewportInfo)
            coreFrame->updateFrameTreeSyncData(FrameTreeSyncSerializationData { WTF::move(*update.viewportInfo) });

        if (update.geometry) {
            coreFrame->updateFrameTreeSyncData(FrameTreeSyncSerializationData { WTF::move(*update.geometry) });
            if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(*coreFrame))
                updateChildFrameVisibleRectsFromParentRemoteFrame(*remoteFrame);
        }

        didApplyUpdate = true;
    }

    if (!didApplyUpdate)
        return;

    updateRemoteIntersectionObservers();
#if ENABLE(PDF_HUD)
    updatePDFHUDLocationsAfterRemoteFrameGeometryChange();
#endif
#if PLATFORM(MAC)
    frameInspectorHighlightsNeedUpdate();
    findController().frameGeometryChangedInAnotherProcess();
#endif
}

void WebPage::allFrameTreeSyncDataChangedInAnotherProcess(FrameIdentifier frameID, Ref<WebCore::FrameTreeSyncData>&& data)
{
    RefPtr page = m_page;
    if (!page)
        return;

    ASSERT(page->settings().siteIsolationEnabled());

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != this)
        return;

    RefPtr coreFrame = frame->coreFrame();
    if (coreFrame) {
        // Snapshots from UIProcess carry a 0x0 rect; keep the existing rect instead of clobbering it.
        if (data->frameRectAndZoom.rect.isZero())
            data->frameRectAndZoom.rect = coreFrame->frameTreeSyncData().frameRectAndZoom.rect;
        coreFrame->updateFrameTreeSyncData(data.copyRef());
        if (RefPtr provisionalFrame = frame->provisionalFrame())
            provisionalFrame->updateFrameTreeSyncData(WTF::move(data));
        if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(*coreFrame))
            updateChildFrameVisibleRectsFromParentRemoteFrame(*remoteFrame);
    }

    // UIProcess sends this message when the frame associated with frameID navigates or is newly
    // added to this page. The FrameGeometrySyncData and FrameViewportInfo in this message can be
    // empty, and we have to re-send our geometry to the new frame process.
    //
    // FIXME: this scales quadratically with the number of frames.
    m_lastSentFrameGeometry.clear();
    page->scheduleRenderingUpdate(RenderingUpdateStep::SyncLocalFrameInfoToRemote);
}

template<typename T>
static std::optional<T> valueToSendIfChanged(std::optional<T>& lastSentValue, T&& value)
{
    if (lastSentValue == value)
        return std::nullopt;
    lastSentValue = value;
    return WTF::move(value);
}

void WebPage::broadcastFrameGeometryUpdatesIfNeeded()
{
    RefPtr page = m_page;
    if (!page)
        return;

    Vector<FrameGeometryUpdate> updates;
    page->enumerateLocalFrameGeometry([&](LocalFrame& frame, FrameViewportInfo&& viewportInfo, FrameGeometrySyncData&& geometry) {
        auto& lastSentGeometry = m_lastSentFrameGeometry.ensure(frame, [] {
            return LastSentFrameGeometry { };
        }).iterator->value;

        auto viewportInfoToSend = valueToSendIfChanged(lastSentGeometry.viewportInfo, WTF::move(viewportInfo));
        auto geometryToSend = valueToSendIfChanged(lastSentGeometry.geometry, WTF::move(geometry));
        if (!viewportInfoToSend && !geometryToSend)
            return;

        if (viewportInfoToSend)
            page->didSendFrameViewportInfoForTesting();
        if (geometryToSend)
            page->didSendFrameGeometryForTesting();
        updates.append({ frame.frameID(), WTF::move(geometryToSend), WTF::move(viewportInfoToSend) });
    });

    if (!updates.isEmpty())
        send(Messages::WebPageProxy::HandleFrameGeometryUpdates(updates));
}

void WebPage::scrollAndCallAfterRemoteParentScrolls(NOESCAPE const Function<void()>& scroll, CompletionHandler<void()>&& completionHandler)
{
    Ref callbackAggregator { CallbackAggregator::create(WTF::move(completionHandler)) };
    SetForScope scope { m_remoteParentScrollCallbackAggregator, callbackAggregator.copyRef() };
    scroll();
}

void WebPage::setFixedContainerEdgeSamplingSides(FrameIdentifier frameID, RectEdges<bool> sides)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
    if (sides == RectEdges<bool> { } || !coreFrame || !coreFrame->isRootFrame() || coreFrame->isMainFrame() || webFrame->page() != this) {
        m_fixedContainerEdgeSampling.remove(frameID);
        return;
    }

    auto& sampling = m_fixedContainerEdgeSampling.add(frameID, FixedContainerEdgeSampling { }).iterator->value;
    sampling.sides = sides;
    sampling.lastSent = std::nullopt;
    if (RefPtr drawingArea = this->drawingArea())
        drawingArea->triggerRenderingUpdate();
}

static FloatRect fixedContainerEdgeSampleRect(LocalFrame& frame, BoxSide side)
{
    RefPtr view = frame.view();
    RefPtr mainFrameView = protect(frame.mainFrame())->virtualView();
    if (!view || !mainFrameView)
        return { };

    auto viewportRect = mainFrameView->layoutViewportRect();
    viewportRect.contract({ PageColorSampler::fixedContainerSampleRectMargin });
    FloatRect rect { PageColorSampler::fixedContainerSampleRect(viewportRect, side) };
    rect.scale(protect(frame.mainFrame())->frameScaleFactor());
    rect = view->rootViewToContentsAcrossIsolatedFrames(mainFrameView->contentsToRootView(rect));
    rect.intersect(view->visibleContentRect());
    return rect;
}

Vector<std::pair<FrameIdentifier, FixedContainerEdges>> WebPage::sampleFixedContainerEdges(const Vector<FrameIdentifier>& rootsWithLayerChanges)
{
    Vector<std::pair<FrameIdentifier, FixedContainerEdges>> results;
    m_fixedContainerEdgeSampling.removeIf([&](auto& entry) {
        RefPtr webFrame = WebProcess::singleton().webFrame(entry.key);
        RefPtr frame = webFrame ? webFrame->coreLocalFrame() : nullptr;
        if (!frame)
            return true;

        auto& sampling = entry.value;
        if (sampling.lastSent && !rootsWithLayerChanges.contains(entry.key))
            return false;

        auto edges = sampling.lastSent.value_or(FixedContainerEdges { });
        bool sampledAnySide = false;
        Ref localFrame = *frame;
        for (auto side : allBoxSides) {
            if (!sampling.sides.at(side))
                continue;

            if (sampling.lastSent && sampling.lastSent->hasFixedEdge(side))
                continue;

            auto rect = fixedContainerEdgeSampleRect(*frame, side);
            if (rect.isEmpty())
                continue;

            auto result = PageColorSampler::predominantColor(localFrame, LayoutRect { rect });
            edges.colors.setAt(side, WTF::visit([](auto edge) -> FixedContainerEdge {
                return edge;
            }, result));
            sampledAnySide = true;
        }

        if (sampledAnySide && sampling.lastSent != edges) {
            sampling.lastSent = edges;
            results.append({ entry.key, WTF::move(edges) });
        }
        return false;
    });
    return results;
}

enum class NotifyViewportContentsChanged : bool { No, Yes };

static bool updateChildFrameVisibleRect(WebCore::LocalFrame& localChild, const WebCore::RemoteFrameLayoutInfo& layoutInfo, NotifyViewportContentsChanged notifyViewportContentsChanged)
{
    RefPtr childView = localChild.view();
    if (!childView)
        return false;

    bool needsRenderingUpdate = false;
    bool needsViewportContentsChanged = false;

    auto ownerHasRenderer = layoutInfo.ownerHasRenderer();
    if (childView->ownerHasRendererInParentFrameProcess() != ownerHasRenderer) {
        childView->setOwnerHasRendererInParentFrameProcess(ownerHasRenderer);

        // We need to re-run viewportContentsChanged() when display:none state changes, as the
        // frame throttling logic in updateScriptedAnimationsAndTimersThrottlingState depends
        // on it.
        needsViewportContentsChanged = true;
    }

    childView->setOwnerIsFullyClippedInParentFrameProcess(layoutInfo.ownerIsFullyClipped());

    auto visibleRectFromParentFrameProcess = layoutInfo.onScreenRectInChildView();
    visibleRectFromParentFrameProcess.intersect(IntRect { { }, childView->size() });

    if (childView->visibleRectFromParentFrameProcess() != visibleRectFromParentFrameProcess) {
        childView->setVisibleRectFromParentFrameProcess(visibleRectFromParentFrameProcess);
        needsViewportContentsChanged = true;

        // FIXME: if this frame has a remote descendant, then we have to propagate this frame's
        // windowClipRect to it via broadcastFrameGeometryUpdatesIfNeeded(), and that currently only
        // happens in updateRendering and before a reply to ScrollRectToVisibleContinuingFromFrameAndNotifyWhenScrolled.
        // We should see if we can figure out a more efficient way of doing this.
        if (localChild.tree().hasRemoteFrameDescendant())
            needsRenderingUpdate = true;
    }

    if (needsViewportContentsChanged && notifyViewportContentsChanged == NotifyViewportContentsChanged::Yes)
        childView->viewportContentsChanged();

#if PLATFORM(IOS_FAMILY)
    // FIXME (320601): this only affects tile coverage on iOS by setting exposedContentRect on
    // this child frame based on the exposedContentRect from the parent frame process. We need
    // to do something similar on macOS (see visibleRectForLayerFlushing).
    auto fullChildViewRect = inViewSpace(FloatRect { { }, childView->size() });
    auto exposedContentRectInChildView = layoutInfo.exposedContentRectInChildView();
    auto projected = inViewSpace(exposedContentRectInChildView);
    projected.intersect(fullChildViewRect);

    if (childView->exposedViewRect() != projected) {
        childView->setExposedViewRect(projected);
        needsRenderingUpdate = true;
    }

    childView->setUnobscuredContentSize(childView->size());
    // Keep the full-view fallback for zero-area views; an empty exposed rect for a sized view is
    // authoritative (e.g. outside the parent's tile coverage).
    if (!childView->size().isEmpty() && !childView->hasEverSetExposedContentRectFromEmbedder()) {
        childView->setHasSetExposedContentRectFromEmbedder();
        needsRenderingUpdate = true;
    }
#endif

    return needsRenderingUpdate;
}

bool WebPage::applyParentLayoutInfoToNewRemoteSubframeView(WebCore::LocalFrame& localChild)
{
    if (!m_page || !m_page->settings().siteIsolationEnabled())
        return false;

    // Skip provisional (cross-process) frames: cached parent layout info in this process can be stale,
    // and the parent resends geometry after commit.
    if (localChild.loader().client().isProvisionalFrame())
        return false;

    RefPtr parentRemoteFrame = dynamicDowncast<RemoteFrame>(localChild.tree().parent());
    if (!parentRemoteFrame)
        return false;

    RefPtr layoutInfo = parentRemoteFrame->frameTreeSyncData().frameGeometry.childrenFrameLayoutInfo.get(localChild.frameID());
    if (!layoutInfo || !localChild.view())
        return false;

    // Skip viewportContentsChanged() while no document is installed; first layout runs it.
    updateChildFrameVisibleRect(localChild, *layoutInfo, NotifyViewportContentsChanged::No);
    return true;
}

void WebPage::updateChildFrameVisibleRectsFromParentRemoteFrame(WebCore::RemoteFrame& parentRemoteFrame)
{
    if (!m_page || !m_page->settings().siteIsolationEnabled())
        return;

    auto& childrenInfo = parentRemoteFrame.frameTreeSyncData().frameGeometry.childrenFrameLayoutInfo;
    if (childrenInfo.isEmpty())
        return;

    bool needsRenderingUpdate = false;
    for (RefPtr child = parentRemoteFrame.tree().firstChild(); child; child = child->tree().nextSibling()) {
        RefPtr localChild = dynamicDowncast<LocalFrame>(child.get());
        if (!localChild)
            continue;

        RefPtr layoutInfo = childrenInfo.get(localChild->frameID());
        if (!layoutInfo)
            continue;

        if (updateChildFrameVisibleRect(*localChild, *layoutInfo, NotifyViewportContentsChanged::Yes))
            needsRenderingUpdate = true;
    }

    if (needsRenderingUpdate) {
        if (RefPtr drawingArea = this->drawingArea())
            drawingArea->triggerRenderingUpdate();
    }
}

void WebPage::updateUserActivationState(const Vector<FrameIdentifier>& frameIDs, MonotonicTime activationTime, std::optional<UserGestureTokenIdentifier> forcedActivationToken)
{
    for (auto frameID : borrow(frameIDs)) {
        RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
        if (!webFrame || webFrame->page() != this)
            continue;
        RefPtr localFrame = webFrame->coreLocalFrame();
        if (!localFrame)
            continue;
        if (RefPtr window = localFrame->window())
            window->updateActivation(activationTime, forcedActivationToken);
    }
}

void WebPage::updateLastHandledUserGestureTimestamp(const Vector<FrameIdentifier>& frameIDs, MonotonicTime gestureTime)
{
    for (auto frameID : borrow(frameIDs)) {
        RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
        if (!webFrame || webFrame->page() != this)
            continue;
        RefPtr localFrame = webFrame->coreLocalFrame();
        if (!localFrame)
            continue;
        localFrame->setHasHadUserInteraction();
        if (RefPtr document = localFrame->document())
            document->updateLastHandledUserGestureTimestamp(gestureTime);
    }
}

void WebPage::consumeUserActivations()
{
    RefPtr page = corePage();
    if (!page)
        return;

    page->forEachLocalFrame([](LocalFrame& frame) {
        if (RefPtr window = frame.window())
            window->consumeLastActivationIfNecessary();
    });
}

void WebPage::consumeHistoryActionUserActivations()
{
    RefPtr page = corePage();
    if (!page)
        return;

    page->forEachLocalFrame([](LocalFrame& frame) {
        if (RefPtr window = frame.window())
            window->consumeHistoryActionActivation();
    });
}

void WebPage::revokeForcedUserActivation(UserGestureTokenIdentifier forcedActivationToken)
{
    RefPtr page = corePage();
    if (!page)
        return;

    for (RefPtr frame = &page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame)) {
            if (RefPtr window = localFrame->window())
                window->revokeForcedActivation(forcedActivationToken);
        }
    }
}

#if ENABLE(GPU_PROCESS)
void WebPage::gpuProcessConnectionDidBecomeAvailable(GPUProcessConnection& gpuProcessConnection)
{
    UNUSED_PARAM(gpuProcessConnection);

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    gpuProcessConnection.createVisibilityPropagationContextForPage(*this);
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    if (!mediaPlaybackEnvironment().isEmpty())
        gpuProcessConnection.setMediaPlaybackEnvironment(identifier(), mediaPlaybackEnvironment(), mediaPlaybackEnvironmentURL());

    if (!displayCaptureEnvironment().isEmpty())
        gpuProcessConnection.setDisplayCaptureEnvironment(identifier(), displayCaptureEnvironment());
#endif
}

void WebPage::gpuProcessConnectionWasDestroyed()
{
#if PLATFORM(COCOA)
    if (RefPtr remoteLayerTreeDrawingArea = dynamicDowncast<RemoteLayerTreeDrawingArea>(protect(drawingArea())))
        remoteLayerTreeDrawingArea->gpuProcessConnectionWasDestroyed();
#endif
}

#endif

#if ENABLE(MODEL_PROCESS)
void WebPage::modelProcessConnectionDidBecomeAvailable(ModelProcessConnection& modelProcessConnection)
{
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    modelProcessConnection.createVisibilityPropagationContextForPage(*this);
#else
    UNUSED_PARAM(modelProcessConnection);
#endif
}
#endif

void WebPage::requestMediaPlaybackState(CompletionHandler<void(WebKit::MediaPlaybackState)>&& completionHandler)
{
    RefPtr page = m_page;
    if (!page->mediaPlaybackExists())
        return completionHandler(MediaPlaybackState::NoMediaPlayback);
    if (page->mediaPlaybackIsPaused())
        return completionHandler(MediaPlaybackState::MediaPlaybackPaused);
    if (page->mediaPlaybackIsSuspended())
        return completionHandler(MediaPlaybackState::MediaPlaybackSuspended);

    completionHandler(MediaPlaybackState::MediaPlaybackPlaying);
}

void WebPage::pauseAllMediaPlayback(CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->pauseAllMediaPlayback();
    completionHandler();
}

void WebPage::suspendAllMediaPlayback(CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->suspendAllMediaPlayback();
    completionHandler();
}

void WebPage::resumeAllMediaPlayback(CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->resumeAllMediaPlayback();
    completionHandler();
}

void WebPage::suspendAllMediaBuffering()
{
    protect(corePage())->suspendAllMediaBuffering();
}

void WebPage::resumeAllMediaBuffering()
{
    protect(corePage())->resumeAllMediaBuffering();
}

static void addRootFramesToNewDrawingArea(WebFrame& frame, DrawingArea& drawingArea)
{
    if (frame.isRootFrame() || (frame.provisionalFrame() && protect(frame.provisionalFrame())->isRootFrame()))
        drawingArea.addRootFrame(frame.frameID());
    if (!frame.coreFrame())
        return;
    for (RefPtr child = frame.coreFrame()->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (RefPtr childWebFrame = WebFrame::fromCoreFrame(*child))
            addRootFramesToNewDrawingArea(*childWebFrame, drawingArea);
    }
}

void WebPage::reinitializeWebPage(WebPageCreationParameters&& parameters)
{
    ASSERT(m_drawingArea);

#if ENABLE(WEBDRIVER_BIDI)
    setBidiPreloadScripts(WTF::move(parameters.bidiPreloadScripts));
#endif

#if ENABLE(WK_WEB_EXTENSIONS) && PLATFORM(COCOA)
    // A process that only holds a suspended page gets no web extension updates, so apply the current state.
    if (parameters.webExtensionControllerParameters && m_webExtensionController)
        WebExtensionControllerProxy::getOrCreate(parameters.webExtensionControllerParameters.value(), this);
#endif

    setSize(parameters.viewSize);
    m_shouldDispatchFakeMouseMoveEvents = parameters.shouldDispatchFakeMouseMoveEvents;

    // If the UIProcess created a new DrawingArea, then we need to do the same.
    if (m_drawingArea->identifier() != parameters.drawingAreaIdentifier) {
        RefPtr oldDrawingArea = std::exchange(m_drawingArea, nullptr);
        oldDrawingArea->removeMessageReceiverIfNeeded();

        m_drawingArea = DrawingArea::create(*this, parameters);
        RefPtr drawingArea = m_drawingArea;
        updateAfterDrawingAreaCreation(parameters);
        addRootFramesToNewDrawingArea(m_mainFrame.get(), *drawingArea);

        drawingArea->setShouldScaleViewToFitDocument(parameters.shouldScaleViewToFitDocument);
        drawingArea->updatePreferences(parameters.store);

#if USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER)
        if (drawingArea->enterAcceleratedCompositingModeIfNeeded() && !parameters.isProcessSwap)
            drawingArea->sendEnterAcceleratedCompositingModeIfNeeded();
#endif

        drawingArea->adoptLayersFromDrawingArea(*oldDrawingArea);
        drawingArea->adoptDisplayRefreshMonitorsFromDrawingArea(*oldDrawingArea);

        unfreezeLayerTree(LayerTreeFreezeReason::PageSuspended);
    }

    setMinimumSizeForAutoLayout(parameters.minimumSizeForAutoLayout);
    setSizeToContentAutoSizeMaximumSize(parameters.sizeToContentAutoSizeMaximumSize);

    setObscuredContentInsets(parameters.obscuredContentInsets);
#if PLATFORM(IOS_FAMILY)
    protect(m_page)->setUnobscuredSafeAreaInsets(parameters.unobscuredSafeAreaInsets);
#endif
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    if (parameters.imageAnimationEnabledOverride)
        protect(m_page)->setImageAnimationEnabled(*parameters.imageAnimationEnabledOverride);
#endif

    if (m_activityState != parameters.activityState)
        setActivityState(parameters.activityState, ActivityStateChangeAsynchronous, [] { });

#if HAVE(APP_ACCENT_COLORS)
    setAccentColor(parameters.accentColor);
#if PLATFORM(MAC)
    setAppUsesCustomAccentColor(parameters.appUsesCustomAccentColor);
#endif
#endif

    setUseColorAppearance(parameters.useDarkAppearance, parameters.useElevatedUserInterfaceLevel);
    setContentInversion(parameters.contentInversion);
    setScrollbarStyleOverride(parameters.scrollbarStyleOverride);
    setResourceCachingDisabledByAutomation(parameters.resourceCachingDisabledByAutomation);

    if (auto& remotePageParameters = parameters.remotePageParameters) {
        if (RefPtr page = m_page; page && is<RemoteFrame>(page->mainFrame()))
            page->updateTopDocumentSyncData(Ref { remotePageParameters->topDocumentSyncData });
    }

    if (auto&& provisionalFrameCreationParameters = parameters.provisionalFrameCreationParameters) {
        ASSERT(m_page->settings().siteIsolationEnabled());
        createProvisionalFrame(WTF::move(*provisionalFrameCreationParameters));
    }

    didSetPageZoomFactor(parameters.pageZoomFactor);
    didSetTextZoomFactor(parameters.textZoomFactor);

    platformReinitializeAccessibilityToken();
}

void WebPage::updateThrottleState()
{
    bool isThrottleable = this->isThrottleable();

    // The UserActivity prevents App Nap. So if we want to allow App Nap of the page, stop the activity.
    // If the page should not be app nap'd, start it.
    if (isThrottleable)
        m_internals->userActivity.stop();
    else
        m_internals->userActivity.start();

    if (m_page && m_page->settings().serviceWorkersEnabled()) {
        RunLoop::mainSingleton().dispatch([isThrottleable] {
            WebServiceWorkerProvider::singleton().updateThrottleState(isThrottleable);
        });
    }
}

bool WebPage::isThrottleable() const
{
    bool isActive = m_activityState.containsAny({ ActivityState::IsLoading, ActivityState::IsAudible, ActivityState::IsCapturingMedia, ActivityState::WindowIsActive });
    bool isVisuallyIdle = m_activityState.contains(ActivityState::IsVisuallyIdle);

    return m_isAppNapEnabled && !isActive && isVisuallyIdle;
}

NetworkInterceptionSink& WebPage::networkInterceptionSink() LIFETIME_BOUND
{
    if (!m_networkInterceptionSink)
        m_networkInterceptionSink = makeUnique<NetworkInterceptionSink>(*this);
    return *m_networkInterceptionSink;
}

WebPage::~WebPage()
{
    ASSERT(!m_page);
    WEBPAGE_RELEASE_LOG_FORWARDABLE(Loading, WebPageDestructor);

    platformDetach();

    m_sandboxExtensionTracker.invalidate();

#if ENABLE(PDF_PLUGIN)
    for (auto& pluginView : m_pluginViews)
        pluginView.webPageDestroyed();
#endif

#if !PLATFORM(IOS_FAMILY)
    if (RefPtr headerBanner = m_headerBanner)
        headerBanner->detachFromPage();
    if (RefPtr footerBanner = m_footerBanner)
        footerBanner->detachFromPage();
#endif

    WebStorageNamespaceProvider::decrementUseCount(sessionStorageNamespaceIdentifier());

#if ENABLE(GPU_PROCESS) && HAVE(VISIBILITY_PROPAGATION_VIEW)
    assertIsMainRunLoop();
    if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection())
        gpuProcessConnection->destroyVisibilityPropagationContextForPage(*this);
#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS) && HAVE(VISIBILITY_PROPAGATION_VIEW)
    if (RefPtr modelProcessConnection = WebProcess::singleton().existingModelProcessConnection())
        modelProcessConnection->destroyVisibilityPropagationContextForPage(*this);
#endif // ENABLE(MODEL_PROCESS) && HAVE(VISIBILITY_PROPAGATION_VIEW)

#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (m_playbackSessionManager)
        m_playbackSessionManager->invalidate();

    if (m_videoPresentationManager)
        m_videoPresentationManager->invalidate();
#endif

    for (auto& completionHandler : std::exchange(m_markLayersAsVolatileCompletionHandlers, { }))
        completionHandler(false);

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    setMediaPlaybackEnvironment({ }, { });
    setDisplayCaptureEnvironment({ });
#endif
}

IPC::Connection* WebPage::messageSenderConnection() const
{
    return WebProcess::singleton().parentProcessConnection();
}

uint64_t WebPage::messageSenderDestinationID() const
{
    return identifier().toUInt64();
}

std::optional<SharedPreferencesForWebProcess> WebPage::sharedPreferencesForWebProcess() const
{
    return WebProcess::singleton().sharedPreferencesForWebProcess();
}

#if ENABLE(CONTEXT_MENUS)
void WebPage::setInjectedBundleContextMenuClient(std::unique_ptr<API::InjectedBundle::PageContextMenuClient>&& contextMenuClient)
{
    if (!contextMenuClient) {
        m_contextMenuClient = makeUnique<API::InjectedBundle::PageContextMenuClient>();
        return;
    }

    m_contextMenuClient = WTF::move(contextMenuClient);
}
#endif

void WebPage::setInjectedBundleEditorClient(std::unique_ptr<API::InjectedBundle::EditorClient>&& editorClient)
{
    if (!editorClient) {
        m_editorClient = makeUnique<API::InjectedBundle::EditorClient>();
        return;
    }

    m_editorClient = WTF::move(editorClient);
}

void WebPage::setInjectedBundleFormClient(std::unique_ptr<API::InjectedBundle::FormClient>&& formClient)
{
    if (!formClient) {
        m_formClient = makeUnique<API::InjectedBundle::FormClient>();
        return;
    }

    m_formClient = WTF::move(formClient);
}

void WebPage::setInjectedBundlePageLoaderClient(std::unique_ptr<API::InjectedBundle::PageLoaderClient>&& loaderClient)
{
    if (!loaderClient) {
        m_loaderClient = makeUnique<API::InjectedBundle::PageLoaderClient>();
        return;
    }

    m_loaderClient = WTF::move(loaderClient);

    // It would be nice to get rid of this code and transition all clients to using didLayout instead of
    // didFirstLayoutInFrame and didFirstVisuallyNonEmptyLayoutInFrame. In the meantime, this is required
    // for backwards compatibility.
    if (auto milestones = m_loaderClient->layoutMilestones())
        listenForLayoutMilestones(milestones);
}

void WebPage::setInjectedBundleResourceLoadClient(std::unique_ptr<API::InjectedBundle::ResourceLoadClient>&& client)
{
    if (!m_resourceLoadClient)
        m_resourceLoadClient = makeUnique<API::InjectedBundle::ResourceLoadClient>();
    else
        m_resourceLoadClient = WTF::move(client);
}

void WebPage::setInjectedBundleUIClient(std::unique_ptr<API::InjectedBundle::PageUIClient>&& uiClient)
{
    if (!uiClient) {
        m_uiClient = makeUnique<API::InjectedBundle::PageUIClient>();
        return;
    }

    m_uiClient = WTF::move(uiClient);
}

bool WebPage::hasPendingEditorStateUpdate() const
{
    return m_pendingEditorStateUpdateStatus != PendingEditorStateUpdateStatus::NotScheduled;
}

EditorState WebPage::editorState(ShouldPerformLayout shouldPerformLayout) const
{
    // Always return an EditorState with a valid identifier or it will fail to decode and this process will be terminated.
    EditorState result;
    result.identifier = m_internals->lastEditorStateIdentifier.increment();
    result.selectionChangeIdentifier = m_selectionChangeIdentifier;

    // Ref the frame because this function may perform layout, which may cause frame destruction.
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return result;

    auto sanitizeEditorStateOnceCreated = makeScopeExit([&result] {
        result.clipOwnedRectExtentsToNumericLimits();
    });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame); pluginView && pluginView->populateEditorStateIfNeeded(result))
        return result;
#endif

    const VisibleSelection& selection = frame->selection().selection();
    Ref editor = frame->editor();

    result.selectionType = selection.type();
    result.isContentEditable = selection.hasEditableStyle();
    result.isContentRichlyEditable = selection.isContentRichlyEditable();
    result.isInPasswordField = selection.isInPasswordField();
    result.hasComposition = editor->hasComposition();
    result.shouldIgnoreSelectionChanges = editor->ignoreSelectionChanges() || (editor->client() && !protect(editor->client())->shouldRevealCurrentSelectionAfterInsertion());
    result.triggeredByAccessibilitySelectionChange = m_pendingEditorStateUpdateStatus == PendingEditorStateUpdateStatus::ScheduledDuringAccessibilitySelectionChange || m_isChangingSelectionForAccessibility;
    result.triggeredBySelectionGeometryChange = m_pendingEditorStateUpdateIsForSelectionGeometry;

    Ref<Document> document = *frame->document();

    if (result.selectionType == WebCore::SelectionType::Range) {
        auto selectionRange = selection.range();
        result.selectionIsRangeInsideImageOverlay = selectionRange && ImageOverlay::isInsideOverlay(*selectionRange);
        result.selectionIsRangeInAutoFilledAndViewableField = selection.isInAutoFilledAndViewableField();
    }

    m_lastEditorStateWasContentEditable = result.isContentEditable ? EditorStateIsContentEditable::Yes : EditorStateIsContentEditable::No;

    if (shouldAvoidComputingPostLayoutDataForEditorState()) {
        getPlatformEditorState(*frame, result);
        return result;
    }

    if (shouldPerformLayout == ShouldPerformLayout::Yes || requiresPostLayoutDataForEditorState(*frame))
        document->updateLayout(); // May cause document destruction

    if (RefPtr frameView = document->view(); frameView && !frameView->needsLayout() && !document->hasNodesWithMissingStyle()) {
        if (!result.postLayoutData)
            result.postLayoutData = std::optional<EditorState::PostLayoutData> { EditorState::PostLayoutData { } };
        result.postLayoutData->canCut = editor->canCut();
        result.postLayoutData->canCopy = editor->canCopy();
        result.postLayoutData->canPaste = editor->canEdit();

        if (!result.visualData) {
            result.visualData = EditorState::VisualData { };
            result.visualData->rootFrameID = frame->rootFrame().frameID();
        }
    }

    getPlatformEditorState(*frame, result);

    return result;
}

void WebPage::changeFontAttributes(WebCore::FontAttributeChanges&& changes)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->selection().selection().isContentEditable())
        protect(frame->editor())->applyStyleToSelection(changes.createEditingStyle(), changes.editAction(), Editor::ColorFilterMode::InvertColor);
}

void WebPage::changeFont(WebCore::FontChanges&& changes)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->selection().selection().isContentEditable())
        protect(frame->editor())->applyStyleToSelection(changes.createEditingStyle(), EditAction::SetFont, Editor::ColorFilterMode::InvertColor);
}

void WebPage::executeEditCommandWithCallback(const String& commandName, const String& argument, CompletionHandler<void()>&& completionHandler)
{
    executeEditCommand(commandName, argument);
#if PLATFORM(IOS_FAMILY)
    flushPendingFocusedElementUpdateIfNeeded();
#endif
    completionHandler();
}

void WebPage::selectAll()
{
    executeEditingCommand("SelectAll"_s, { });
    platformDidSelectAll();
}

bool WebPage::shouldDispatchSyntheticMouseEventsWhenModifyingSelection() const
{
    RefPtr localTopDocument = protect(corePage())->localTopDocument();
    return localTopDocument && localTopDocument->quirks().shouldDispatchSyntheticMouseEventsWhenModifyingSelection();
}

void WebPage::updateRemoteMainFrameViewDelegatedScrolling()
{
    RefPtr drawingArea = m_drawingArea;
    if (!drawingArea)
        return;

    RefPtr remoteMainFrame = dynamicDowncast<WebCore::RemoteFrame>(protect(corePage())->mainFrame());
    if (!remoteMainFrame)
        return;

    if (RefPtr view = remoteMainFrame->view())
        view->setDelegatedScrollingMode(drawingArea->delegatedScrollingMode());
}

#if !PLATFORM(IOS_FAMILY)

void WebPage::platformDidSelectAll()
{
}

#endif // !PLATFORM(IOS_FAMILY)

#if !PLATFORM(COCOA)
std::pair<URL, WebCore::DidFilterLinkDecoration> WebPage::applyLinkDecorationFilteringWithResult(const URL& url, WebCore::LinkDecorationFilteringTrigger)
{
    return { url, WebCore::DidFilterLinkDecoration::No };
}

void WebPage::bindRemoteAccessibilityFrames(int, WebCore::FrameIdentifier, WebCore::AccessibilityRemoteToken, CompletionHandler<void(WebCore::AccessibilityRemoteToken, int)>&& completionHandler)
{
    completionHandler({ }, { });
}

void WebPage::resolveAccessibilityHitTestForTesting(WebCore::FrameIdentifier, const WebCore::IntPoint&, CompletionHandler<void(String&&)>&& completionHandler)
{
    completionHandler({ });
}

void WebPage::updateRemotePageOffsetInMainFrame(WebCore::FrameIdentifier, WebCore::IntPoint)
{
}

#endif

void WebPage::rebindRemoteAccessibilityFrames(WebCore::FrameIdentifier frameID)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr remoteSubframe = webFrame ? webFrame->coreRemoteFrame() : nullptr;
    RefPtr parentFrame = remoteSubframe ? dynamicDowncast<WebCore::LocalFrame>(remoteSubframe->tree().parent()) : nullptr;
    RefPtr parentDocument = parentFrame ? parentFrame->document() : nullptr;
    if (CheckedPtr cache = parentDocument ? parentDocument->axObjectCache() : nullptr)
        cache->remoteFrameDidChangeProcess(*remoteSubframe);
}

void WebPage::repostAccessibilityFocusInFrame(WebCore::FrameIdentifier frameID)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr subframe = webFrame ? webFrame->coreLocalFrame() : nullptr;
    RefPtr subframeDocument = subframe ? subframe->document() : nullptr;
    if (CheckedPtr cache = subframeDocument ? subframeDocument->axObjectCache() : nullptr)
        cache->repostFocusedUIElementChanged();
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
void WebPage::updateRemotePageAccessibilityInheritedState(WebCore::FrameIdentifier frameID, const WebCore::InheritedFrameState& state)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    RefPtr document = coreFrame->document();
    if (!document)
        return;

    CheckedPtr cache = document->axObjectCache();
    if (!cache)
        return;

    cache->setFrameInheritedState(*coreFrame, state);
}

void WebPage::updateRemotePageAccessibilityScreenPosition(WebCore::FrameIdentifier frameID, const WebCore::AXFrameGeometry& geometry)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    RefPtr document = coreFrame ? coreFrame->document() : nullptr;
    if (CheckedPtr cache = document ? document->axObjectCache() : nullptr)
        cache->setFrameGeometry(*coreFrame, geometry);
}
#endif // ENABLE(ACCESSIBILITY_LOCAL_FRAME)

void WebPage::updateEditorStateAfterLayoutIfEditabilityChanged()
{
    // FIXME: We should update EditorStateIsContentEditable to track whether the state is richly
    // editable or plainttext-only.
    if (m_lastEditorStateWasContentEditable == EditorStateIsContentEditable::Unset)
        return;

    if (hasPendingEditorStateUpdate())
        return;

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    auto isEditable = frame->selection().selection().hasEditableStyle() ? EditorStateIsContentEditable::Yes : EditorStateIsContentEditable::No;
    if (m_lastEditorStateWasContentEditable != isEditable)
        scheduleFullEditorStateUpdate();
}

NODELETE static OptionSet<RenderAsTextFlag> toRenderAsTextFlags(unsigned options)
{
    OptionSet<RenderAsTextFlag> flags;

    if (options & RenderTreeShowAllLayers)
        flags.add(RenderAsTextFlag::ShowAllLayers);
    if (options & RenderTreeShowLayerNesting)
        flags.add(RenderAsTextFlag::ShowLayerNesting);
    if (options & RenderTreeShowCompositedLayers)
        flags.add(RenderAsTextFlag::ShowCompositedLayers);
    if (options & RenderTreeShowOverflow)
        flags.add(RenderAsTextFlag::ShowOverflow);
    if (options & RenderTreeShowSVGGeometry)
        flags.add(RenderAsTextFlag::ShowSVGGeometry);
    if (options & RenderTreeShowLayerFragments)
        flags.add(RenderAsTextFlag::ShowLayerFragments);

    return flags;
}

String WebPage::renderTreeExternalRepresentation(unsigned options) const
{
    return externalRepresentation(protect(m_mainFrame->coreLocalFrame()).get(), toRenderAsTextFlags(options));
}

String WebPage::renderTreeExternalRepresentationForPrinting() const
{
    return externalRepresentation(protect(m_mainFrame->coreLocalFrame()).get(), { RenderAsTextFlag::PrintingMode });
}

uint64_t WebPage::renderTreeSize() const
{
    if (RefPtr page = m_page)
        return page->renderTreeSize();
    return 0;
}

void WebPage::setHasResourceLoadClient(bool has)
{
    if (m_page)
        m_page->setHasResourceLoadClient(has);
}

void WebPage::setCanUseCredentialStorage(bool has)
{
    if (m_page)
        m_page->setCanUseCredentialStorage(has);
}

bool WebPage::isTrackingRepaints() const
{
    if (RefPtr view = localMainFrameView())
        return view->isTrackingRepaints();

    return false;
}

Ref<API::Array> WebPage::trackedRepaintRects()
{
    RefPtr view = localMainFrameView();
    if (!view)
        return API::Array::create();

    auto repaintRects = view->trackedRepaintRects().map([](auto& repaintRect) -> RefPtr<API::Object> {
        return API::Rect::create(toAPI(repaintRect));
    });
    return API::Array::create(WTF::move(repaintRects));
}

#if ENABLE(PDF_PLUGIN)

PluginView* WebPage::focusedPluginViewForFrame(LocalFrame& frame)
{
    if (auto* pluginDocument = dynamicDowncast<PluginDocument>(frame.document())) {
        if (pluginDocument->focusedElement() != pluginDocument->pluginElement())
            return nullptr;
        return pluginViewForFrame(&frame);
    }

    RefPtr document = frame.document();
    if (!document)
        return nullptr;

    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(document->focusedElement());
    if (!pluginElement)
        return nullptr;

    return dynamicDowncast<PluginView>(pluginElement->pluginWidget());
}

PluginView* WebPage::pluginViewForFrame(LocalFrame* frame)
{
    if (!frame)
        return nullptr;
    auto* document = dynamicDowncast<PluginDocument>(frame->document());
    if (!document)
        return nullptr;
    return downcast<PluginView>(document->pluginWidget());
}

PluginView* WebPage::mainFramePlugIn() const
{
    RefPtr localMainFrame = this->localMainFrame();
    return pluginViewForFrame(localMainFrame.get());
}

#endif

void WebPage::executeEditingCommand(const String& commandName, const String& argument)
{
    platformWillPerformEditingCommand();

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame)) {
        pluginView->handleEditingCommand(commandName, argument);
        return;
    }
#endif

    protect(frame->editor())->command(commandName).execute(argument);
}

void WebPage::setEditable(bool editable)
{
    protect(corePage())->setEditable(editable);
    corePage()->setTabKeyCyclesThroughElements(!editable);
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (editable) {
        protect(frame->editor())->applyEditingStyleToBodyElement();
        // If the page is made editable and the selection is empty, set it to something.
        if (frame->selection().isNone())
            protect(frame->selection())->setSelectionFromNone();
    }

    sendEditorStateUpdate();
}

void WebPage::increaseListLevel()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->increaseSelectionListLevel();
}

void WebPage::decreaseListLevel()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->decreaseSelectionListLevel();
}

void WebPage::changeListType()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->changeSelectionListType();
}

void WebPage::applyBlockPresentationIntent(const BlockPresentationIntent& intent)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->applyBlockPresentationIntent(intent);
}

void WebPage::setBaseWritingDirection(WritingDirection direction)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->setBaseWritingDirection(direction);
}

void WebPage::enterAcceleratedCompositingMode(WebCore::Frame& frame, GraphicsLayer* layer)
{
    protect(drawingArea())->setRootCompositingLayer(frame, layer);
}

void WebPage::exitAcceleratedCompositingMode(WebCore::Frame& frame)
{
    protect(drawingArea())->setRootCompositingLayer(frame, nullptr);
}

void WebPage::close(CompletionHandler<void()>&& completionHandler)
{
    if (m_isClosed) {
        completionHandler();
        return;
    }

    flushDeferredDidReceiveMouseEvent();

    WEBPAGE_RELEASE_LOG_FORWARDABLE(Loading, WebPageClose);

    if (RefPtr networkProcessConnection = WebProcess::singleton().existingNetworkProcessConnection())
        networkProcessConnection->connection().send(Messages::NetworkConnectionToWebProcess::ClearPageSpecificData(m_identifier), 0);

    m_isClosed = true;

    // If there is still no URL, then we never loaded anything in this page, so nothing to report.
    if (!m_mainFrame->url().isEmpty())
        reportUsedFeatures();

    if (WebProcess::singleton().injectedBundle())
        WebProcess::singleton().injectedBundle()->willDestroyPage(Ref { *this });

    if (RefPtr inspector = std::exchange(m_inspector, nullptr))
        inspector->disconnectFromPage();

    protect(m_page->inspectorController())->disconnectAllFrontends();

#if ENABLE(FULLSCREEN_API)
    if (auto manager = std::exchange(m_fullScreenManager, { }))
        manager->invalidate();
#endif

    if (RefPtr activePopupMenu = std::exchange(m_activePopupMenu, nullptr))
        activePopupMenu->disconnectFromPage();

    if (RefPtr activeOpenPanelResultListener = std::exchange(m_activeOpenPanelResultListener, nullptr))
        activeOpenPanelResultListener->disconnectFromPage();

    if (auto* activeColorChooser = m_activeColorChooser.get()) {
        activeColorChooser->disconnectFromPage();
        m_activeColorChooser = nullptr;
    }

#if PLATFORM(GTK)
    m_printOperation = nullptr;
#endif

    m_sandboxExtensionTracker.invalidate();

    m_textAutoSizingAdjustmentTimer.stop();

#if PLATFORM(IOS_FAMILY)
    invokePendingSyntheticClickCallback(SyntheticClickResult::PageInvalid);
    m_updateFocusedElementInformationTimer.stop();
#endif

#if ENABLE(CONTEXT_MENUS)
    m_contextMenuClient = makeUnique<API::InjectedBundle::PageContextMenuClient>();
#endif
    m_editorClient = makeUnique<API::InjectedBundle::EditorClient>();
    m_formClient = makeUnique<API::InjectedBundle::FormClient>();
    m_loaderClient = makeUnique<API::InjectedBundle::PageLoaderClient>();
    m_resourceLoadClient = makeUnique<API::InjectedBundle::ResourceLoadClient>();
    m_uiClient = makeUnique<API::InjectedBundle::PageUIClient>();

    m_printContext = nullptr;
    if (RefPtr localFrame = m_mainFrame->coreLocalFrame())
        localFrame->loader().detachFromParent();
    else {
        for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(m_page->rootFrames()))
            rootFrame->loader().detachFromParent();
    }

    if (RefPtr provisionalFrame = m_mainFrame->provisionalFrame())
        provisionalFrame->loader().detachFromParent();

#if ENABLE(SCROLLING_THREAD)
    if (m_useAsyncScrolling)
        protect(drawingArea())->unregisterScrollingTree();
#endif

    protect(corePage())->destroyRenderTrees();

    m_drawingArea = nullptr;
    m_webPageTesting = nullptr;
    m_textExtractionFilterPage = nullptr;
    m_cachedPageForRestorationID = std::nullopt;
    m_cachedPageForRestoration = nullptr;
    m_page = nullptr;

    bool isRunningModal = m_isRunningModal;
    m_isRunningModal = false;

#if PLATFORM(COCOA)
    if (RefPtr remoteObjectRegistry = m_remoteObjectRegistry.get())
        remoteObjectRegistry->close();
    ASSERT(!m_remoteObjectRegistry);
#endif

    auto& webProcess = WebProcess::singleton();
    webProcess.removeMessageReceiver(Messages::WebPage::messageReceiverName(), m_identifier);
    // FIXME: This should be done in the object destructors, and the objects themselves should be message receivers.
    webProcess.removeMessageReceiver(Messages::WebInspectorBackend::messageReceiverName(), m_identifier);
    webProcess.removeMessageReceiver(Messages::WebInspectorUI::messageReceiverName(), m_identifier);
    webProcess.removeMessageReceiver(Messages::RemoteWebInspectorUI::messageReceiverName(), m_identifier);
#if ENABLE(FULLSCREEN_API)
    webProcess.removeMessageReceiver(Messages::WebFullScreenManager::messageReceiverName(), m_identifier);
#endif
#if PLATFORM(COCOA) || PLATFORM(GTK)
    m_viewGestureGeometryCollector = nullptr;
#endif

    stopObservingNowPlayingMetadata();

    String processDisplayName = m_processDisplayName;

    // The WebPage can be destroyed by this call.
    WebProcess::singleton().removeWebPage(m_identifier);

    WebProcess::singleton().updateActivePages(processDisplayName);

    if (isRunningModal)
        RunLoop::mainSingleton().stop();

    // Unloading the page may have started keepalive loads, such as a beacon sent from pagehide, which are
    // only queued on the network process connection so far. The UI process may terminate this process as
    // soon as it gets the reply, so make sure the network process received them first.
    if (RefPtr networkProcessConnection = WebProcess::singleton().existingNetworkProcessConnection()) {
        networkProcessConnection->connection().sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::FlushNetworkProcessIPC(), WTF::move(completionHandler));
        return;
    }

    completionHandler();
}

void WebPage::dispatchPendingNavigateEventForProcessSwap(WebCore::FrameIdentifier frameID, WebCore::PendingNavigateEventIdentifier pendingNavigateEventID, CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    completionHandler(webFrame && !webFrame->dispatchPendingNavigateEventAfterNavigationPolicy(pendingNavigateEventID));
}

void WebPage::tryClose(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    if (!coreFrame) {
        completionHandler(false);
        return;
    }
    completionHandler(coreFrame->loader().shouldClose());
}

void WebPage::closeFromRemoteFrame()
{
    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame)
        return;

    if (RefPtr window = localMainFrame->window())
        window->close();
}

void WebPage::dispatchCrossOriginBeforeUnloadCheckForFrame(WebCore::FrameIdentifier frameID, WebCore::SecurityOriginData&& navigatingFrameOrigin)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return;

    RefPtr document = webFrame->coreLocalFrame() ? webFrame->coreLocalFrame()->document() : nullptr;
    if (!document)
        return;

    RefPtr window = document->window();
    if (!window || !window->hasEventListeners(eventNames().beforeunloadEvent))
        return;

    Ref frameOrigin = document->securityOrigin();
    if (frameOrigin->isSameOriginDomain(navigatingFrameOrigin.securityOrigin()))
        return;

    document->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Blocked attempt to show beforeunload confirmation dialog on behalf of a frame with different security origin. Protocols, domains, and ports must match."_s);
}

void WebPage::sendClose()
{
    send(Messages::WebPageProxy::ClosePage());
}

bool WebPage::suspendForProcessSwap()
{
    flushDeferredDidReceiveMouseEvent();

    RefPtr page = corePage();
    if (!page)
        return false;

    findController().hideFindUI();

    // FIXME: Make this work if the main frame is not a LocalFrame.
    RefPtr currentHistoryItem = m_mainFrame->coreLocalFrame()->loader().history().currentItem();
    if (!currentHistoryItem)
        return false;

    if (!BackForwardCache::singleton().addIfCacheable(currentHistoryItem->frameItemID(), *page, LoadWillContinueInAnotherProcess::Yes))
        return false;

    // Back/forward cache does not break the opener link for the main frame (only does so for the subframes) because the
    // main frame is normally re-used for the navigation. However, in the case of process-swapping, the main frame
    // is now hosted in another process and the one in this process is in the cache.
    if (RefPtr frame = m_mainFrame->coreLocalFrame())
        frame->detachFromAllOpenedFrames();

    return true;
}

void WebPage::loadURLInFrame(URL&& url, const String& referrer, FrameIdentifier frameID, AllowFragmentNavigationToCurrentURL allowFragmentNavigationToCurrentURL)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreLocalFrame = frame->coreLocalFrame();
    FrameLoadRequest frameLoadRequest { *coreLocalFrame, ResourceRequest(URL { url }, referrer) };
    frameLoadRequest.setAllowFragmentNavigationToCurrentURL(allowFragmentNavigationToCurrentURL);
    coreLocalFrame->loader().load(WTF::move(frameLoadRequest));
}

void WebPage::loadDataInFrame(std::span<const uint8_t> data, String&& type, String&& encodingName, URL&& baseURL, FrameIdentifier frameID, const AgentClusterAssignment& agentClusterAssignment)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;
    ASSERT(&mainWebFrame() != frame);

    Ref sharedBuffer = SharedBuffer::create(data);
    auto response = ResourceResponse::responseForMIMEType(URL { baseURL }, type, sharedBuffer->size(), encodingName);
    SubstituteData substituteData(WTF::move(sharedBuffer), URL { baseURL }, WTF::move(response), SubstituteData::SessionHistoryVisibility::Hidden);
    m_pendingAgentClusterAssignment = agentClusterAssignment;
    auto pendingAgentClusterAssignmentScope = makeScopeExit([this] {
        m_pendingAgentClusterAssignment = std::nullopt;
    });
    protect(frame->coreLocalFrame()->loader())->load(FrameLoadRequest(protect(*frame->coreLocalFrame()), ResourceRequest(WTF::move(baseURL)), WTF::move(substituteData)));
}

void WebPage::applyMonitorUnloadToIFrameElement(FrameIdentifier frameID, WebCore::IFrameUnloadReason reason)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr<HTMLFrameOwnerElement> ownerElement;
    // The child frame is remote here because its content runs in another process.
    // WebPageProxy routed this message to this process because it hosts the parent
    // frame, so the <iframe> ownerElement lives in our parent document and is non-null.
    if (RefPtr remoteFrame = frame->coreRemoteFrame())
        ownerElement = remoteFrame->ownerElement();
    else if (RefPtr localFrame = frame->coreLocalFrame())
        ownerElement = localFrame->ownerElement();

    RefPtr iframeElement = dynamicDowncast<HTMLIFrameElement>(ownerElement.get());
    if (!iframeElement)
        return;

    switch (reason) {
    case WebCore::IFrameUnloadReason::MemoryMonitor:
        LocalFrame::applyMemoryMonitorErrorToIFrameElement(*iframeElement);
        return;
    case WebCore::IFrameUnloadReason::ResourceMonitor:
#if ENABLE(CONTENT_EXTENSIONS)
        LocalFrame::applyResourceMonitorErrorToIFrameElement(*iframeElement);
#endif
        return;
    }
}

#if ENABLE(CONTENT_EXTENSIONS)
void WebPage::addNetworkUsageToResourceMonitor(FrameIdentifier frameID, uint64_t bytes)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != this)
        return;

    RefPtr localFrame = frame->coreLocalFrame();
    RefPtr document = localFrame ? localFrame->document() : nullptr;
    if (!document)
        return;

    if (RefPtr resourceMonitor = document->resourceMonitorIfExists())
        resourceMonitor->addNetworkUsage(bytes);
}
#endif

#if !PLATFORM(COCOA)
void WebPage::platformDidReceiveLoadParameters(const LoadParameters& loadParameters)
{
}
#endif

void WebPage::createProvisionalFrame(ProvisionalFrameCreationParameters&& parameters)
{
    RefPtr frame = WebProcess::singleton().webFrame(parameters.frameID);
    if (!frame || frame->page() != this)
        return;

    frame->createProvisionalFrame(WTF::move(parameters));
}

void WebPage::loadDidCommitInAnotherProcess(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier hostingProcessID, std::optional<WebCore::LayerHostingContextIdentifier> layerHostingContextIdentifier, RefPtr<WebCore::DocumentSyncData>&& topDocumentSyncData, std::optional<BackForwardItemIdentifiers>&& cacheIdentifiers, CompletionHandler<void(DidCacheOutgoingDocument)>&& completionHandler)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != this)
        return completionHandler(DidCacheOutgoingDocument::No);

    if (frame->isMainFrame())
        foundTextRangeController().removeLayerForFindOverlay();

    auto didCache = frame->loadDidCommitInAnotherProcess(hostingProcessID, layerHostingContextIdentifier, WTF::move(cacheIdentifiers));

    if (topDocumentSyncData) {
        if (RefPtr page = corePage())
            page->updateTopDocumentSyncData(topDocumentSyncData.releaseNonNull());
    }

    completionHandler(didCache);
}

void WebPage::loadRequest(LoadParameters&& loadParameters)
{
    WEBPAGE_RELEASE_LOG_FORWARDABLE(Loading, WebPageLoadRequest, loadParameters.navigationID ? loadParameters.navigationID->object().toUInt64() : 0, static_cast<unsigned>(loadParameters.shouldTreatAsContinuingLoad), loadParameters.request.isAppInitiated(), loadParameters.existingNetworkResourceLoadIdentifierToResume ? loadParameters.existingNetworkResourceLoadIdentifierToResume->toUInt64() : 0);

    RefPtr frame = loadParameters.frameIdentifier ? WebProcess::singleton().webFrame(*loadParameters.frameIdentifier) : m_mainFrame.ptr();
    if (!frame) {
        ASSERT_NOT_REACHED();
        return;
    }
    RefPtr localFrame = frame->coreLocalFrame() ? frame->coreLocalFrame() : frame->provisionalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    setLastNavigationWasAppInitiated(loadParameters.request.isAppInitiated());

#if ENABLE(APP_BOUND_DOMAINS)
    setIsNavigatingToAppBoundDomain(loadParameters.isNavigatingToAppBoundDomain, *frame);
#endif

    WebProcess::singleton().webLoaderStrategy().setExistingNetworkResourceLoadIdentifierToResume(loadParameters.existingNetworkResourceLoadIdentifierToResume);
    auto resumingLoadScope = makeScopeExit([] {
        WebProcess::singleton().webLoaderStrategy().setExistingNetworkResourceLoadIdentifierToResume(std::nullopt);
    });

    m_shouldConsiderEnhancedSecurityForInsecureResponseForCurrentNavigation = loadParameters.shouldConsiderEnhancedSecurityForInsecureResponse;

    SendStopResponsivenessTimer stopper;

    m_pendingNavigationID = loadParameters.navigationID;
    m_pendingRedirectResponseForInspector = WTF::move(loadParameters.redirectResponseForInspector);
    m_internals->pendingWebsitePolicies = WTF::move(loadParameters.websitePolicies);
    m_internals->pendingContentExtensionsDisabledByReload = loadParameters.contentExtensionsDisabledByReload;
    m_pendingUnpartitionedStorageSite = WTF::move(loadParameters.unpartitionedStorageSite);
    m_pendingAgentClusterAssignment = loadParameters.agentClusterAssignment;
    auto pendingAgentClusterAssignmentScope = makeScopeExit([this] {
        m_pendingAgentClusterAssignment = std::nullopt;
        m_internals->pendingContentExtensionsDisabledByReload = false;
    });

    m_sandboxExtensionTracker.beginLoad(WTF::move(loadParameters.sandboxExtensionHandle));

    // Let the InjectedBundle know we are about to start the load, passing the user data from the UIProcess
    // to all the client to set up any needed state.
    m_loaderClient->willLoadURLRequest(*this, loadParameters.request, WebProcess::singleton().transformHandlesToObjects(protect(loadParameters.userData.object()).get()).get());

    platformDidReceiveLoadParameters(loadParameters);

    if (loadParameters.originatingFrame && !loadParameters.frameIdentifier)
        m_mainFrameNavigationInitiator = makeUnique<FrameInfoData>(*loadParameters.originatingFrame);

    if (RefPtr currentHistoryItem = WTF::move(loadParameters.currentHistoryItemForReattach))
        protect(localFrame->loader())->history().setCurrentItem(toHistoryItem(m_historyItemClient, *currentHistoryItem));

    // Initate the load in WebCore.
    ASSERT(localFrame->document());
    FrameLoadRequest frameLoadRequest { *localFrame, WTF::move(loadParameters.request) };
    frameLoadRequest.setOriginalNavigationStartTime(loadParameters.originalNavigationStartTime);
    frameLoadRequest.setShouldOpenExternalURLsPolicy(loadParameters.shouldOpenExternalURLsPolicy);
    frameLoadRequest.setShouldTreatAsContinuingLoad(loadParameters.shouldTreatAsContinuingLoad);
    frameLoadRequest.setLockHistory(loadParameters.lockHistory);
    frameLoadRequest.setLockBackForwardList(loadParameters.lockBackForwardList);
    frameLoadRequest.setNavigationHistoryBehavior(loadParameters.navigationHistoryBehavior);
    frameLoadRequest.setReplaceIfNotCompletelyLoaded(loadParameters.replaceIfNotCompletelyLoaded);
    frameLoadRequest.setClientRedirectSourceForHistory(WTF::move(loadParameters.clientRedirectSourceForHistory));
    frameLoadRequest.setIsHandledByAboutSchemeHandler(loadParameters.isHandledByAboutSchemeHandler);
    if (loadParameters.isRequestFromClientOrUserInput)
        frameLoadRequest.setIsRequestFromClientOrUserInput();
    frameLoadRequest.setHasCrossOriginRedirect(loadParameters.hasCrossOriginRedirect);
    frameLoadRequest.setAllowFragmentNavigationToCurrentURL(loadParameters.allowFragmentNavigationToCurrentURL);
    if (loadParameters.advancedPrivacyProtections)
        frameLoadRequest.setAdvancedPrivacyProtections(*loadParameters.advancedPrivacyProtections);
    if (loadParameters.originalRequest)
        frameLoadRequest.setOriginalResourceRequest(*loadParameters.originalRequest);

    if (loadParameters.effectiveSandboxFlags)
        localFrame->updateSandboxFlags(*loadParameters.effectiveSandboxFlags, Frame::NotifyUIProcess::No);

    if (auto ownerPermissionsPolicy = std::exchange(loadParameters.ownerPermissionsPolicy, { }))
        localFrame->setOwnerPermissionsPolicy(WTF::move(*ownerPermissionsPolicy));

    localFrame->loader().setNavigationUpgradeToHTTPSBehavior(loadParameters.navigationUpgradeToHTTPSBehavior);
    localFrame->loader().setRequiredCookiesVersion(loadParameters.requiredCookiesVersion);

    if (loadParameters.isHistoryItemNavigation)
        localFrame->loader().setShouldReportResourceTimingToParentFrame(false);

    std::optional<UserGestureIndicator> userGestureIndicator;
    if (loadParameters.hadUserGesture && loadParameters.shouldTreatAsContinuingLoad != ShouldTreatAsContinuingLoad::No)
        userGestureIndicator.emplace(IsProcessingUserGesture::Yes);

    localFrame->loader().load(WTF::move(frameLoadRequest), WTF::move(loadParameters.requester));
    m_pendingRedirectResponseForInspector = { };
    m_pendingUnpartitionedStorageSite = std::nullopt;

    ASSERT(!m_pendingNavigationID);
    ASSERT(!m_internals->pendingWebsitePolicies);
}

// LoadRequestWaitingForProcessLaunch should never be sent to the WebProcess. It must always be converted to a LoadRequest message.
void WebPage::loadRequestWaitingForProcessLaunch(LoadParameters&&, URL&&, WebPageProxyIdentifier, bool)
{
    RELEASE_ASSERT_NOT_REACHED();
}

void WebPage::loadDataImpl(std::optional<WebCore::NavigationIdentifier> navigationID, ShouldTreatAsContinuingLoad shouldTreatAsContinuingLoad, std::optional<WebsitePoliciesData>&& websitePolicies, Ref<FragmentedSharedBuffer>&& sharedBuffer, ResourceRequest&& request, ResourceResponse&& response, URL&& unreachableURL, const UserData& userData, std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, SubstituteData::SessionHistoryVisibility sessionHistoryVisibility, ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicy)
{
#if ENABLE(APP_BOUND_DOMAINS)
    Ref mainFrame = m_mainFrame.copyRef();
    setIsNavigatingToAppBoundDomain(isNavigatingToAppBoundDomain, mainFrame.get());
    mainFrame->setIsSafeBrowsingCheckOngoing(SafeBrowsingCheckOngoing::No);
#else
    UNUSED_PARAM(isNavigatingToAppBoundDomain);
#endif

    SendStopResponsivenessTimer stopper;

    m_pendingNavigationID = navigationID;
    m_internals->pendingWebsitePolicies = WTF::move(websitePolicies);

    SubstituteData substituteData(WTF::move(sharedBuffer), WTF::move(unreachableURL), WTF::move(response), sessionHistoryVisibility);

    // Let the InjectedBundle know we are about to start the load, passing the user data from the UIProcess
    // to all the client to set up any needed state.
    m_loaderClient->willLoadDataRequest(*this, request, substituteData.content(), substituteData.mimeType(), substituteData.textEncoding(), substituteData.failingURL(), WebProcess::singleton().transformHandlesToObjects(protect(userData.object()).get()).get());

    RefPtr localFrame = m_mainFrame->coreLocalFrame() ? m_mainFrame->coreLocalFrame() : m_mainFrame->provisionalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    // Initate the load in WebCore.
    FrameLoadRequest frameLoadRequest(*localFrame, WTF::move(request), WTF::move(substituteData));
    frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLsPolicy);
    frameLoadRequest.setShouldTreatAsContinuingLoad(shouldTreatAsContinuingLoad);
    frameLoadRequest.setIsRequestFromClientOrUserInput();
    localFrame->loader().load(WTF::move(frameLoadRequest));
}

void WebPage::loadData(LoadParameters&& loadParameters)
{
    WEBPAGE_RELEASE_LOG(Loading, "loadData: navigationID=%" PRIu64 ", shouldTreatAsContinuingLoad=%u", loadParameters.navigationID ? loadParameters.navigationID->object().toUInt64() : 0, static_cast<unsigned>(loadParameters.shouldTreatAsContinuingLoad));

    platformDidReceiveLoadParameters(loadParameters);

    RefPtr sharedBuffer = loadParameters.data;
    if (!sharedBuffer) {
        ASSERT_NOT_REACHED();
        return;
    }

    URL baseURL;
    if (loadParameters.baseURLString.isEmpty())
        baseURL = aboutBlankURL();
    else {
        baseURL = URL { WTF::move(loadParameters.baseURLString).releaseImpl() };
        if (baseURL.isValid() && !baseURL.protocolIsInHTTPFamily())
            LegacySchemeRegistry::registerURLSchemeAsHandledBySchemeHandler(baseURL.protocol().toString());
    }

    if (loadParameters.isServiceWorkerLoad && corePage())
        corePage()->markAsServiceWorkerPage();

    auto response = ResourceResponse::responseForMIMEType(URL(), loadParameters.MIMEType, sharedBuffer->size(), loadParameters.encodingName);
    m_pendingAgentClusterAssignment = loadParameters.agentClusterAssignment;
    auto pendingAgentClusterAssignmentScope = makeScopeExit([this] {
        m_pendingAgentClusterAssignment = std::nullopt;
    });
    loadDataImpl(loadParameters.navigationID, loadParameters.shouldTreatAsContinuingLoad, WTF::move(loadParameters.websitePolicies), sharedBuffer.releaseNonNull(), ResourceRequest(WTF::move(baseURL)), WTF::move(response), URL(), loadParameters.userData, loadParameters.isNavigatingToAppBoundDomain, loadParameters.sessionHistoryVisibility, loadParameters.shouldOpenExternalURLsPolicy);
}

void WebPage::loadAlternateHTML(LoadParameters&& loadParameters)
{
    platformDidReceiveLoadParameters(loadParameters);

    URL baseURL = loadParameters.baseURLString.isEmpty() ? aboutBlankURL() : URL { WTF::move(loadParameters.baseURLString).releaseImpl() };
    URL unreachableURL = loadParameters.unreachableURLString.isEmpty() ? URL() : URL { WTF::move(loadParameters.unreachableURLString).releaseImpl() };
    URL provisionalLoadErrorURL = loadParameters.provisionalLoadErrorURLString.isEmpty() ? URL() : URL { WTF::move(loadParameters.provisionalLoadErrorURLString).releaseImpl() };
    RefPtr sharedBuffer = loadParameters.data;
    if (!sharedBuffer) {
        ASSERT_NOT_REACHED();
        return;
    }
    RefPtr localFrame = m_mainFrame->coreLocalFrame() ? m_mainFrame->coreLocalFrame() : m_mainFrame->provisionalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        return;
    }
    Ref frameLoader = localFrame->loader();
    frameLoader->setProvisionalLoadErrorBeingHandledURL(provisionalLoadErrorURL);
    if (RefPtr historyItemState = WTF::move(loadParameters.provisionalLoadErrorHistoryItem); historyItemState && loadParameters.provisionalLoadErrorLoadType)
        frameLoader->setProvisionalLoadErrorBeingHandledHistoryItem(toHistoryItem(m_historyItemClient, *historyItemState), *loadParameters.provisionalLoadErrorLoadType);

    auto response = ResourceResponse::responseForMIMEType(URL(), loadParameters.MIMEType, sharedBuffer->size(), loadParameters.encodingName);
    m_pendingAgentClusterAssignment = loadParameters.agentClusterAssignment;
    auto pendingAgentClusterAssignmentScope = makeScopeExit([this] {
        m_pendingAgentClusterAssignment = std::nullopt;
    });
    loadDataImpl(loadParameters.navigationID, loadParameters.shouldTreatAsContinuingLoad, WTF::move(loadParameters.websitePolicies), sharedBuffer.releaseNonNull(), ResourceRequest(WTF::move(baseURL)), WTF::move(response), WTF::move(unreachableURL), loadParameters.userData, loadParameters.isNavigatingToAppBoundDomain, WebCore::SubstituteData::SessionHistoryVisibility::Hidden);
    frameLoader->setProvisionalLoadErrorBeingHandledURL({ });
}

void WebPage::loadSimulatedRequestAndResponse(LoadParameters&& loadParameters, ResourceResponse&& simulatedResponse)
{
    setLastNavigationWasAppInitiated(loadParameters.request.isAppInitiated());
    RefPtr sharedBuffer = loadParameters.data;
    if (!sharedBuffer) {
        ASSERT_NOT_REACHED();
        return;
    }
    loadDataImpl(loadParameters.navigationID, loadParameters.shouldTreatAsContinuingLoad, WTF::move(loadParameters.websitePolicies), sharedBuffer.releaseNonNull(), WTF::move(loadParameters.request), WTF::move(simulatedResponse), URL(), loadParameters.userData, loadParameters.isNavigatingToAppBoundDomain, SubstituteData::SessionHistoryVisibility::Visible);
}

void WebPage::stopLoading()
{
    stopLoadingInRootFrames(AbortOngoingNavigation::Yes);
}

// Only the main frame's Navigation API navigation can be left alone.
void WebPage::stopLoadingInRootFrames(AbortOngoingNavigation abortOngoingNavigation)
{
    if (!m_page)
        return;

    SendStopResponsivenessTimer stopper;

    RefPtr localMainFrame = m_page->localMainFrame();
    for (Ref frame : copyToVectorOf<Ref<LocalFrame>>(m_page->rootFrames()))
        frame->loader().stopForUserCancel(DeferCheckLoadComplete::No, frame.ptr() == localMainFrame ? abortOngoingNavigation : AbortOngoingNavigation::Yes, NotifyRemoteChildren::No);

    if (localMainFrame)
        localMainFrame->loader().completePageTransitionIfNeeded();
}

void WebPage::stopLoadingDueToProcessSwap(WebCore::NavigationIdentifier navigationID)
{
    SetForScope isStoppingLoadingDueToProcessSwap(m_isStoppingLoadingDueToProcessSwap, true);
    if (m_mainFrame->cancelProvisionalLoadDueToProcessSwap(navigationID))
        stopLoadingInRootFrames(AbortOngoingNavigation::No);
}

void WebPage::keepBlobURLAliveForNewWindowNavigation(URL&& blobURL, std::optional<SecurityOriginData>&& topOrigin)
{
    m_blobURLLifetimeExtensionForNewWindowNavigation = URLKeepingBlobAlive(blobURL, topOrigin);
}

void WebPage::releaseKeptBlobURLForNewWindowNavigation()
{
    m_blobURLLifetimeExtensionForNewWindowNavigation.clear();
}

bool WebPage::defersLoading() const
{
    return m_page->defersLoading();
}

void WebPage::reload(WebCore::NavigationIdentifier navigationID, OptionSet<WebCore::ReloadOption> reloadOptions, SandboxExtension::Handle&& sandboxExtensionHandle)
{
    SendStopResponsivenessTimer stopper;

    ASSERT(!m_mainFrame->coreLocalFrame()->loader().frameHasLoaded() || !m_pendingNavigationID);
    m_pendingNavigationID = navigationID;

    Ref mainFrame = m_mainFrame;
    m_sandboxExtensionTracker.beginReload(mainFrame.ptr(), WTF::move(sandboxExtensionHandle));
    if (m_page && mainFrame->coreLocalFrame()) {
        bool isRequestFromClientOrUserInput = true;
        protect(mainFrame->coreLocalFrame()->loader())->reload(reloadOptions, isRequestFromClientOrUserInput);
    } else
        ASSERT_NOT_REACHED();

    if (m_pendingNavigationID) {
        // This can happen if FrameLoader::reload() returns early because the document URL is empty.
        // The reload does nothing so we need to reset the pending navigation. See webkit.org/b/153210.
        m_pendingNavigationID = std::nullopt;
    }
}

static bool isLoadingForNavigation(LocalFrame& frame, NavigationIdentifier navigationID)
{
    auto& loader = frame.loader();
    RefPtr policyDocumentLoader = loader.policyDocumentLoader();
    if (policyDocumentLoader && policyDocumentLoader->navigationID() == navigationID)
        return true;
    RefPtr provisionalDocumentLoader = loader.provisionalDocumentLoader();
    return provisionalDocumentLoader && provisionalDocumentLoader->navigationID() == navigationID;
}

static bool didApplyTraversal(LocalFrame& frame, HistoryItem& item)
{
    auto& loader = frame.loader();
    if (loader.hasDeferredTraversal())
        return true;
    RefPtr currentItem = loader.history().currentItem();
    return currentItem && currentItem->itemSequenceNumber() == item.itemSequenceNumber();
}

void WebPage::goToBackForwardItem(GoToBackForwardItemParameters&& parameters, CompletionHandler<void(FrameTraversalResult)>&& completionHandler)
{
    WEBPAGE_RELEASE_LOG(Loading, "goToBackForwardItem: navigationID=%" PRIu64 ", backForwardItemID=%s, shouldTreatAsContinuingLoad=%u, lastNavigationWasAppInitiated=%d, existingNetworkResourceLoadIdentifierToResume=%" PRIu64, parameters.navigationID.object().toUInt64(), parameters.frameState->itemID->toString(), static_cast<unsigned>(parameters.shouldTreatAsContinuingLoad), parameters.lastNavigationWasAppInitiated, parameters.existingNetworkResourceLoadIdentifierToResume ? parameters.existingNetworkResourceLoadIdentifierToResume->toUInt64() : 0);
    SendStopResponsivenessTimer stopper;

    m_sandboxExtensionTracker.beginLoad(WTF::move(parameters.sandboxExtensionHandle));

    m_lastNavigationWasAppInitiated = parameters.lastNavigationWasAppInitiated;
    if (RefPtr localMainFrame = corePage()->localMainFrame()) {
        if (RefPtr documentLoader = localMainFrame->loader().documentLoader())
            documentLoader->setLastNavigationWasAppInitiated(parameters.lastNavigationWasAppInitiated);
    }

    WebProcess::singleton().webLoaderStrategy().setExistingNetworkResourceLoadIdentifierToResume(parameters.existingNetworkResourceLoadIdentifierToResume);
    auto resumingLoadScope = makeScopeExit([] {
        WebProcess::singleton().webLoaderStrategy().setExistingNetworkResourceLoadIdentifierToResume(std::nullopt);
    });

    ASSERT(isBackForwardLoadType(parameters.backForwardType));

    ASSERT(!corePage()->settings().useUIProcessForBackForwardItemLoading() || parameters.frameState->children.isEmpty());
    Ref item = toHistoryItem(m_historyItemClient, protect(parameters.frameState));

    LOG_WITH_STREAM(Loading, stream << "In WebProcess pid "_s << getCurrentProcessID() << ", WebPage "_s << m_identifier.toUInt64() << " is navigating to back/forward URL "_s << item->url().string());

#if PLATFORM(COCOA)
    WebCore::PublicSuffixStore::singleton().addPublicSuffix(parameters.publicSuffix);
#endif

    m_pendingNavigationID = parameters.navigationID;
    m_pendingRedirectResponseForInspector = WTF::move(parameters.redirectResponseForInspector);
    m_internals->pendingWebsitePolicies = WTF::move(parameters.websitePolicies);
    m_pendingAgentClusterAssignment = parameters.agentClusterAssignment;
    auto pendingAgentClusterAssignmentScope = makeScopeExit([this] {
        m_pendingAgentClusterAssignment = std::nullopt;
        m_pendingRedirectResponseForInspector = { };
    });

    Ref targetFrame = m_mainFrame;
    if (RefPtr historyItemFrame = WebProcess::singleton().webFrame(item->frameID()); historyItemFrame && historyItemFrame->page() == this)
        targetFrame = historyItemFrame.releaseNonNull();

    if (RefPtr targetLocalFrame = targetFrame->provisionalFrame() ? targetFrame->provisionalFrame() : targetFrame->coreLocalFrame()) {
        if (targetFrame.ptr() == m_mainFrame.ptr())
            targetLocalFrame->loader().setNavigationUpgradeToHTTPSBehavior(item->url().protocolIs("http"_s) ? NavigationUpgradeToHTTPSBehavior::Disabled : NavigationUpgradeToHTTPSBehavior::BasedOnPolicy);
        targetLocalFrame->loader().setRedirectedRequestForContinuingHistoryLoad(WTF::move(parameters.redirectedRequest));
        auto redirectedRequestScope = makeScopeExit([targetLocalFrame] {
            targetLocalFrame->loader().setRedirectedRequestForContinuingHistoryLoad(std::nullopt);
        });
        protect(corePage())->goToItem(*targetLocalFrame, item, parameters.backForwardType, parameters.shouldTreatAsContinuingLoad, parameters.shouldRestoreFromBackForwardCache, [weakTargetLocalFrame = WeakPtr { *targetLocalFrame }, item, navigationID = parameters.navigationID, completionHandler = WTF::move(completionHandler)] mutable {
            RefPtr targetLocalFrame = weakTargetLocalFrame;
            if (!targetLocalFrame) {
                completionHandler(FrameTraversalResult::NotTaken);
                return;
            }
            if (isLoadingForNavigation(*targetLocalFrame, navigationID)) {
                completionHandler(FrameTraversalResult::StartedLoad);
                return;
            }
            completionHandler(didApplyTraversal(*targetLocalFrame, item) ? FrameTraversalResult::Taken : FrameTraversalResult::NotTaken);
        });
    } else {
        WEBPAGE_RELEASE_LOG_ERROR(ProcessSwapping, "goToBackForwardItem: No target local frame found for navigationID=%" PRIu64 ", backForwardItemID=%s — navigation silently dropped", parameters.navigationID.object().toUInt64(), parameters.frameState->itemID->toString());
        completionHandler(FrameTraversalResult::NotTaken);
    }
}

// GoToBackForwardItemWaitingForProcessLaunch should never be sent to the WebProcess. It must always be converted to a GoToBackForwardItem message.
void WebPage::goToBackForwardItemWaitingForProcessLaunch(GoToBackForwardItemParameters&&, WebKit::WebPageProxyIdentifier)
{
    RELEASE_ASSERT_NOT_REACHED();
}

void WebPage::tryRestoreScrollPosition()
{
    if (RefPtr localMainFrame = this->localMainFrame())
        localMainFrame->loader().history().restoreScrollPositionAndViewState();
}

WebPage* WebPage::fromCorePage(Page& page)
{
    auto& client = page.chrome().client();
    return client.isEmptyChromeClient() ? nullptr : downcast<WebChromeClient>(client).page();
}

void WebPage::setSize(const WebCore::IntSize& viewSize)
{
    if (m_viewSize == viewSize)
        return;

    m_viewSize = viewSize;
    RefPtr view = protect(protect(corePage())->mainFrame())->virtualView();
    if (!view) {
        ASSERT_NOT_REACHED();
        return;
    }

    view->resize(viewSize);
    protect(drawingArea())->setNeedsDisplay();

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    cacheAXSize(m_viewSize);
#endif
}

void WebPage::drawRect(GraphicsContext& graphicsContext, const IntRect& rect)
{
#if PLATFORM(MAC)
    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame)
        return;
    RefPtr mainFrameView = localMainFrame->view();
    LocalDefaultSystemAppearance localAppearance(mainFrameView && mainFrameView->useDarkAppearance());
#endif

    GraphicsContextStateSaver stateSaver(graphicsContext);
    graphicsContext.clip(rect);

    protect(m_mainFrame->coreLocalFrame()->view())->paint(graphicsContext, rect);

#if PLATFORM(GTK) || PLATFORM(WIN) || PLATFORM(PLAYSTATION) || PLATFORM(WPE)
    if (!m_page->settings().acceleratedCompositingEnabled() && m_page->inspectorController().enabled() && m_page->inspectorController().shouldShowOverlay()) {
        graphicsContext.beginTransparencyLayer(1);
        m_page->inspectorController().drawHighlight(graphicsContext);
        graphicsContext.endTransparencyLayer();
    }
#endif
}

double WebPage::textZoomFactor() const
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor())
        return pluginView->pageScaleFactor();
#endif

    RefPtr frame = m_mainFrame->coreLocalFrame();
    if (!frame)
        return 1;
    return frame->textZoomFactor();
}

void WebPage::didSetTextZoomFactor(double zoomFactor)
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor())
        return pluginView->setClampedPageScaleFactor(zoomFactor);
#endif

    if (!m_page)
        return;

    for (WeakRef frame : m_page->rootFrames())
        frame->setTextZoomFactor(static_cast<float>(zoomFactor));
}

double WebPage::pageZoomFactor() const
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor()) {
        // Note that this maps page *scale* factor to page *zoom* factor.
        return pluginView->pageScaleFactor();
    }
#endif

    RefPtr frame = m_mainFrame->coreLocalFrame();
    if (!frame)
        return 1;
    return frame->pageZoomFactor();
}

void WebPage::didSetPageZoomFactor(double zoomFactor)
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor()) {
        // Note that this maps page *zoom* factor to page *scale* factor.
        pluginView->setClampedPageScaleFactor(zoomFactor);
        return;
    }
#endif

    if (!m_page)
        return;

    for (WeakRef frame : m_page->rootFrames())
        frame->setPageZoomFactor(static_cast<float>(zoomFactor));
}

String WebPage::frameTextForTestingIncludingSubframes(bool includeSubframes)
{
    return m_mainFrame->frameTextForTesting(includeSubframes);
}

void WebPage::windowScreenDidChange(PlatformDisplayID displayID, std::optional<unsigned> nominalFramesPerSecond)
{
    m_page->chrome().windowScreenDidChange(displayID, nominalFramesPerSecond);

#if PLATFORM(MAC)
    WebProcess::singleton().updatePageScreenProperties();
#endif
}

void WebPage::didScalePage(double scale, const IntPoint& origin)
{
    double totalScale = scale * viewScaleFactor();
    bool willChangeScaleFactor = totalScale != totalScaleFactor();
    auto platformDidScalePageIfNeeded = makeScopeExit([willChangeScaleFactor, this, protectedThis = Ref { *this }] {
        if (willChangeScaleFactor)
            platformDidScalePage();
    });

#if ENABLE(UI_SIDE_COMPOSITING)
    if (willChangeScaleFactor) {
#if PLATFORM(IOS_FAMILY)
        if (!m_inDynamicSizeUpdate)
            m_internals->dynamicSizeUpdateHistory.clear();
#endif
        m_scaleWasSetByUIProcess = false;
    }
#endif

    RefPtr page = m_page;
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor()) {
        // Whenever the PDF plug-in handles the page scale factor, make sure to reset WebCore's page scale.
        // Otherwise, we can end up with an immutable but non-1 page scale applied by WebCore on top of whatever the plugin does.
        if (page->pageScaleFactor() != 1)
            page->setPageScaleFactor(1, origin);
        pluginView->setPageScaleFactor(totalScale, { origin });
        return;
    }
#endif

#if PLATFORM(MAC) && ENABLE(UI_SIDE_COMPOSITING)
    if (willChangeScaleFactor && page->delegatesScaling()) {
        if (RefPtr frameView = localMainFrameView()) {
            if (m_hasReceivedVisibleContentRectsAfterDidCommitLoad) {
                auto unobscuredContentSize = frameView->unobscuredContentSize();
                if (!unobscuredContentSize.isEmpty()) {
                    unobscuredContentSize.scale(totalScaleFactor() / totalScale);
                    frameView->setUnobscuredContentSize(unobscuredContentSize);
                }
            }
            frameView->setVisualViewportOverrideRect(std::nullopt);
            frameView->setLayoutViewportOverrideRect(std::nullopt, LocalFrameView::TriggerLayoutOrNot::No);
        }
    }
#endif

    page->setPageScaleFactor(totalScale, origin);

    // We can't early return before setPageScaleFactor because the origin might be different.
    if (!willChangeScaleFactor)
        return;

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews) {
        if (pluginView->pluginHandlesPageScaleFactor())
            pluginView->setPageScaleFactor(totalScale, { origin });
        else if (localMainFrame())
            pluginView->pageScaleFactorDidChange();
    }
#endif

#if ENABLE(PDF_HUD)
    updatePDFHUDLocationsAfterRemoteFrameGeometryChange();
#endif
#if PLATFORM(MAC)
    frameInspectorHighlightsNeedUpdate();
#endif
}

void WebPage::didScalePageInViewCoordinates(double scale, const IntPoint& origin)
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;
    auto adjustedOrigin = frameView->rootViewToContents(-origin);
    double scaleRatio = scale / pageScaleFactor();
    adjustedOrigin.scale(scaleRatio);

    didScalePage(scale, adjustedOrigin);
}

void WebPage::didScalePageRelativeToScrollPosition(double scale, const IntPoint& origin)
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;
    auto unscrolledOrigin = origin;
    IntRect unobscuredContentRect = frameView->unobscuredContentRectIncludingScrollbars();
    unscrolledOrigin.moveBy(-unobscuredContentRect.location());

    didScalePage(scale, -unscrolledOrigin);
}

#if !ENABLE(UI_SIDE_COMPOSITING)

void WebPage::platformDidScalePage()
{
}

#endif

void WebPage::scalePage(double scale, const IntPoint& origin)
{
    // WebPageProxy::didSetPageScaleFactor() terminates this process for an out-of-range scale factor.
    if (!isValidScaleFactor(scale)) [[unlikely]] {
        WEBPAGE_RELEASE_LOG_ERROR(ViewState, "scalePage: refusing to apply out-of-range scale factor %f", scale);
        return;
    }

    didScalePage(scale, origin);
    send(Messages::WebPageProxy::DidSetPageScaleFactor(scale));
}

double WebPage::totalScaleFactor() const
{
#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = mainFramePlugIn(); pluginView && pluginView->pluginHandlesPageScaleFactor())
        return pluginView->pageScaleFactor();
#endif
    return m_page->pageScaleFactor();
}

double WebPage::pageScaleFactor() const
{
    return totalScaleFactor() / viewScaleFactor();
}

double WebPage::viewScaleFactor() const
{
    return m_page->viewScaleFactor();
}

void WebPage::didScaleView(double scale)
{
    if (viewScaleFactor() == scale)
        return;

    float pageScale = pageScaleFactor();

    RefPtr page = m_page;
    IntPoint scrollPositionAtNewScale;
    if (RefPtr mainFrameView = protect(page->mainFrame())->virtualView()) {
        double scaleRatio = scale / viewScaleFactor();
        scrollPositionAtNewScale = mainFrameView->scrollPosition();
        scrollPositionAtNewScale.scale(scaleRatio);
    }

    page->setViewScaleFactor(scale);
    didScalePage(pageScale, scrollPositionAtNewScale);
}

void WebPage::scaleView(double scale)
{
    // See scalePage(): WebPageProxy::viewScaleFactorDidChange() enforces the same range.
    if (!isValidScaleFactor(scale)) [[unlikely]] {
        WEBPAGE_RELEASE_LOG_ERROR(ViewState, "scaleView: refusing to apply out-of-range scale factor %f", scale);
        return;
    }

    if (scale == viewScaleFactor())
        return;
    didScaleView(scale);
    send(Messages::WebPageProxy::ViewScaleFactorDidChange(scale));
}

void WebPage::setDeviceScaleFactor(float scaleFactor)
{
    RefPtr page = m_page;
    if (scaleFactor == page->deviceScaleFactor())
        return;

    page->setDeviceScaleFactor(scaleFactor);

    // Tell all our plug-in views that the device scale factor changed.
#if PLATFORM(MAC)
    for (Ref pluginView : m_pluginViews)
        pluginView->setDeviceScaleFactor(scaleFactor);

    updateHeaderAndFooterLayersForDeviceScaleChange(scaleFactor);
#endif

#if USE(SKIA)
    FontRenderOptions::singleton().setUseSubpixelPositioning(scaleFactor >= 2.);
#endif

    if (findController().isShowingOverlay()) {
        // We must have updated layout to get the selection rects right.
        layoutIfNeeded();
        findController().deviceScaleFactorDidChange();
    }
}

float WebPage::deviceScaleFactor() const
{
    return m_page->deviceScaleFactor();
}

void WebPage::accessibilitySettingsDidChange()
{
    protect(corePage())->accessibilitySettingsDidChange();
}

void WebPage::screenPropertiesDidChange(bool affectsStyle)
{
    protect(corePage())->screenPropertiesDidChange(affectsStyle);
}

void WebPage::setUseFixedLayout(bool fixed)
{
    // Do not overwrite current settings if initially setting it to false.
    if (m_useFixedLayout == fixed)
        return;
    m_useFixedLayout = fixed;

#if !PLATFORM(IOS_FAMILY)
    m_page->settings().setFixedElementsLayoutRelativeToFrame(fixed);
#endif

    RefPtr view = localMainFrameView();
    if (!view)
        return;

    view->setUseFixedLayout(fixed);
    if (!fixed)
        setFixedLayoutSize(IntSize());

    send(Messages::WebPageProxy::UseFixedLayoutDidChange(fixed));
}

bool WebPage::setFixedLayoutSize(const IntSize& size)
{
    RefPtr view = localMainFrameView();
    if (!view || view->fixedLayoutSize() == size)
        return false;

    LOG_WITH_STREAM(VisibleRects, stream << "WebPage " << m_identifier.toUInt64() << " setFixedLayoutSize " << size);
    view->setFixedLayoutSize(size);

    send(Messages::WebPageProxy::FixedLayoutSizeDidChange(size));
    return true;
}

IntSize WebPage::fixedLayoutSize() const
{
    RefPtr view = localMainFrameView();
    if (!view)
        return IntSize();
    return view->fixedLayoutSize();
}

void WebPage::setDefaultUnobscuredSize(const FloatSize& defaultUnobscuredSize)
{
    if (defaultUnobscuredSize == m_defaultUnobscuredSize)
        return;

    m_defaultUnobscuredSize = defaultUnobscuredSize;

    updateSizeForCSSDefaultViewportUnits();
}

void WebPage::updateSizeForCSSDefaultViewportUnits()
{
    RefPtr mainFrameView = this->localMainFrameView();
    if (!mainFrameView)
        return;

    auto defaultUnobscuredSize = m_defaultUnobscuredSize;
#if ENABLE(META_VIEWPORT)
    if (defaultUnobscuredSize.isEmpty())
        defaultUnobscuredSize = m_viewportConfiguration.viewLayoutSize();
    defaultUnobscuredSize.scale(1 / m_viewportConfiguration.initialScaleIgnoringContentSize());
#endif
    mainFrameView->setSizeForCSSDefaultViewportUnits(defaultUnobscuredSize);
}

void WebPage::setMinimumUnobscuredSize(const FloatSize& minimumUnobscuredSize)
{
    if (minimumUnobscuredSize == m_minimumUnobscuredSize)
        return;

    m_minimumUnobscuredSize = minimumUnobscuredSize;

    updateSizeForCSSSmallViewportUnits();
}

void WebPage::updateSizeForCSSSmallViewportUnits()
{
    RefPtr mainFrameView = this->localMainFrameView();
    if (!mainFrameView)
        return;

    auto minimumUnobscuredSize = m_minimumUnobscuredSize;
#if ENABLE(META_VIEWPORT)
    if (minimumUnobscuredSize.isEmpty())
        minimumUnobscuredSize = m_viewportConfiguration.viewLayoutSize();
    minimumUnobscuredSize.scale(1 / m_viewportConfiguration.initialScaleIgnoringContentSize());
#endif
    mainFrameView->setSizeForCSSSmallViewportUnits(minimumUnobscuredSize);
}

void WebPage::setMaximumUnobscuredSize(const FloatSize& maximumUnobscuredSize)
{
    if (maximumUnobscuredSize == m_maximumUnobscuredSize)
        return;

    m_maximumUnobscuredSize = maximumUnobscuredSize;

    updateSizeForCSSLargeViewportUnits();
}

void WebPage::updateSizeForCSSLargeViewportUnits()
{
    RefPtr mainFrameView = this->localMainFrameView();
    if (!mainFrameView)
        return;

    auto maximumUnobscuredSize = m_maximumUnobscuredSize;
#if ENABLE(META_VIEWPORT)
    if (maximumUnobscuredSize.isEmpty())
        maximumUnobscuredSize = m_viewportConfiguration.viewLayoutSize();
    maximumUnobscuredSize.scale(1 / m_viewportConfiguration.initialScaleIgnoringContentSize());
#endif
    mainFrameView->setSizeForCSSLargeViewportUnits(maximumUnobscuredSize);
}

void WebPage::disabledAdaptationsDidChange(const OptionSet<DisabledAdaptations>& disabledAdaptations)
{
#if PLATFORM(IOS_FAMILY)
    if (m_viewportConfiguration.setDisabledAdaptations(disabledAdaptations))
        viewportConfigurationChanged();
#else
    UNUSED_PARAM(disabledAdaptations);
#endif
}

void WebPage::viewportPropertiesDidChange(const ViewportArguments& viewportArguments)
{
#if PLATFORM(IOS_FAMILY)
    if (m_viewportConfiguration.setViewportArguments(viewportArguments))
        viewportConfigurationChanged();
#elif PLATFORM(GTK) || PLATFORM(WPE)
    // Adjust view dimensions when using fixed layout.
    RefPtr localMainFrame = this->localMainFrame();
    RefPtr view = localMainFrame ? localMainFrame->view() : nullptr;
    if (view && view->useFixedLayout() && !m_viewSize.isEmpty()) {
        Settings& settings = m_page->settings();
        int deviceWidth = (settings.deviceWidth() > 0) ? settings.deviceWidth() : m_viewSize.width();
        int deviceHeight = (settings.deviceHeight() > 0) ? settings.deviceHeight() : m_viewSize.height();
        int minimumLayoutFallbackWidth = std::max<int>(settings.layoutFallbackWidth(), m_viewSize.width());
        ViewportAttributes attr = computeViewportAttributes(viewportArguments, minimumLayoutFallbackWidth, deviceWidth, deviceHeight, 1, m_viewSize);
        setFixedLayoutSize(roundedIntSize(attr.layoutSize));
        scaleView(deviceWidth / attr.layoutSize.width());
    }
#else
    UNUSED_PARAM(viewportArguments);
#endif
}

#if !PLATFORM(IOS_FAMILY)

FloatSize WebPage::screenSizeForFingerprintingProtections(const LocalFrame& frame, FloatSize defaultSize) const
{
    RefPtr view = frame.view();
    if (!view)
        return defaultSize;

    // The view size including scrollbars, not the zoomed unobscuredContentRectIncludingScrollbars(), since
    // letting the zoom through would leak the value we're hiding here.
    return FloatSize { view->frameRectShrunkByInset().size() };
}

#endif // !PLATFORM(IOS_FAMILY)

void WebPage::listenForLayoutMilestones(OptionSet<WebCore::LayoutMilestone> milestones)
{
    if (auto* page = m_page.get())
        page->addLayoutMilestones(milestones);
}

void WebPage::setSuppressScrollbarAnimations(bool suppressAnimations)
{
    protect(corePage())->setShouldSuppressScrollbarAnimations(suppressAnimations);
}

void WebPage::setScrollbarStyleOverride(std::optional<ScrollbarStyle> styleOverride)
{
    RefPtr corePage = this->corePage();
    if (corePage->scrollbarStyleOverride() == styleOverride)
        return;

    corePage->setScrollbarStyleOverride(styleOverride);
#if PLATFORM(MAC)
    updateScrollerPairsForScrollbarStyleOverride();
#endif
}

void WebPage::setEnableVerticalRubberBanding(bool enableVerticalRubberBanding)
{
    protect(corePage())->setVerticalScrollElasticity(enableVerticalRubberBanding ? ScrollElasticity::Allowed : ScrollElasticity::None);
}

void WebPage::setEnableHorizontalRubberBanding(bool enableHorizontalRubberBanding)
{
    protect(corePage())->setHorizontalScrollElasticity(enableHorizontalRubberBanding ? ScrollElasticity::Allowed : ScrollElasticity::None);
}

void WebPage::setBackgroundExtendsBeyondPage(bool backgroundExtendsBeyondPage)
{
    RefPtr settings = m_page->settings();
    if (settings->backgroundShouldExtendBeyondPage() != backgroundExtendsBeyondPage)
        settings->setBackgroundShouldExtendBeyondPage(backgroundExtendsBeyondPage);
}

void WebPage::setPaginationMode(Pagination::Mode mode)
{
    RefPtr page = m_page;
    Pagination pagination = page->pagination();
    pagination.mode = static_cast<Pagination::Mode>(mode);
    page->setPagination(pagination);
}

void WebPage::setPaginationBehavesLikeColumns(bool behavesLikeColumns)
{
    RefPtr page = m_page;
    Pagination pagination = page->pagination();
    pagination.behavesLikeColumns = behavesLikeColumns;
    page->setPagination(pagination);
}

void WebPage::setPageLength(double pageLength)
{
    RefPtr page = m_page;
    Pagination pagination = page->pagination();
    pagination.pageLength = pageLength;
    page->setPagination(pagination);
}

void WebPage::setGapBetweenPages(double gap)
{
    RefPtr page = m_page;
    Pagination pagination = page->pagination();
    pagination.gap = gap;
    page->setPagination(pagination);
}

void WebPage::postInjectedBundleMessage(const String& messageName, const UserData& userData)
{
    auto& webProcess = WebProcess::singleton();
    RefPtr injectedBundle = webProcess.injectedBundle();
    if (!injectedBundle)
        return;

    injectedBundle->didReceiveMessageToPage(Ref { *this }, messageName, webProcess.transformHandlesToObjects(protect(userData.object()).get()));
}

void WebPage::setUnderPageBackgroundColorOverride(WebCore::Color&& underPageBackgroundColorOverride)
{
    protect(corePage())->setUnderPageBackgroundColorOverride(WTF::move(underPageBackgroundColorOverride));
}

void WebPage::setShouldSuppressHDR(bool shouldSuppressHDR)
{
    protect(corePage())->setShouldSuppressHDR(shouldSuppressHDR);
}

#if !PLATFORM(IOS_FAMILY)

void WebPage::setHeaderPageBanner(PageBanner* pageBanner)
{
    if (RefPtr headerBanner = m_headerBanner)
        headerBanner->detachFromPage();

    m_headerBanner = pageBanner;

    if (RefPtr headerBanner = m_headerBanner)
        headerBanner->addToPage(PageBanner::Header, this);
}

PageBanner* WebPage::headerPageBanner()
{
    return m_headerBanner.get();
}

void WebPage::setFooterPageBanner(PageBanner* pageBanner)
{
    if (RefPtr footerBanner = m_footerBanner)
        footerBanner->detachFromPage();

    m_footerBanner = pageBanner;

    if (RefPtr footerBanner = m_footerBanner)
        footerBanner->addToPage(PageBanner::Footer, this);
}

PageBanner* WebPage::footerPageBanner()
{
    return m_footerBanner.get();
}

void WebPage::hidePageBanners()
{
    if (RefPtr headerBanner = m_headerBanner)
        headerBanner->hide();
    if (RefPtr footerBanner = m_footerBanner)
        footerBanner->hide();
}

void WebPage::showPageBanners()
{
    if (RefPtr headerBanner = m_headerBanner)
        headerBanner->showIfHidden();
    if (RefPtr footerBanner = m_footerBanner)
        footerBanner->showIfHidden();
}

#endif // !PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)
void WebPage::setHeaderBannerHeight(int height)
{
    protect(corePage())->setHeaderHeight(height);
}

void WebPage::setFooterBannerHeight(int height)
{
    protect(corePage())->setFooterHeight(height);
}
#endif

RefPtr<ShareableBitmap> WebPage::shareableBitmapSnapshotForNode(Node& node)
{
    // Ensure that the image contains at most 600K pixels, so that it is not too big.
    if (RefPtr snapshot = snapshotNode(node, SnapshotOption::Shareable, 600 * 1024))
        return snapshot->bitmap();
    return nullptr;
}

RefPtr<ShareableBitmap> WebPage::shareableBitmapForNodeIncludingOffscreen(Node& node)
{
    RefPtr bitmap = shareableBitmapSnapshotForNode(node);

    // Snapshotting requires a renderer, so an off-screen node yields no bitmap.
    // Fall back to decoded image data for image elements, and paint canvas elements into an image buffer.
    if (!bitmap) {
        RefPtr imageElement = dynamicDowncast<HTMLImageElement>(node);
        if (!imageElement) {
            if (RefPtr pictureElement = dynamicDowncast<HTMLPictureElement>(node))
                imageElement = childrenOfType<HTMLImageElement>(*pictureElement).first();
        }

        if (imageElement) {
            if (auto drawableImage = imageElement->drawableImageForSourceImage(DefaultSizing { })) {
                if (RefPtr nativeImage = protect(drawableImage->image)->currentNativeImage(drawableImage->descriptor))
                    bitmap = ShareableBitmap::createFromImageDraw(*nativeImage, ColorSpace::SRGB());
            }
        } else if (RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(node)) {
            if (RefPtr imageBuffer = canvasElement->makeRenderingResultsAvailable()) {
                if (RefPtr nativeImage = imageBuffer->copyNativeImage())
                    bitmap = ShareableBitmap::createFromImageDraw(*nativeImage, ColorSpace::SRGB());
            }
        }
    }

    return bitmap;
}

void WebPage::takeRemoteSnapshot(std::optional<FrameIdentifier> rootFrameID, IntRect snapshotRect, IntSize bitmapSize, SnapshotOptions snapshotOptions, RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS)
    ASSERT(m_page->settings().remoteSnapshottingEnabled());
    completionHandler = failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler));

    RefPtr rootFrame = rootFrameID ? WebProcess::singleton().webFrame(*rootFrameID) : m_mainFrame.ptr();
    RefPtr coreFrame = rootFrame && rootFrame->page() == this ? rootFrame->coreLocalFrame() : nullptr;
    if (!coreFrame) {
        completionHandler(false);
        return;
    }

    RefPtr frameView = coreFrame->view();
    if (!frameView) {
        completionHandler(false);
        return;
    }

    auto originalLayoutViewportOverrideRect = frameView->layoutViewportOverrideRect();

    auto originalPaintBehavior = frameView->paintBehavior();
    auto paintBehavior = originalPaintBehavior;

    preSnapshotSetup(snapshotRect, bitmapSize, snapshotOptions, paintBehavior, *frameView);

    if (bitmapSize.isEmpty()) {
        postSnapshotTakedown(originalPaintBehavior, paintBehavior, originalLayoutViewportOverrideRect, *frameView);
        completionHandler(false);
        return;
    }

    // Painted at the size of the bitmap.
    recordRemoteSnapshot(snapshotIdentifier, coreFrame->frameID(), RemoteSnapshotRole::Root, RenderingMode::DisplayList, IntRect { { }, bitmapSize }, { 1, 1 }, bitmapSize, MainRunLoopSuccessCallbackAggregator::create(WTF::move(completionHandler)), [&](GraphicsContext& context) {
        m_remoteSnapshotState->selectionInSnapshot = snapshotOptions.contains(SnapshotOption::ExcludeSelectionHighlighting) ? SelectionInSnapshot::Exclude : SelectionInSnapshot::Include;
        paintSnapshotAtSize(snapshotRect, bitmapSize, snapshotOptions, *coreFrame, *frameView, context);
    });
    postSnapshotTakedown(originalPaintBehavior, paintBehavior, originalLayoutViewportOverrideRect, *frameView);

#else
    UNUSED_PARAM(rootFrameID);
    UNUSED_PARAM(snapshotRect);
    UNUSED_PARAM(bitmapSize);
    UNUSED_PARAM(snapshotOptions);
    UNUSED_PARAM(snapshotIdentifier);
    UNUSED_PARAM(completionHandler);
#endif
}

void WebPage::preSnapshotSetup(IntRect& snapshotRect, IntSize& bitmapSize, SnapshotOptions& snapshotOptions, OptionSet<PaintBehavior>& paintBehavior, LocalFrameView& frameView)
{
    snapshotOptions.add(SnapshotOption::Shareable);

    auto originalPaintBehavior = frameView.paintBehavior();

    if (snapshotOptions.contains(SnapshotOption::VisibleContentRect))
        snapshotRect = frameView.visibleContentRect();
    else if (snapshotOptions.contains(SnapshotOption::FullContentRect)) {
        snapshotRect = IntRect({ 0, 0 }, frameView.contentsSize());
        frameView.setLayoutViewportOverrideRect(LayoutRect(snapshotRect));
        paintBehavior.add(PaintBehavior::AnnotateLinks);
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (snapshotOptions.contains(SnapshotOption::AllowHDR) && protect(corePage())->drawsHDRContent())
        paintBehavior.add(PaintBehavior::DrawsHDRContent);
#endif

    if (originalPaintBehavior != paintBehavior)
        frameView.setPaintBehavior(paintBehavior);

    if (bitmapSize.isEmpty()) {
        bitmapSize = snapshotRect.size();
        if (!snapshotOptions.contains(SnapshotOption::ExcludeDeviceScaleFactor))
            bitmapSize.scale(corePage()->deviceScaleFactor());
    }
}

void WebPage::postSnapshotTakedown(OptionSet<PaintBehavior> originalPaintBehavior, OptionSet<PaintBehavior> paintBehavior, std::optional<LayoutRect> originalLayoutViewportOverrideRect, LocalFrameView& frameView)
{
    if (originalPaintBehavior != paintBehavior) {
        frameView.setLayoutViewportOverrideRect(originalLayoutViewportOverrideRect);
        frameView.setPaintBehavior(originalPaintBehavior);
    }
}

void WebPage::takeSnapshot(std::optional<FrameIdentifier> rootFrameID, IntRect snapshotRect, IntSize bitmapSize, SnapshotOptions snapshotOptions, CompletionHandler<void(std::optional<ImageBufferBackendHandle>&&, Headroom)>&& completionHandler)
{
    std::optional<ImageBufferBackendHandle> handle;
    RefPtr rootFrame = rootFrameID ? WebProcess::singleton().webFrame(*rootFrameID) : m_mainFrame.ptr();
    RefPtr coreFrame = rootFrame && rootFrame->page() == this ? rootFrame->coreLocalFrame() : nullptr;
    if (!coreFrame) {
        completionHandler(WTF::move(handle), Headroom::None);
        return;
    }

    RefPtr frameView = coreFrame->view();
    if (!frameView) {
        completionHandler(WTF::move(handle), Headroom::None);
        return;
    }

    auto originalLayoutViewportOverrideRect = frameView->layoutViewportOverrideRect();

    auto originalPaintBehavior = frameView->paintBehavior();
    auto paintBehavior = originalPaintBehavior;

    preSnapshotSetup(snapshotRect, bitmapSize, snapshotOptions, paintBehavior, *frameView);

    Headroom headroom = Headroom::None;
    if (auto image = snapshotAtSize(snapshotRect, bitmapSize, snapshotOptions, *coreFrame, *frameView)) {
        handle = image->createImageBufferBackendHandle(SharedMemory::Protection::ReadOnly);
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (image->context())
            headroom = Headroom(image->context()->maxPaintedEDRHeadroom());
#endif
    }

    postSnapshotTakedown(originalPaintBehavior, paintBehavior, originalLayoutViewportOverrideRect, *frameView);
    completionHandler(WTF::move(handle), headroom);
}

RefPtr<WebImage> WebPage::scaledSnapshotWithOptions(const IntRect& rect, double additionalScaleFactor, SnapshotOptions options)
{
    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    if (!coreFrame)
        return nullptr;

    RefPtr frameView = coreFrame->view();
    if (!frameView)
        return nullptr;

    IntRect snapshotRect = rect;
    IntSize bitmapSize = snapshotRect.size();
    if (options.contains(SnapshotOption::Printing)) {
        ASSERT(additionalScaleFactor == 1);
        bitmapSize.setHeight(PrintContext::numberOfPages(*coreFrame, bitmapSize) * (bitmapSize.height() + 1) - 1);
    } else {
        double scaleFactor = additionalScaleFactor;
        if (!options.contains(SnapshotOption::ExcludeDeviceScaleFactor))
            scaleFactor *= corePage()->deviceScaleFactor();
        bitmapSize.scale(scaleFactor);
    }

    return snapshotAtSize(rect, bitmapSize, options, *coreFrame, *frameView);
}

void WebPage::paintSnapshotAtSize(const IntRect& rect, const IntSize& bitmapSize, SnapshotOptions options, LocalFrame& frame, LocalFrameView& frameView, GraphicsContext& graphicsContext)
{
    TraceScope snapshotScope(PaintSnapshotStart, PaintSnapshotEnd, options.toRaw());

    IntRect snapshotRect = rect;
    float horizontalScaleFactor = static_cast<float>(bitmapSize.width()) / rect.width();
    float verticalScaleFactor = static_cast<float>(bitmapSize.height()) / rect.height();
    float scaleFactor = std::max(horizontalScaleFactor, verticalScaleFactor);

    if (options.contains(SnapshotOption::Printing)) {
        PrintContext::spoolAllPagesWithBoundaries(frame, graphicsContext, snapshotRect.size());
        return;
    }

    Color backgroundColor;
    Color savedBackgroundColor;
    if (options.contains(SnapshotOption::TransparentBackground)) {
        backgroundColor = Color::transparentBlack;
        savedBackgroundColor = frameView.baseBackgroundColor();
        frameView.setBaseBackgroundColor(backgroundColor);
    } else {
        Color documentBackgroundColor = frameView.documentBackgroundColor();
        backgroundColor = (frame.settings().backgroundShouldExtendBeyondPage() && documentBackgroundColor.isValid()) ? documentBackgroundColor : frameView.baseBackgroundColor();
    }
    graphicsContext.fillRect(IntRect(IntPoint(), bitmapSize), backgroundColor);

    if (!options.contains(SnapshotOption::ExcludeDeviceScaleFactor)) {
        double deviceScaleFactor = frame.page()->deviceScaleFactor();
        graphicsContext.applyDeviceScaleFactor(deviceScaleFactor);
        scaleFactor /= deviceScaleFactor;
    }

    graphicsContext.scale(scaleFactor);
    graphicsContext.translate(-snapshotRect.location());

    LocalFrameView::SelectionInSnapshot shouldPaintSelection = LocalFrameView::IncludeSelection;
    if (options.contains(SnapshotOption::ExcludeSelectionHighlighting))
        shouldPaintSelection = LocalFrameView::ExcludeSelection;

    LocalFrameView::CoordinateSpaceForSnapshot coordinateSpace = LocalFrameView::DocumentCoordinates;
    if (options.contains(SnapshotOption::InViewCoordinates))
        coordinateSpace = LocalFrameView::ViewCoordinates;

    frameView.paintContentsForSnapshot(graphicsContext, snapshotRect, nullptr, shouldPaintSelection, coordinateSpace);

    if (options.contains(SnapshotOption::PaintSelectionRectangle)) {
        FloatRect selectionRectangle = protect(frame.selection())->selectionBounds();
        graphicsContext.setStrokeColor(Color::red);
        graphicsContext.strokeRect(selectionRectangle, 1);
    }

    if (options.contains(SnapshotOption::TransparentBackground))
        frameView.setBaseBackgroundColor(savedBackgroundColor);
}

static ColorSpace snapshotColorSpace(SnapshotOptions options, WebPage& page)
{
#if USE(CG)
    if (options.contains(SnapshotOption::UseScreenColorSpace)) {
        auto screenColorSpace = WebCore::screenColorSpace(protect(protect(protect(page.corePage())->mainFrame())->virtualView()).get());
#if HAVE(SUPPORT_HDR_DISPLAY)
        if (options.contains(SnapshotOption::AllowHDR) && protect(page.corePage())->drawsHDRContent()) {
            if (auto extendedScreenColorSpace = screenColorSpace.asExtended())
                return *extendedScreenColorSpace;
        }
#endif
        return screenColorSpace;
    }
#endif

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (options.contains(SnapshotOption::AllowHDR) && protect(page.corePage())->drawsHDRContent())
        return ColorSpace::ExtendedSRGB();
#endif

    return ColorSpace::SRGB();
}

RefPtr<WebImage> WebPage::snapshotAtSize(const IntRect& rect, const IntSize& bitmapSize, SnapshotOptions options, LocalFrame& frame, LocalFrameView& frameView)
{
#if ENABLE(PDF_PLUGIN)
    ImageOptions imageOptions = m_pluginViews.computeSize() ? ImageOption::Local : ImageOption::Shareable;
#else
    ImageOptions imageOptions = ImageOption::Shareable;
#endif

    if (options.contains(SnapshotOption::Accelerated))
        imageOptions.add(ImageOption::Accelerated);
    if (options.contains(SnapshotOption::AllowHDR))
        imageOptions.add(ImageOption::AllowHDR);

    auto snapshot = WebImage::create(bitmapSize, imageOptions, snapshotColorSpace(options, *this), &m_page->chrome().client());
    if (!snapshot->context())
        return nullptr;

    auto& graphicsContext = *snapshot->context();
#if HAVE(SUPPORT_HDR_DISPLAY)
    graphicsContext.setMaxEDRHeadroom(maxEDRHeadroomForDisplay(m_page->displayID()));
#endif
    paintSnapshotAtSize(rect, bitmapSize, options, frame, frameView, graphicsContext);

    return snapshot;
}

RefPtr<WebImage> WebPage::snapshotNode(WebCore::Node& node, SnapshotOptions options, unsigned maximumPixelCount)
{
    RefPtr frameView = protect(node.document())->view();
    if (!frameView)
        return nullptr;

    if (!node.renderer())
        return nullptr;

    LayoutRect topLevelRect;
    IntRect snapshotRect = snappedIntRect(protect(node.renderer())->subtreePaintRootRect(topLevelRect, WebCore::RenderObject::RespectTransforms::Yes));
    if (snapshotRect.isEmpty())
        return nullptr;

    double scaleFactor = 1;
    IntSize snapshotSize = snapshotRect.size();
    unsigned maximumHeight = maximumPixelCount / snapshotSize.width();
    if (maximumHeight < static_cast<unsigned>(snapshotSize.height())) {
        scaleFactor = static_cast<double>(maximumHeight) / snapshotSize.height();
        snapshotSize = IntSize(snapshotSize.width() * scaleFactor, maximumHeight);
    }

    auto snapshot = WebImage::create(snapshotSize, snapshotOptionsToImageOptions(options), snapshotColorSpace(options, *this), &m_page->chrome().client());
    if (!snapshot->context())
        return nullptr;

    auto& graphicsContext = *snapshot->context();

    if (!options.contains(SnapshotOption::ExcludeDeviceScaleFactor)) {
        double deviceScaleFactor = corePage()->deviceScaleFactor();
        graphicsContext.applyDeviceScaleFactor(deviceScaleFactor);
        scaleFactor /= deviceScaleFactor;
    }

    graphicsContext.scale(scaleFactor);
    graphicsContext.translate(-snapshotRect.location());

    Color savedBackgroundColor = frameView->baseBackgroundColor();
    frameView->setBaseBackgroundColor(Color::transparentBlack);

    frameView->paintContentsForSnapshot(graphicsContext, snapshotRect, &node, LocalFrameView::ExcludeSelection, LocalFrameView::DocumentCoordinates);

    frameView->setBaseBackgroundColor(savedBackgroundColor);

    return snapshot;
}

void WebPage::pageDidScroll()
{
#if PLATFORM(IOS_FAMILY)
    if (!m_inDynamicSizeUpdate)
        m_internals->dynamicSizeUpdateHistory.clear();
#endif
    m_pageScrolledHysteresis.impulse();

    if (RefPtr view = protect(protect(corePage())->mainFrame())->virtualView())
        send(Messages::WebPageProxy::PageDidScroll(view->scrollOffset()));
}

void WebPage::pageStoppedScrolling()
{
    // Maintain the current history item's scroll position up-to-date.
    if (RefPtr frame = m_mainFrame->coreLocalFrame())
        frame->loader().history().saveScrollPositionAndViewStateToItem(protect(frame->loader().history().currentItem()).get());
}

void WebPage::setHasActiveAnimatedScrolls(bool hasActiveAnimatedScrolls)
{
    send(Messages::WebPageProxy::SetHasActiveAnimatedScrolls(hasActiveAnimatedScrolls));
}

#if ENABLE(CONTEXT_MENUS)
WebContextMenu& WebPage::contextMenu() LIFETIME_BOUND
{
    if (!m_contextMenu)
        m_contextMenu = WebContextMenu::create(*this);
    return *m_contextMenu;
}

RefPtr<WebContextMenu> WebPage::contextMenuAtPointInWindow(FrameIdentifier frameID, const DoublePoint& point)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return nullptr;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return nullptr;

    protect(corePage()->contextMenuController())->clearContextMenu();

    // Simulate a mouse click to generate the correct menu.
    PlatformMouseEvent mousePressEvent(point, point, MouseButton::Right, PlatformEvent::Type::MousePressed, 1, { }, MonotonicTime::now(), WebCore::ForceAtClick, WebCore::SyntheticClickType::NoTap, MouseEventInputSource::Default);
    auto pressResult = coreFrame->eventHandler().handleMousePressEvent(mousePressEvent);
    bool handled = !pressResult.wasHandledByPageOverlay() && coreFrame->eventHandler().sendContextMenuEvent(mousePressEvent);
    RefPtr menu = handled ? &contextMenu() : nullptr;
    PlatformMouseEvent mouseReleaseEvent(point, point, MouseButton::Right, PlatformEvent::Type::MouseReleased, 1, { }, MonotonicTime::now(), WebCore::ForceAtClick, WebCore::SyntheticClickType::NoTap, MouseEventInputSource::Default);
    coreFrame->eventHandler().handleMouseReleaseEvent(mouseReleaseEvent);

    return menu;
}
#endif

// Events

static const WebEvent* g_currentEvent = 0;

// FIXME: WebPage::currentEvent is used by the plug-in code to avoid having to convert from DOM events back to
// WebEvents. When we get the event handling sorted out, this should go away and the Widgets should get the correct
// platform events passed to the event handler code.
const WebEvent* WebPage::currentEvent()
{
    return g_currentEvent;
}

void WebPage::freezeLayerTree(LayerTreeFreezeReason reason)
{
    auto oldReasons = m_layerTreeFreezeReasons.toRaw();
    UNUSED_PARAM(oldReasons);
    m_layerTreeFreezeReasons.add(reason);
    WEBPAGE_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebPageFreezeLayerTree, static_cast<unsigned>(reason), m_layerTreeFreezeReasons.toRaw(), oldReasons);
    updateDrawingAreaLayerTreeFreezeState();
}

void WebPage::unfreezeLayerTree(LayerTreeFreezeReason reason)
{
    auto oldReasons = m_layerTreeFreezeReasons.toRaw();
    UNUSED_PARAM(oldReasons);
    m_layerTreeFreezeReasons.remove(reason);
    WEBPAGE_RELEASE_LOG_FORWARDABLE(ProcessSuspension, WebPageUnfreezeLayerTree, static_cast<unsigned>(reason), m_layerTreeFreezeReasons.toRaw(), oldReasons);
    updateDrawingAreaLayerTreeFreezeState();
}

void WebPage::updateDrawingAreaLayerTreeFreezeState()
{
    RefPtr drawingArea = m_drawingArea;
    if (!drawingArea)
        return;

#if ENABLE(VIDEO_PRESENTATION_MODE)
    // When the browser is in the background, we should not freeze the layer tree
    // if the page has a video playing in picture-in-picture.
    if (m_videoPresentationManager && m_videoPresentationManager->hasVideoPlayingInPictureInPicture() && m_layerTreeFreezeReasons.hasExactlyOneBitSet() && m_layerTreeFreezeReasons.contains(LayerTreeFreezeReason::BackgroundApplication)) {
        drawingArea->setLayerTreeStateIsFrozen(false);
        return;
    }
#endif

    drawingArea->setLayerTreeStateIsFrozen(!!m_layerTreeFreezeReasons);
}

void WebPage::updateFrameScrollingMode(FrameIdentifier frameID, ScrollbarMode scrollingMode)
{
    if (!m_page)
        return;

    ASSERT(m_page->settings().siteIsolationEnabled());
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return;

    RefPtr frame = webFrame->coreLocalFrame();
    if (!frame)
        return;

    frame->setScrollingMode(scrollingMode);
}

void WebPage::tryMarkLayersVolatile(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr drawingArea = m_drawingArea;
    if (!drawingArea) {
        completionHandler(false);
        return;
    }

    drawingArea->tryMarkLayersVolatile(WTF::move(completionHandler));
}

void WebPage::callVolatilityCompletionHandlers(bool succeeded)
{
    auto completionHandlers = std::exchange(m_markLayersAsVolatileCompletionHandlers, { });
    for (auto& completionHandler : borrow(completionHandlers))
        completionHandler(succeeded);
}

void WebPage::layerVolatilityTimerFired()
{
    m_layerVolatilityTimerInterval *= 2;
    markLayersVolatileOrRetry(m_layerVolatilityTimerInterval > maximumLayerVolatilityTimerInterval ? MarkLayersVolatileDontRetryReason::TimedOut : MarkLayersVolatileDontRetryReason::None);
}

void WebPage::markLayersVolatile(CompletionHandler<void(bool)>&& completionHandler)
{
    WEBPAGE_RELEASE_LOG_FORWARDABLE(Layers, WebPageMarkLayersVolatile);

    if (m_layerVolatilityTimer.isActive())
        m_layerVolatilityTimer.stop();

    if (completionHandler)
        m_markLayersAsVolatileCompletionHandlers.append(WTF::move(completionHandler));

    m_layerVolatilityTimerInterval = initialLayerVolatilityTimerInterval;
    markLayersVolatileOrRetry(m_isSuspendedUnderLock ? MarkLayersVolatileDontRetryReason::SuspendedUnderLock : MarkLayersVolatileDontRetryReason::None);
}

void WebPage::markLayersVolatileOrRetry(MarkLayersVolatileDontRetryReason dontRetryReason)
{
    tryMarkLayersVolatile([dontRetryReason, protectedThis = Ref { *this }](bool didSucceed) {
        protectedThis->tryMarkLayersVolatileCompletionHandler(dontRetryReason, didSucceed);
    });
}

void WebPage::tryMarkLayersVolatileCompletionHandler(MarkLayersVolatileDontRetryReason dontRetryReason, bool didSucceed)
{
    if (m_isClosed)
        return;

    if (didSucceed || dontRetryReason != MarkLayersVolatileDontRetryReason::None) {
        m_layerVolatilityTimer.stop();
        if (didSucceed)
            WEBPAGE_RELEASE_LOG(Layers, "markLayersVolatile: Succeeded in marking layers as volatile");
        else {
            switch (dontRetryReason) {
            case MarkLayersVolatileDontRetryReason::None:
                break;
            case MarkLayersVolatileDontRetryReason::SuspendedUnderLock:
                WEBPAGE_RELEASE_LOG(Layers, "markLayersVolatile: Did what we could to mark IOSurfaces as purgeable after locking the screen");
                break;
            case MarkLayersVolatileDontRetryReason::TimedOut:
                WEBPAGE_RELEASE_LOG(Layers, "markLayersVolatile: Failed to mark layers as volatile within %gms", maximumLayerVolatilityTimerInterval.milliseconds());
                break;
            }
        }
        callVolatilityCompletionHandlers(didSucceed);
        return;
    }

    if (m_markLayersAsVolatileCompletionHandlers.isEmpty()) {
        WEBPAGE_RELEASE_LOG(Layers, "markLayersVolatile: Failed to mark all layers as volatile, but will not retry because the operation was cancelled");
        return;
    }

    WEBPAGE_RELEASE_LOG_FORWARDABLE(Layers, WebPageFailedToMarkAllLayersVolatile, m_layerVolatilityTimerInterval.milliseconds());
    m_layerVolatilityTimer.startOneShot(m_layerVolatilityTimerInterval);
}

void WebPage::cancelMarkLayersVolatile()
{
    WEBPAGE_RELEASE_LOG(Layers, "cancelMarkLayersVolatile:");
    m_layerVolatilityTimer.stop();
    callVolatilityCompletionHandlers(false);
}

class CurrentEvent {
public:
    explicit CurrentEvent(const WebEvent& event)
        : m_previousCurrentEvent(g_currentEvent)
    {
        g_currentEvent = &event;
    }

    ~CurrentEvent()
    {
        g_currentEvent = m_previousCurrentEvent.get();
    }

private:
    // Owning: the previous event is alive in an outer scope, and holding a reference is cheaper than
    // a weak pointer here. g_currentEvent itself stays raw so that dispatching an event, which
    // happens for every mouse move, does not touch a refcount.
    const RefPtr<const WebEvent> m_previousCurrentEvent;
};

#if ENABLE(CONTEXT_MENUS)

void WebPage::didDismissContextMenu()
{
    protect(corePage()->contextMenuController())->didDismissContextMenu();
}

void WebPage::showContextMenuFromFrame(const FrameInfoData& frameInfo, const ContextMenuContextData& contextMenuContextData, const UserData& userData)
{
    flushPendingEditorStateUpdate();
    send(Messages::WebPageProxy::ShowContextMenuFromFrame(frameInfo, contextMenuContextData, userData));
    m_hasEverDisplayedContextMenu = true;
    scheduleFullEditorStateUpdate();
}

#endif // ENABLE(CONTEXT_MENUS)

#if ENABLE(CONTEXT_MENU_EVENT)
void WebPage::contextMenuForKeyEvent()
{
#if ENABLE(CONTEXT_MENUS)
    protect(corePage()->contextMenuController())->clearContextMenu();
#endif

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    bool handled = frame->eventHandler().sendContextMenuEventForKey();
#if ENABLE(CONTEXT_MENUS)
    if (handled)
        protect(contextMenu())->show();
#else
    UNUSED_PARAM(handled);
#endif
}
#endif

#if ENABLE(CONTEXT_MENUS) && HAVE(APPKIT_GESTURES_SUPPORT)
void WebPage::requestContextMenuForDrag(std::optional<FrameIdentifier> frameID, IntPoint locationInRootView, IntPoint locationInScreen, ContextMenuForDragRequestIdentifier requestID, CompletionHandler<void()>&& completionHandler)
{
    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame();
    RefPtr localFrame = frame && frame->page() == this ? frame->coreLocalFrame() : nullptr;
    RefPtr localRoot = localFrame ? WebFrame::fromCoreFrame(localFrame->rootFrame()) : nullptr;
    RefPtr localRootView = localFrame ? localFrame->rootFrame().view() : nullptr;
    if (!localRoot || !localRootView)
        return completionHandler();

    // No mouse press is sent, since it would reset the drag in progress.
    protect(corePage()->contextMenuController())->clearContextMenu();

    // WebContextMenu::show() stamps this into the menu.
    SetForScope requestIDForScope { m_contextMenuForDragRequestID, requestID };

    auto location = roundedIntPoint(localRootView->convertFromRootViewAcrossIsolatedFrames(FloatPoint { locationInRootView }));
    PlatformMouseEvent contextMenuEvent(location, locationInScreen, MouseButton::Right, PlatformEvent::Type::MousePressed, 1, { }, MonotonicTime::now(), WebCore::ForceAtClick, WebCore::SyntheticClickType::NoTap, MouseEventInputSource::Touch);
    // Dispatched through the local root, as mouse events are, since the page can detach a subframe while it handles the event.
    localRoot->handleContextMenuEvent(contextMenuEvent);
    completionHandler();
}
#endif

void WebPage::mouseEvent(FrameIdentifier frameID, Ref<WebMouseEvent>&& mouseEventRefMoveIn, std::optional<Vector<SandboxExtension::Handle>>&& sandboxExtensions, CompletionHandler<void(bool, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    const Ref mouseEvent = WTF::move(mouseEventRefMoveIn);
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    m_internals->userActivity.impulse();

    bool shouldHandleEvent = true;
#if ENABLE(DRAG_SUPPORT)
    if (m_isStartingDrag)
        shouldHandleEvent = false;
#endif

    if (!shouldHandleEvent) {
        completionHandler(false, std::nullopt);
        return;
    }

    Vector<Ref<SandboxExtension>> mouseEventSandboxExtensions;
    if (sandboxExtensions)
        mouseEventSandboxExtensions = consumeSandboxExtensions(WTF::move(*sandboxExtensions));

    bool handled = false;

#if !PLATFORM(IOS_FAMILY)
    if (!handled && m_headerBanner)
        handled = Ref { *m_headerBanner }->mouseEvent(mouseEvent);
    if (!handled && m_footerBanner)
        handled = Ref { *m_footerBanner }->mouseEvent(mouseEvent);
#endif // !PLATFORM(IOS_FAMILY)

    if (RefPtr frame = WebProcess::singleton().webFrame(frameID); !handled && frame) {
        CurrentEvent currentEvent(mouseEvent);
        auto mouseEventResult = frame->handleMouseEvent(mouseEvent);
        if (auto remoteMouseEventData = mouseEventResult.remoteUserInputEventData()) {
            revokeSandboxExtensions(mouseEventSandboxExtensions);
            completionHandler(false, *remoteMouseEventData);
            return;
        }
        handled = mouseEventResult.wasHandled();
    }

    revokeSandboxExtensions(mouseEventSandboxExtensions);

    RefPtr drawingArea = m_drawingArea;
    bool shouldDeferDidReceiveEvent = [&] {
        if (!drawingArea)
            return false;

        if (mouseEvent->type() != WebEventType::MouseMove)
            return false;

        if (mouseEvent->button() != WebMouseEventButton::None)
            return false;

        if (mouseEvent->force())
            return false;

        return true;
    }();

    flushDeferredDidReceiveMouseEvent();

    if (shouldDeferDidReceiveEvent) {
        // For mousemove events where the user is only hovering (not clicking and dragging),
        // we defer sending the mouse event reply until the end of the rendering update to
        // throttle the rate of these events to the rendering update frequency. This logic
        // works in tandem with the mouse event queue in the UI process, which coalesces
        // mousemove events until the reply is received after the rendering update.
        m_deferredDidReceiveMouseEvent = { { WTF::move(completionHandler), handled } };
        protect(corePage())->scheduleRenderingUpdate({ });
        return;
    }

    completionHandler(handled, std::nullopt);

#if PLATFORM(IOS_FAMILY)
    if (mouseEvent->type() == WebEventType::MouseUp)
        removeTextInteractionSources(TextInteractionSource::Mouse);
#endif
}

void WebPage::mouseDidLeaveLocalRoot(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr)
        localFrame->eventHandler().mouseDidLeaveLocalRoot();
}

void WebPage::setLastKnownMousePosition(WebCore::FrameIdentifier frameID, const DoublePoint& eventPoint, const DoublePoint& globalPoint, std::optional<WebCore::LastKnownMousePositionSource>&& source)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || !frame->coreLocalFrame() || !frame->coreLocalFrame()->view())
        return;

    frame->coreLocalFrame()->eventHandler().setLastKnownMousePosition(eventPoint, globalPoint, WTF::move(source));
}

void WebPage::dispatchFakeMouseMoveEventInFrame(WebCore::FrameIdentifier frameID, const DoublePoint& eventPoint, const DoublePoint& globalPoint)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!localFrame || !localFrame->view())
        return;

    CheckedRef eventHandler = localFrame->eventHandler();
    eventHandler->setLastKnownMousePosition(eventPoint, globalPoint, LastKnownMousePositionSource::Mouse);
    eventHandler->dispatchFakeMouseMoveEventSoon();
}

void WebPage::mousePointerDidDisappear()
{
    if (RefPtr page = corePage()) {
        page->forEachLocalFrame([](LocalFrame& frame) {
            frame.eventHandler().mousePointerDidDisappear();
        });
    }
}

void WebPage::startDeferringResizeEvents()
{
    corePage()->startDeferringResizeEvents();
}

void WebPage::flushDeferredResizeEvents()
{
    protect(corePage())->flushDeferredResizeEvents();
}

void WebPage::startDeferringScrollEvents()
{
    corePage()->startDeferringScrollEvents();
}

void WebPage::flushDeferredScrollEvents()
{
    protect(corePage())->flushDeferredScrollEvents();
}

void WebPage::startDeferringIntersectionObservations()
{
    corePage()->startDeferringIntersectionObservations();
}

void WebPage::flushDeferredIntersectionObservations()
{
    protect(corePage())->flushDeferredIntersectionObservations();
}

void WebPage::flushDeferredDidReceiveMouseEvent()
{
    if (auto info = std::exchange(m_deferredDidReceiveMouseEvent, std::nullopt))
        info->completionHandler(info->handled, std::nullopt);
}

void WebPage::performHitTestForModifierFlagsChangeOnMouseEvent(FrameIdentifier frameID, Ref<WebMouseEvent>&& eventRefMoveIn, CompletionHandler<void(Variant<WebHitTestResultData, RemoteUserInputEventData>&&, OptionSet<WebEventModifier>)>&& completionHandler)
{
    const Ref event = WTF::move(eventRefMoveIn);
    auto modifiers = event->modifiers();
    RefPtr frame = WebFrame::webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!localFrame || !localFrame->view())
        return completionHandler({ }, modifiers);

    auto hitTestResult = localFrame->eventHandler().getHitTestResultForMouseEvent(platform(event));

    auto subframe = EventHandler::subframeForTargetNode(protect(hitTestResult.targetNode()).get());
    if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(subframe)) {
        if (RefPtr remoteFrameView = remoteFrame->view()) {
            return completionHandler(RemoteUserInputEventData {
                remoteFrame->frameID(),
                remoteFrameView->convertFromRootView(roundedIntPoint(event->position()))
            }, modifiers);
        }
    }

    String toolTip;
    TextDirection toolTipDirection;
    corePage()->chrome().getToolTip(hitTestResult, toolTip, toolTipDirection);

    auto hitTestResultData = makeWebHitTestResultData(hitTestResult, toolTip);

    completionHandler(WTF::move(hitTestResultData), modifiers);
}

void WebPage::handleWheelEvent(FrameIdentifier frameID, Ref<WebWheelEvent>&& eventRefMoveIn, const OptionSet<WheelEventProcessingSteps>& processingSteps, std::optional<bool> willStartSwipe, CompletionHandler<void(std::optional<WebCore::ScrollingNodeID>, std::optional<WebCore::WheelScrollGestureState>, bool, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    const Ref event = WTF::move(eventRefMoveIn);
#if ENABLE(ASYNC_SCROLLING)
    RefPtr remoteScrollingCoordinator = dynamicDowncast<RemoteScrollingCoordinator>(scrollingCoordinator());
    if (remoteScrollingCoordinator)
        remoteScrollingCoordinator->setCurrentWheelEventWillStartSwipe(willStartSwipe);
#else
    UNUSED_PARAM(willStartSwipe);
#endif

    auto [handleWheelEventResult, _] = wheelEvent(frameID, event, processingSteps);
#if ENABLE(ASYNC_SCROLLING)
    if (remoteScrollingCoordinator) {
        auto gestureInfo = remoteScrollingCoordinator->takeCurrentWheelGestureInfo();
        completionHandler(gestureInfo.wheelGestureNode, gestureInfo.wheelGestureState, handleWheelEventResult.wasHandled(), handleWheelEventResult.remoteUserInputEventData());
        return;
    }
#endif
    completionHandler({ }, { }, handleWheelEventResult.wasHandled(), handleWheelEventResult.remoteUserInputEventData());
}

std::pair<HandleUserInputEventResult, OptionSet<EventHandling>> WebPage::wheelEvent(const FrameIdentifier& frameID, const WebWheelEvent& wheelEvent, OptionSet<WheelEventProcessingSteps> processingSteps)
{
    m_internals->userActivity.impulse();

    CurrentEvent currentEvent(wheelEvent);

    auto dispatchWheelEvent = [&](const WebWheelEvent& wheelEvent, OptionSet<WheelEventProcessingSteps> processingSteps) {
        RefPtr frame = WebProcess::singleton().webFrame(frameID);
        if (!frame || !frame->coreLocalFrame() || !frame->coreLocalFrame()->view())
            return std::pair { HandleUserInputEventResult { false }, OptionSet<EventHandling> { } };

        auto platformWheelEvent = platform(wheelEvent);
        return protect(frame->coreLocalFrame()->eventHandler())->handleWheelEvent(platformWheelEvent, processingSteps);
    };

    auto [result, handling] = dispatchWheelEvent(wheelEvent, processingSteps);
    LOG_WITH_STREAM(WheelEvents, stream << "WebPage::wheelEvent - processing steps " << processingSteps << " handled " << result.wasHandled());
    return { result, handling };
}

#if PLATFORM(IOS_FAMILY)
void WebPage::dispatchWheelEventWithoutScrolling(FrameIdentifier frameID, Ref<WebWheelEvent>&& wheelEventRef, CompletionHandler<void(bool, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    const auto& wheelEvent = wheelEventRef.get();
#if ENABLE(KINETIC_SCROLLING)
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr localFrame = frame ? frame->coreLocalFrame() : nullptr;
    auto gestureState = localFrame ? localFrame->eventHandler().wheelScrollGestureState() : std::nullopt;
    bool isCancelable = !gestureState || gestureState == WheelScrollGestureState::Blocking || wheelEvent.phase() == WebWheelEvent::Phase::Began;
#else
    bool isCancelable = true;
#endif
    auto [result, handling] = this->wheelEvent(frameID, wheelEvent, { isCancelable ? WheelEventProcessingSteps::BlockingDOMEventDispatch : WheelEventProcessingSteps::NonBlockingDOMEventDispatch });
    // The caller of dispatchWheelEventWithoutScrolling never cares about DidReceiveEvent being sent back.
    completionHandler(result.wasHandled() && handling.contains(EventHandling::DefaultPrevented), result.remoteUserInputEventData());
}
#endif

void WebPage::keyEvent(FrameIdentifier frameID, Ref<WebKeyboardEvent>&& keyboardEventRefMoveIn, CompletionHandler<void(bool)>&& completionHandler)
{
    const Ref keyboardEvent = WTF::move(keyboardEventRefMoveIn);
    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    m_internals->userActivity.impulse();

    PlatformKeyboardEvent::setCurrentModifierState(platform(keyboardEvent).modifiers());

    CurrentEvent currentEvent(keyboardEvent);

    bool handled = false;
    if (RefPtr frame = WebProcess::singleton().webFrame(frameID))
        handled = frame->handleKeyEvent(keyboardEvent);

    completionHandler(handled);
}

bool WebPage::handleKeyEventByRelinquishingFocusToChrome(const KeyboardEvent& event)
{
    if (m_page->tabKeyCyclesThroughElements())
        return false;

    if (event.charCode() != '\t')
        return false;

    if (!event.shiftKey() || event.ctrlKey() || event.metaKey())
        return false;

    ASSERT(event.type() == eventNames().keypressEvent);
    // Allow a shift-tab keypress event to relinquish focus even if we don't allow tab to cycle between
    // elements inside the view. We can only do this for shift-tab, not tab itself because
    // tabKeyCyclesThroughElements is used to make tab character insertion work in editable web views.
    return protect(corePage()->focusController())->relinquishFocusToChrome(FocusDirection::Backward);
}

void WebPage::validateCommand(const String& commandName, CompletionHandler<void(bool, int32_t)>&& completionHandler)
{
    bool isEnabled = false;
    int32_t state = 0;
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return completionHandler({ }, { });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = focusedPluginViewForFrame(*frame))
        isEnabled = pluginView->isEditingCommandEnabled(commandName);
    else
#endif
    {
        auto command = protect(frame->editor())->command(commandName);
        state = (command.state() != TriState::False);
        isEnabled = command.isSupported() && command.isEnabled();
    }

    completionHandler(isEnabled, state);
}

void WebPage::executeEditCommand(const String& commandName, const String& argument)
{
    executeEditingCommand(commandName, argument);
}

void WebPage::setNeedsFontAttributes(bool needsFontAttributes)
{
    if (m_needsFontAttributes == needsFontAttributes)
        return;

    m_needsFontAttributes = needsFontAttributes;

    if (m_needsFontAttributes)
        scheduleFullEditorStateUpdate();
}

void WebPage::setCurrentHistoryItemForReattach(Ref<FrameState>&& mainFrameState)
{
    if (RefPtr localMainFrame = m_mainFrame->provisionalFrame() ? m_mainFrame->provisionalFrame() : m_mainFrame->coreLocalFrame())
        localMainFrame->loader().history().setCurrentItem(toHistoryItem(m_historyItemClient, Ref { WTF::move(mainFrameState) }));
}

void WebPage::requestFontAttributesAtSelectionStart(CompletionHandler<void(const WebCore::FontAttributes&)>&& completionHandler)
{
    RefPtr focusedOrMainFrame = corePage()->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return completionHandler({ });
    Ref editor = focusedOrMainFrame->editor();
    auto attributes = editor->fontAttributesAtSelectionStart();
#if PLATFORM(COCOA)
    attributes.blockPresentationIntents = editor->blockPresentationIntentsAtSelectionStart();
#endif
    completionHandler(attributes);
}

void WebPage::cancelCurrentInteractionInformationRequest()
{
#if PLATFORM(IOS_FAMILY)
    if (auto reply = WTF::move(m_pendingSynchronousPositionInformationReply))
        reply(InteractionInformationAtPosition::invalidInformation());
#endif
}

#if ENABLE(TOUCH_EVENTS)
static std::expected<bool, WebCore::RemoteFrameGeometryTransformer> handleTouchEvent(FrameIdentifier frameID, const WebTouchEvent& touchEvent, Page* page)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return false;

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame || !localFrame->view())
        return false;

    return localFrame->eventHandler().handleTouchEvent(platform(touchEvent));
}
#endif

RefPtr<WebCore::LocalFrame> WebPage::localRootFrame(std::optional<WebCore::FrameIdentifier> frameID)
{
    if (RefPtr webFrame = WebProcess::singleton().webFrame(frameID)) {
        ASSERT(webFrame->coreLocalFrame());
        ASSERT(webFrame->coreLocalFrame()->isRootFrame());
        return webFrame->coreLocalFrame();
    }
    ASSERT(m_page);
    ASSERT(m_page->localMainFrame());
    RefPtr page = m_page;
    return page ? page->localMainFrame() : nullptr;
}

#if ENABLE(IOS_TOUCH_EVENTS)
std::expected<bool, WebCore::RemoteFrameGeometryTransformer> WebPage::dispatchTouchEvent(FrameIdentifier frameID, const WebTouchEvent& touchEvent)
{
    SetForScope userIsInteractingChange { m_userIsInteracting, true };
    m_lastInteractionLocation = touchEvent.position();
    CurrentEvent currentEvent(touchEvent);
    auto handleTouchEventResult = handleTouchEvent(frameID, touchEvent, m_page.get());
    if (handleTouchEventResult.has_value())
        updatePotentialTapSecurityOrigin(frameID, touchEvent, *handleTouchEventResult);

    if (touchEvent.type() == WebEventType::TouchEnd && handleTouchEventResult.value_or(false)) {
        if (RefPtr localMainFrame = this->localMainFrame()) {
            if (RefPtr document = localMainFrame->document()) {
                FloatPoint adjustedPoint;
                RefPtr responder = localMainFrame->nodeRespondingToClickEvents(FloatPoint(touchEvent.position()), adjustedPoint);
                if (responder && document->quirks().shouldAllowNativeTapsOnMediaElements(*responder))
                    handleTouchEventResult = false;
            }
        }
    }

    return handleTouchEventResult;
}

void WebPage::didBeginTouchPoint(FloatPoint locationInRootView)
{
    m_hasAnyActiveTouchPoints = true;
    m_potentialTapSecurityOrigin = nullptr;
    m_potentialTapSecurityOriginRootFrameID = std::nullopt;
    m_lastTouchLocationBeforeTap = locationInRootView;
}

void WebPage::updatePotentialTapSecurityOrigin(FrameIdentifier frameID, const WebTouchEvent& touchEvent, bool wasHandled)
{
    if (wasHandled)
        return;

    if (!touchEvent.isPotentialTap())
        return;

    if (touchEvent.type() != WebEventType::TouchStart)
        return;

    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return;

    RefPtr localRootFrame = webFrame->coreLocalFrame();
    if (!localRootFrame)
        return;

    RefPtr document = localRootFrame->document();
    if (!document)
        return;

    if (localRootFrame->isMainFrame() && !document->handlingTouchEvent())
        return;

    RefPtr touchEventTargetFrame = localRootFrame;
    while (RefPtr localSubframe = dynamicDowncast<LocalFrame>(touchEventTargetFrame->eventHandler().touchEventTargetSubframe()))
        touchEventTargetFrame = WTF::move(localSubframe);

    auto& touches = touchEventTargetFrame->eventHandler().touches();
    if (touches.isEmpty())
        return;

    ASSERT(touches.size() == 1);

    if (auto targetDocument = touchEventTargetFrame->document()) {
        m_potentialTapSecurityOrigin = targetDocument->securityOrigin();
        m_potentialTapSecurityOriginRootFrameID = localRootFrame->frameID();
    }
}
#elif ENABLE(TOUCH_EVENTS)
void WebPage::touchEvent(Ref<WebTouchEvent>&& touchEventRef, CompletionHandler<void(std::optional<WebEventType>, bool)>&& completionHandler)
{
    const auto& touchEvent = touchEventRef.get();
    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame)
        return;

    CurrentEvent currentEvent(touchEvent);

    bool handled = handleTouchEvent(localMainFrame->frameID(), touchEvent, m_page.get()).value_or(false);

    completionHandler(touchEvent.type(), handled);
}
#endif

#if ENABLE(COORDINATED_TOUCH_EVENTS)
bool WebPage::dispatchTouchEvent(Ref<WebTouchEvent>&& event)
{
    bool result = false;
    touchEvent(WTF::move(event), [&](std::optional<WebEventType>, bool handled) {
        result = handled;
    });
    return result;
}
#endif

void WebPage::cancelPointer(WebCore::PointerID pointerId, const WebCore::IntPoint& documentPoint)
{
    m_page->pointerCaptureController().cancelPointer(pointerId, documentPoint);
}

void WebPage::touchWithIdentifierWasRemoved(WebCore::PointerID pointerId)
{
    m_page->pointerCaptureController().touchWithIdentifierWasRemoved(pointerId);
}

void WebPage::resetPointerCapture()
{
    m_page->pointerCaptureController().reset();
}

#if ENABLE(MAC_GESTURE_EVENTS)
static HandleUserInputEventResult handleGestureEvent(FrameIdentifier frameID, const WebGestureEvent& event, Page* page)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return false;

    RefPtr coreLocalFrame = frame->coreLocalFrame();
    if (!coreLocalFrame)
        return false;
    return coreLocalFrame->eventHandler().handleGestureEvent(platform(event));
}

void WebPage::gestureEvent(FrameIdentifier frameID, const WebGestureEvent& gestureEvent, CompletionHandler<void(std::optional<WebEventType>, bool, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    CurrentEvent currentEvent(gestureEvent);
    auto result = handleGestureEvent(frameID, gestureEvent, protect(m_page).get());
    completionHandler(gestureEvent.type(), result.wasHandled(), result.remoteUserInputEventData());
}
#endif

bool WebPage::scroll(Page* page, ScrollDirection direction, ScrollGranularity granularity)
{
    RefPtr focusedOrMainFrame = page->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return false;
    return focusedOrMainFrame->eventHandler().scrollRecursively(direction, granularity);
}

bool WebPage::logicalScroll(Page* page, ScrollLogicalDirection direction, ScrollGranularity granularity)
{
    RefPtr focusedOrMainFrame = page->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return false;
    return focusedOrMainFrame->eventHandler().logicalScrollRecursively(direction, granularity);
}

bool WebPage::scrollBy(WebCore::ScrollDirection scrollDirection, WebCore::ScrollGranularity scrollGranularity)
{
    return scroll(protect(m_page), static_cast<ScrollDirection>(scrollDirection), static_cast<ScrollGranularity>(scrollGranularity));
}

void WebPage::centerSelectionInVisibleArea()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;
    protect(frame->selection())->revealSelection({ SelectionRevealMode::Reveal, ScrollAlignment::alignCenterAlways });
    findController().showFindIndicatorInSelection();
}

void WebPage::setDevicePostureType(WebCore::DevicePostureType type)
{
    if (type == m_devicePostureType)
        return;

    m_devicePostureType = type;
    if (RefPtr page = m_page)
        page->devicePostureTypeChanged();
}

bool WebPage::isControlledByAutomation() const
{
    return m_page->isControlledByAutomation();
}

void WebPage::setControlledByAutomation(bool controlled)
{
    m_page->setControlledByAutomation(controlled);
}

#if ENABLE(WEBDRIVER_BIDI)
void WebPage::setBidiPreloadScripts(BidiPreloadScripts&& scripts)
{
    if (scripts.revision > m_bidiPreloadScripts.revision)
        m_bidiPreloadScripts = WTF::move(scripts);
}

void WebPage::clearBidiPreloadScripts(const String& sessionIdentifier)
{
    if (m_bidiPreloadScripts.sessionIdentifier == sessionIdentifier)
        m_bidiPreloadScripts.functionDeclarations.clear();
}
#endif

void WebPage::setNetworkInterception(Inspector::NetworkInterception&& configuration, CompletionHandler<void()>&& completionHandler)
{
    // The UI process is the authority. Every process hosting a frame of the page stores the
    // configuration on its page, where loading code consults it.
    if (RefPtr page = m_page)
        page->setNetworkInterception(WTF::move(configuration));
    completionHandler();
}

void WebPage::resolveNetworkInterception(WebCore::ResourceLoaderIdentifier identifier, Inspector::NetworkInterceptOwner owner, Inspector::NetworkInterceptionPhase phase, Inspector::NetworkInterceptionResolution&& resolution)
{
    networkInterceptionSink().resolveInterception(identifier, owner, phase, WTF::move(resolution));
}

void WebPage::setResourceCachingDisabledByAutomation(bool disabled)
{
    protect(corePage())->setResourceCachingDisabledByAutomation(disabled);
}

CheckedRef<PageInspectorTarget> WebPage::ensureInspectorTarget()
{
    if (!m_inspectorTarget)
        lazyInitialize(m_inspectorTarget, makeUnique<PageInspectorTarget>(*this));
    return *m_inspectorTarget;
}

void WebPage::connectInspector(Inspector::FrontendChannel::ConnectionType connectionType)
{
    ensureInspectorTarget()->connect(connectionType);
}

void WebPage::disconnectInspector()
{
    ensureInspectorTarget()->disconnect();
}

void WebPage::sendMessageToTargetBackend(RefPtr<StringImpl>&& message)
{
    ensureInspectorTarget()->sendMessageToTargetBackend(message.get());
}

void WebPage::setInspectorShowRulers(bool showRulers)
{
    if (RefPtr page = corePage())
        protect(page->inspectorController())->setShowRulers(showRulers);
}

void WebPage::insertNewlineInQuotedContent()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;
    if (frame->selection().isNone())
        return;
    protect(frame->editor())->insertParagraphSeparatorInQuotedContent();
}

#if ENABLE(REMOTE_INSPECTOR)
void WebPage::setIndicating(bool indicating)
{
    protect(m_page->inspectorController())->setIndicating(indicating);
}
#endif

void WebPage::setBackgroundColor(const std::optional<WebCore::Color>& backgroundColor)
{
    if (m_backgroundColor == backgroundColor)
        return;

    m_backgroundColor = backgroundColor;

    for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(m_page->rootFrames())) {
        if (RefPtr frameView = rootFrame->view())
            frameView->updateBackgroundRecursively(backgroundColor);
    }

    RefPtr drawingArea = m_drawingArea;
#if USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER)
    drawingArea->backgroundColorDidChange();
#endif
    drawingArea->setNeedsDisplay();
}

WebCore::Color WebPage::effectiveBackgroundColor() const
{
    if (m_backgroundColor)
        return *m_backgroundColor;

    OptionSet<WebCore::StyleColorOptions> styleColorOptions;
    if (RefPtr page = corePage(); page && page->useDarkAppearance())
        styleColorOptions.add(WebCore::StyleColorOptions::UseDarkAppearance);

    return WebCore::RenderTheme::singleton().systemColor(WebCore::CSSValueID::Canvas, styleColorOptions);
}

void WebPage::setObscuredContentInsets(const FloatBoxExtent& obscuredContentInsets)
{
    RefPtr page = m_page;
    if (obscuredContentInsets == page->obscuredContentInsets())
        return;

    page->setObscuredContentInsets(obscuredContentInsets);

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->obscuredContentInsetsDidChange();
#endif
}

#if HAVE(NSREFRESHCONTROLLER)
void WebPage::setHasRefreshController(bool hasRefreshController)
{
    protect(m_page)->setHasRefreshController(hasRefreshController);
}
#endif

void WebPage::viewWillStartLiveResize()
{
    if (!m_page)
        return;

    // FIXME: This should propagate to all ScrollableAreas.
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (RefPtr view = frame->view())
        view->willStartLiveResize();
}

void WebPage::viewWillEndLiveResize()
{
    if (!m_page)
        return;

    // FIXME: This should propagate to all ScrollableAreas.
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (RefPtr view = frame->view())
        view->willEndLiveResize();
}

void WebPage::setInitialFocus(bool forward, bool isKeyboardEventValid, RefPtr<WebKeyboardEvent>&& eventMoveIn, CompletionHandler<void()>&& completionHandler)
{
    const RefPtr event = WTF::move(eventMoveIn);
    if (!m_page)
        return completionHandler();

    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    CheckedRef focusController { m_page->focusController() };
    RefPtr frame = focusController->focusedOrMainFrame();
    if (!frame)
        return completionHandler();
    protect(frame->document())->setFocusedElement(nullptr);

    if (isKeyboardEventValid && event && event->type() == WebEventType::KeyDown) {
        PlatformKeyboardEvent platformEvent(platform(*event));
        platformEvent.disambiguateKeyDownEvent(PlatformEvent::Type::RawKeyDown);
        focusController->setInitialFocus(forward ? FocusDirection::Forward : FocusDirection::Backward, &KeyboardEvent::create(platformEvent, &frame->windowProxy()).get());
        completionHandler();
        return;
    }

    focusController->setInitialFocus(forward ? FocusDirection::Forward : FocusDirection::Backward, nullptr);
    completionHandler();
}

void WebPage::setCanStartMediaTimerFired()
{
    if (RefPtr page = m_page)
        page->setCanStartMedia(true);
}

void WebPage::updateIsInWindow(bool isInitialState)
{
    bool isInWindow = m_activityState.contains(WebCore::ActivityState::IsInWindow);

    if (!isInWindow) {
        m_setCanStartMediaTimer.stop();
        protect(corePage())->setCanStartMedia(false);

        // The WebProcess does not yet know about this page; no need to tell it we're leaving the window.
        if (!isInitialState)
            WebProcess::singleton().pageWillLeaveWindow(m_identifier);
    } else {
        // Defer the call to Page::setCanStartMedia() since it ends up sending a synchronous message to the UI process
        // in order to get plug-in connections, and the UI process will be waiting for the Web process to update the backing
        // store after moving the view into a window, until it times out and paints white. See <rdar://problem/9242771>.
        if (m_mayStartMediaWhenInWindow)
            m_setCanStartMediaTimer.startOneShot(0_s);

        WebProcess::singleton().pageDidEnterWindow(m_identifier);
    }

    if (isInWindow)
        layoutIfNeeded();

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->didChangeIsInWindow();
#endif
}

void WebPage::visibilityDidChange()
{
    bool isVisible = m_activityState.contains(ActivityState::IsVisible);
    if (!isVisible && m_page) {
        // We save the document / scroll state when backgrounding a tab so that we are able to restore it
        // if it gets terminated while in the background.
        // FIXME: A frame in another process keeps the identifier of the back/forward item it was added to, so its state
        // is saved into that item rather than the current one once another frame adds an item.
        for (Ref frame : copyToVectorOf<Ref<LocalFrame>>(m_page->rootFrames()))
            frame->loader().history().saveDocumentAndScrollState();
    }
}

void WebPage::windowActivityDidChange()
{
#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->windowActivityDidChange();
#endif
}

void WebPage::setActivityState(OptionSet<ActivityState> activityState, ActivityStateChangeID activityStateChangeID, CompletionHandler<void()>&& callback)
{
    LOG_WITH_STREAM(ActivityState, stream << "WebPage " << identifier().toUInt64() << " setActivityState to " << activityState);

    auto changed = m_activityState ^ activityState;
    m_activityState = activityState;

    if (changed)
        updateThrottleState();

    ASSERT_WITH_MESSAGE(m_page, "setActivityState called on %" PRIu64 " but WebCore page was null", identifier().toUInt64());
    if (RefPtr page = m_page) {
        SetForScope currentlyChangingActivityState { m_lastActivityStateChanges, changed };
        page->setActivityState(activityState);
    }

#if PLATFORM(GTK) || PLATFORM(WPE)
    restoreInputMethodStateAfterPageFocus();
#endif

    protect(drawingArea())->activityStateDidChange(changed, activityStateChangeID, WTF::move(callback));
    WebProcess::singleton().pageActivityStateDidChange(m_identifier, changed);

    if (changed & ActivityState::IsInWindow)
        updateIsInWindow();

    if (changed & ActivityState::IsVisible)
        visibilityDidChange();

    if (changed & ActivityState::WindowIsActive)
        windowActivityDidChange();
}

void WebPage::didStartPageTransition()
{
    freezeLayerTree(LayerTreeFreezeReason::PageTransition);

#if HAVE(TOUCH_BAR)
    bool hasPreviouslyFocusedDueToUserInteraction = m_userInteractionsSincePageTransition.contains(UserInteractionFlag::FocusedElement);
    m_userInteractionsSincePageTransition = { };
#endif
    m_lastEditorStateWasContentEditable = EditorStateIsContentEditable::Unset;

#if PLATFORM(MAC)
    if (hasPreviouslyFocusedDueToUserInteraction)
        send(Messages::WebPageProxy::SetHasFocusedElementWithUserInteraction(false));
#endif

#if HAVE(TOUCH_BAR)
    if (m_isTouchBarUpdateSuppressedForHiddenContentEditable) {
        m_isTouchBarUpdateSuppressedForHiddenContentEditable = false;
        send(Messages::WebPageProxy::SetIsTouchBarUpdateSuppressedForHiddenContentEditable(m_isTouchBarUpdateSuppressedForHiddenContentEditable));
    }

    if (m_isNeverRichlyEditableForTouchBar) {
        m_isNeverRichlyEditableForTouchBar = false;
        send(Messages::WebPageProxy::SetIsNeverRichlyEditableForTouchBar(m_isNeverRichlyEditableForTouchBar));
    }
#endif

#if PLATFORM(IOS_FAMILY)
    m_isShowingInputViewForFocusedElement = false;
    // This is used to enable a first-tap quirk.
    m_hasHandledSyntheticClick = false;
#endif
}

void WebPage::didCompletePageTransition()
{
    unfreezeLayerTree(LayerTreeFreezeReason::PageTransition);
}

void WebPage::setMainFrameDocumentVisualUpdatesAllowed(bool allowed)
{
    if (allowed)
        unfreezeLayerTree(LayerTreeFreezeReason::DocumentVisualUpdatesNotAllowed);
    else
        freezeLayerTree(LayerTreeFreezeReason::DocumentVisualUpdatesNotAllowed);
}

void WebPage::show()
{
    send(Messages::WebPageProxy::ShowPage());
}

void WebPage::setIsTakingSnapshotsForApplicationSuspension(bool isTakingSnapshotsForApplicationSuspension)
{
    WEBPAGE_RELEASE_LOG(Resize, "setIsTakingSnapshotsForApplicationSuspension(%d)", isTakingSnapshotsForApplicationSuspension);

    if (m_page)
        m_page->setIsTakingSnapshotsForApplicationSuspension(isTakingSnapshotsForApplicationSuspension);
}

void WebPage::setNeedsDOMWindowResizeEvent()
{
    RefPtr page = m_page;
    if (!page)
        return;

    if (RefPtr localTopDocument = page->localTopDocument())
        localTopDocument->setNeedsDOMWindowResizeEvent();
}

String WebPage::userAgent(const URL& webCoreURL) const
{
    String userAgent = platformUserAgent(webCoreURL);
    if (!userAgent.isEmpty())
        return userAgent;
    return m_userAgent;
}

void WebPage::setUserAgent(String&& userAgent)
{
    if (m_userAgent == userAgent)
        return;

    m_userAgent = WTF::move(userAgent);

    if (RefPtr page = m_page)
        page->userAgentChanged();
}

void WebPage::setHasCustomUserAgent(bool hasCustomUserAgent)
{
    m_hasCustomUserAgent = hasCustomUserAgent;
}

void WebPage::suspendActiveDOMObjectsAndAnimations()
{
    protect(corePage())->suspendActiveDOMObjectsAndAnimations();
}

void WebPage::resumeActiveDOMObjectsAndAnimations()
{
    protect(corePage())->resumeActiveDOMObjectsAndAnimations();
}

void WebPage::suspend(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr page = m_page;
    WEBPAGE_RELEASE_LOG(Loading, "suspend: m_page=%p", page.get());
    if (!page)
        return completionHandler(false);

    freezeLayerTree(LayerTreeFreezeReason::PageSuspended);

    m_cachedPage = BackForwardCache::singleton().suspendPage(*page);
    ASSERT(m_cachedPage);
    if (RefPtr mainFrame = m_mainFrame->coreLocalFrame())
        mainFrame->detachFromAllOpenedFrames();
    completionHandler(true);
}

void WebPage::resume(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr page = m_page;
    WEBPAGE_RELEASE_LOG(Loading, "resume: m_page=%p", page.get());
    if (!page)
        return completionHandler(false);

    auto cachedPage = std::exchange(m_cachedPage, nullptr);
    ASSERT(cachedPage);
    if (!cachedPage)
        return completionHandler(false);

    cachedPage->restore(*page);
    page->completeFramesRestoredWithoutCommit();
    unfreezeLayerTree(LayerTreeFreezeReason::PageSuspended);
    completionHandler(true);
}

IntPoint WebPage::screenToRootView(const IntPoint& point)
{
    auto sendResult = sendSync(Messages::WebPageProxy::ScreenToRootView(point));
    auto [windowPoint] = sendResult.takeReplyOr(IntPoint { });
    return windowPoint;
}

IntPoint WebPage::rootViewToScreen(const IntPoint& point)
{
    auto sendResult = sendSync(Messages::WebPageProxy::RootViewPointToScreen(point));
    auto [screenPoint] = sendResult.takeReplyOr(IntPoint { });
    return screenPoint;
}

IntRect WebPage::rootViewToScreen(const IntRect& rect)
{
    auto sendResult = sendSync(Messages::WebPageProxy::RootViewRectToScreen(rect.toRectWithExtentsClippedToNumericLimits()));
    auto [screenRect] = sendResult.takeReplyOr(IntRect { });
    return screenRect;
}

IntPoint WebPage::accessibilityScreenToRootView(const IntPoint& point)
{
    auto sendResult = sendSync(Messages::WebPageProxy::AccessibilityScreenToRootView(point));
    auto [windowPoint] = sendResult.takeReplyOr(IntPoint { });
    return windowPoint;
}

IntRect WebPage::rootViewToAccessibilityScreen(const IntRect& rect)
{
    auto sendResult = sendSync(Messages::WebPageProxy::RootViewToAccessibilityScreen(rect));
    auto [screenRect] = sendResult.takeReplyOr(IntRect { });
    return screenRect;
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
void WebPage::requestFrameScreenPosition(FrameIdentifier frameID)
{
    send(Messages::WebPageProxy::RequestFrameScreenPosition(frameID));
}

void WebPage::scheduleAccessibilityFrameGeometryUpdate()
{
    if (AXObjectCache::accessibilityEnabled())
        send(Messages::WebPageProxy::ScheduleAccessibilityFrameGeometryUpdate());
}
#endif

KeyboardUIMode WebPage::keyboardUIMode()
{
    bool fullKeyboardAccessEnabled = WebProcess::singleton().fullKeyboardAccessEnabled();
    return static_cast<KeyboardUIMode>((fullKeyboardAccessEnabled ? KeyboardAccessFull : KeyboardAccessDefault) | (m_tabToLinks ? KeyboardAccessTabsToLinks : 0));
}

void WebPage::runJavaScript(WebFrame* frame, RunJavaScriptParameters&& parameters, ContentWorldIdentifier worldIdentifier, bool wantsResult, CompletionHandler<void(RunJavaScriptResult&&)>&& completionHandler)
{
    // NOTE: We need to be careful when running scripts that the objects we depend on don't
    // disappear during script execution.

    if (!frame || !frame->coreLocalFrame()) {
        completionHandler(makeUnexpected(ExceptionDetails { "Unable to execute JavaScript: Target frame could not be found in the page"_s, 0, 0, ExceptionDetails::Type::InvalidTargetFrame }));
        return;
    }

    RefPtr world = m_userContentController->worldForIdentifier(worldIdentifier);
    if (!world) {
        completionHandler(makeUnexpected(ExceptionDetails { "Unable to execute JavaScript: Cannot find specified content world"_s }));
        return;
    }

#if ENABLE(APP_BOUND_DOMAINS)
    if (frame->shouldEnableInAppBrowserPrivacyProtections()) {
        completionHandler(makeUnexpected(ExceptionDetails { "Unable to execute JavaScript in a frame that is not in an app-bound domain"_s, 0, 0, ExceptionDetails::Type::AppBoundDomain }));
        if (RefPtr document = frame->coreLocalFrame()->document())
            document->addConsoleMessage(MessageSource::Security, MessageLevel::Warning, "Ignoring user script injection for non-app bound domain."_s);
        WEBPAGE_RELEASE_LOG_ERROR(Loading, "runJavaScript: Ignoring user script injection for non app-bound domain");
        return;
    }
#endif
    auto source = WTF::move(parameters.source).release();
    if (!source) {
        completionHandler(makeUnexpected(ExceptionDetails { "Unable to execute JavaScript: out of memory"_s }));
        return;
    }

    bool shouldAllowUserInteraction = [&] {
        if (m_userIsInteracting)
            return true;

        if (parameters.forceUserGesture == ForceUserGesture::No)
            return false;

#if PLATFORM(COCOA)
        if (linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::ProgrammaticFocusDuringUserScriptShowsInputViews))
            return true;
#endif

        return false;
    }();

    SetForScope userIsInteractingChange { m_userIsInteracting, shouldAllowUserInteraction };
    auto resolveFunction = [world = Ref { *world }, frame = Ref { *frame }, coreFrame = Ref { *frame->coreLocalFrame() }, wantsResult, completionHandler = WTF::move(completionHandler)] (ValueOrException result) mutable {
        if (!result)
            return completionHandler(makeUnexpected(result.error()));

        if (!wantsResult)
            return completionHandler(makeUnexpected(std::nullopt));

        JSGlobalContextRef context = frame->jsContextForWorld(world.ptr());
        JSValueRef jsValue = toRef(protect(coreFrame->script())->globalObject(Ref { world->coreWorld() }), result.value());
        if (auto result = extractJavaScriptEvaluationResult(context, jsValue))
            return completionHandler(WTF::move(*result));
        return completionHandler(makeUnexpected(std::nullopt));
    };

    auto mapArguments = [] (auto&& vector) -> std::optional<HashMap<String, Function<JSC::JSValue(JSC::JSGlobalObject&)>>> {
        if (!vector)
            return std::nullopt;
        HashMap<String, Function<JSC::JSValue(JSC::JSGlobalObject&)>> map;
        for (auto&& [key, result] : borrow(*vector)) {
            map.set(key, [result = WTF::move(result)] (JSC::JSGlobalObject& globalObject) mutable -> JSC::JSValue {
                return toJS(&globalObject, result.toJS(JSContextGetGlobalContext(toRef(&globalObject))).get());
            });
        }
        return { WTF::move(map) };
    };

    WebCore::RunJavaScriptParameters coreParameters {
        WTF::move(*source),
        WTF::move(parameters.taintedness),
        WTF::move(parameters.sourceURL),
        parameters.runAsAsyncFunction == WebCore::RunAsAsyncFunction::Yes,
        mapArguments(WTF::move(parameters.arguments)),
        parameters.forceUserGesture == WebCore::ForceUserGesture::Yes,
        parameters.removeTransientActivation
    };

    JSC::JSLockHolder lock(commonVM());
#if ENABLE(WK_WEB_EXTENSIONS) && PLATFORM(COCOA)
    if (RefPtr extensionControllerProxy = webExtensionControllerProxy())
        extensionControllerProxy->globalObjectIsAvailableForFrame(*this, *frame, protect(world->coreWorld()), WebExtensionControllerProxy::CreateGlobalObject::Yes);
#endif
    protect(protect(frame->coreLocalFrame())->script())->executeAsynchronousUserAgentScriptInWorld(protect(world->coreWorld()), WTF::move(coreParameters), WTF::move(resolveFunction));
}

void WebPage::runJavaScriptInFrameInScriptWorld(RunJavaScriptParameters&& parameters, std::optional<WebCore::FrameIdentifier> frameID, const ContentWorldData& worldData, bool wantsResult, CompletionHandler<void(RunJavaScriptResult&&)>&& completionHandler)
{
    WEBPAGE_RELEASE_LOG(Process, "runJavaScriptInFrameInScriptWorld: frameID=%" PRIu64, frameID ? frameID->toUInt64() : 0);
    RefPtr webFrame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame();

    m_userContentController->addContentWorldIfNecessary(worldData);

    runJavaScript(webFrame.get(), WTF::move(parameters), worldData.identifier, wantsResult, [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)](auto&& result) mutable {
#if RELEASE_LOG_DISABLED
        UNUSED_PARAM(this);
#endif
        if (!result && result.error())
            WEBPAGE_RELEASE_LOG_ERROR(Process, "runJavaScriptInFrameInScriptWorld: Request to run JavaScript failed with error %" PRIVATE_LOG_STRING, result.error()->message);
        else
            WEBPAGE_RELEASE_LOG(Process, "runJavaScriptInFrameInScriptWorld: Request to run JavaScript succeeded");
#if PLATFORM(IOS_FAMILY)
        flushPendingFocusedElementUpdateIfNeeded();
#endif
        completionHandler(WTF::move(result));
    });
}

void WebPage::clearContentWorld(ContentWorldIdentifier worldIdentifier, CompletionHandler<void()>&& completionHandler)
{
    if (RefPtr world = m_userContentController->worldForIdentifier(worldIdentifier); world && world->coreWorld().allowNodeSnapshotCreation()) {
        WEBPAGE_RELEASE_LOG(Loading, "clearContentWorld: id=%" PUBLIC_LOG_STRING " name=%" PUBLIC_LOG_STRING, worldIdentifier.loggingString(), world->name());
        world->clearWrappers();
    }
    completionHandler();
}

void WebPage::getContentsAsString(CompletionHandler<void(const String&)>&& callback)
{
    callback(m_mainFrame->contentsAsString());
}

void WebPage::getContentsOfAllFramesAsString(CompletionHandler<void(HashMap<FrameIdentifier, String>&&)>&& completionHandler)
{
    RefPtr page = corePage();
    if (!page)
        return completionHandler({ });

    HashMap<FrameIdentifier, String> result;
    for (Ref rootFrame : copyToVectorOf<Ref<LocalFrame>>(page->rootFrames())) {
        for (RefPtr<Frame> frame = rootFrame.ptr(); frame; frame = frame->tree().traverseNextRendered(rootFrame.ptr())) {
            if (RefPtr webFrame = WebFrame::fromCoreFrame(*frame))
                result.add(frame->frameID(), webFrame->contentsAsString());
        }
    }
    completionHandler(WTF::move(result));
}

#if ENABLE(MHTML)
void WebPage::getContentsAsMHTMLData(CompletionHandler<void(const IPC::SharedBufferReference&)>&& callback)
{
    callback(IPC::SharedBufferReference(MHTMLArchive::generateMHTMLData(m_page.get())));
}
#endif

void WebPage::getRenderTreeExternalRepresentation(CompletionHandler<void(const String&)>&& callback)
{
    callback(renderTreeExternalRepresentation());
}

static RefPtr<LocalFrame> frameWithSelection(Page* page)
{
    for (RefPtr frame = page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        auto* localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;
        if (localFrame->selection().isRange())
            return localFrame;
    }
    return nullptr;
}

void WebPage::copyLinkWithHighlight()
{
    RefPtr page = m_page;
    auto url = page->fragmentDirectiveURLForSelectedText();
    RefPtr frame = page->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (url.isValid())
        protect(frame->editor())->copyURL(url, { });
}

void WebPage::getSelectionOrContentsAsString(FrameIdentifier frameID, CompletionHandler<void(const String&)>&& callback)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreLocalFrame() : nullptr;
    if (!coreFrame)
        return callback({ });

#if ENABLE(PDF_PLUGIN)
    if (RefPtr pluginView = pluginViewForFrame(coreFrame.get())) {
        auto result = pluginView->selectionString();
        if (result.isEmpty())
            result = pluginView->fullDocumentString();
        return callback(WTF::move(result));
    }
#endif

    String resultString = frame->selectionAsString();
    if (resultString.isEmpty())
        resultString = frame->contentsAsString();
    callback(resultString);
}

void WebPage::getSourceForFrame(FrameIdentifier frameID, CompletionHandler<void(const String&)>&& callback)
{
    String resultString;
    if (RefPtr frame = WebProcess::singleton().webFrame(frameID))
       resultString = frame->source();

    callback(resultString);
}

void WebPage::getMainResourceDataOfFrame(FrameIdentifier frameID, CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&& callback)
{
    RefPtr<FragmentedSharedBuffer> buffer;
    if (RefPtr frame = WebProcess::singleton().webFrame(frameID)) {
        RefPtr coreFrame = frame->coreLocalFrame();
#if ENABLE(PDF_PLUGIN)
        if (RefPtr pluginView = pluginViewForFrame(coreFrame.get()))
            buffer = pluginView->liveResourceData();
        if (!buffer)
#endif
        {
            if (RefPtr loader = coreFrame ? coreFrame->loader().documentLoader() : nullptr)
                buffer = loader->mainResourceData();
        }
    }

    callback(IPC::SharedBufferReference(WTF::move(buffer)));
}

static RefPtr<FragmentedSharedBuffer> resourceDataForFrame(LocalFrame* frame, const URL& resourceURL)
{
    if (!frame)
        return nullptr;

    RefPtr loader = frame->loader().documentLoader();
    if (!loader)
        return nullptr;

    RefPtr<ArchiveResource> subresource = loader->subresource(resourceURL);
    if (!subresource)
        return nullptr;

    return &subresource->data();
}

void WebPage::getResourceDataFromFrame(FrameIdentifier frameID, const String& resourceURLString, CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&& callback)
{
    RefPtr<FragmentedSharedBuffer> buffer;
    if (RefPtr frame = WebProcess::singleton().webFrame(frameID)) {
        URL resourceURL { resourceURLString.impl() };
        buffer = resourceDataForFrame(protect(frame->coreLocalFrame()).get(), resourceURL);
    }

    callback(IPC::SharedBufferReference(WTF::move(buffer)));
}

void WebPage::getAccessibilityTreeData(CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&& callback)
{
    IPC::SharedBufferReference dataBuffer;
#if PLATFORM(COCOA)
    if (auto treeData = protect(corePage())->accessibilityTreeData(IncludeDOMInfo::Yes)) {
        auto stream = adoptCF(CFWriteStreamCreateWithAllocatedBuffers(0, 0));
        CFWriteStreamOpen(stream.get());

        auto writeTreeToStream = [&stream](auto& tree) {
            auto utf8 = makeUTF8CString(tree);
            auto utf8Span = utf8.span();
            CFWriteStreamWrite(stream.get(), byteCast<UInt8>(utf8Span.data()), utf8Span.size());
        };
        writeTreeToStream(treeData->liveTree);
        writeTreeToStream(treeData->isolatedTree);

        auto data = adoptCF(checked_cf_cast<CFDataRef>(CFWriteStreamCopyProperty(stream.get(), kCFStreamPropertyDataWritten)));
        CFWriteStreamClose(stream.get());

        dataBuffer = IPC::SharedBufferReference(SharedBuffer::create(data.get()));
    }
#endif
    callback(dataBuffer);
}

void WebPage::updateRenderingWithForcedRepaintWithoutCallback()
{
    protect(drawingArea())->updateRenderingWithForcedRepaint();
}

void WebPage::updateRenderingWithForcedRepaint(CompletionHandler<void()>&& completionHandler)
{
    protect(drawingArea())->updateRenderingWithForcedRepaintAsync(*this, WTF::move(completionHandler));
}

void WebPage::preferencesDidChange(const WebPreferencesStore& store, std::optional<uint64_t> sharedPreferencesVersion)
{
#if ENABLE(GPU_PROCESS)
    if (sharedPreferencesVersion) {
        ASSERT(*sharedPreferencesVersion);
        auto sendResult = protect(WebProcess::singleton().parentProcessConnection())->sendSync(Messages::WebProcessProxy::WaitForSharedPreferencesForWebProcessToSync { *sharedPreferencesVersion }, 0);
        auto [success] = sendResult.takeReplyOr(false);
        if (!success)
            return; // Sync IPC has timed out or WebProcessProxy is getting destroyed
    }
#else
    UNUSED_PARAM(sharedPreferencesVersion);
#endif
    WebPreferencesStore::removeTestRunnerOverrides();
    updatePreferences(store);
}

bool WebPage::isParentProcessAWebBrowser() const
{
#if HAVE(AUDIT_TOKEN)
    return isParentProcessAFullWebBrowser(WebProcess::singleton());
#endif
    return false;
}

void WebPage::adjustSettingsForLockdownMode(Settings& settings, const WebPreferencesStore* store)
{
    bool originalSiteIsolationEnabled = settings.siteIsolationEnabled();
    bool originalUseUIProcessForBackForwardItemLoading = settings.useUIProcessForBackForwardItemLoading();
    // Disable unstable Experimental settings, even if the user enabled them for local use.
    settings.disableUnstableFeaturesForModernWebKit();
    Settings::disableGlobalUnstableFeaturesForModernWebKit();
    settings.disableFeaturesForLockdownMode();

    // Though these settings are still unstable, the web process must stay in sync with the UI process to avoid state mismatches.
    if (originalSiteIsolationEnabled)
        settings.setSiteIsolationEnabled(true);
    if (originalUseUIProcessForBackForwardItemLoading)
        settings.setUseUIProcessForBackForwardItemLoading(true);

#if PLATFORM(COCOA)
    if (settings.downloadableBinaryFontTrustedTypes() != DownloadableBinaryFontTrustedTypes::None) {
        auto downloadableBinaryFontTrustedTypes = DownloadableBinaryFontTrustedTypes::Restricted;
#if HAVE(CTFONTMANAGER_CREATEMEMORYSAFEFONTDESCRIPTORFROMDATA)
        if (settings.lockdownFontParserEnabled())
            downloadableBinaryFontTrustedTypes = DownloadableBinaryFontTrustedTypes::SafeFontParser;
#endif
        settings.setDownloadableBinaryFontTrustedTypes(downloadableBinaryFontTrustedTypes);
    }
#endif

    // FIXME: This seems like an odd place to put logic for setting global state in CoreGraphics.
#if HAVE(LOCKDOWN_MODE_PDF_ADDITIONS)
    CGEnterLockdownModeForPDF();
#endif

    if (store) {
        settings.setAllowedMediaContainerTypes(store->getStringValueForKey(WebPreferencesKey::mediaContainerTypesAllowedInLockdownModeKey()));
        settings.setAllowedMediaCodecTypes(store->getStringValueForKey(WebPreferencesKey::mediaCodecTypesAllowedInLockdownModeKey()));
        settings.setAllowedMediaVideoCodecIDs(store->getStringValueForKey(WebPreferencesKey::mediaVideoCodecIDsAllowedInLockdownModeKey()));
        settings.setAllowedMediaAudioCodecIDs(store->getStringValueForKey(WebPreferencesKey::mediaAudioCodecIDsAllowedInLockdownModeKey()));
        settings.setAllowedMediaCaptionFormatTypes(store->getStringValueForKey(WebPreferencesKey::mediaCaptionFormatTypesAllowedInLockdownModeKey()));
    }
}

void WebPage::updateSettings(const WebPreferencesStore& store, Settings& settings)
{
    updateSettingsGenerated(store, settings);

#if !PLATFORM(GTK) && !PLATFORM(WIN) && !PLATFORM(PLAYSTATION) && !PLATFORM(WPE)
    if (!settings.acceleratedCompositingEnabled()) {
        RELEASE_LOG(Layers, "updateSettings: acceleratedCompositingEnabled setting was false. WebKit cannot function in this mode; changing setting to true");
        settings.setAcceleratedCompositingEnabled(true);
    }
#endif

    bool requiresUserGestureForMedia = store.getBoolValueForKey(WebPreferencesKey::requiresUserGestureForMediaPlaybackKey());
    settings.setRequiresUserGestureForVideoPlayback(requiresUserGestureForMedia || store.getBoolValueForKey(WebPreferencesKey::requiresUserGestureForVideoPlaybackKey()));
    settings.setRequiresUserGestureForAudioPlayback(requiresUserGestureForMedia || store.getBoolValueForKey(WebPreferencesKey::requiresUserGestureForAudioPlaybackKey()));
    // Always turn on UseUIProcessForBackForwardItemLoading if SiteIsolationEnabled is on.
    settings.setUseUIProcessForBackForwardItemLoading(store.getBoolValueForKey(WebPreferencesKey::useUIProcessForBackForwardItemLoadingKey()) || store.getBoolValueForKey(WebPreferencesKey::siteIsolationEnabledKey()));
    settings.setUserInterfaceDirectionPolicy(static_cast<WebCore::UserInterfaceDirectionPolicy>(store.getUInt32ValueForKey(WebPreferencesKey::userInterfaceDirectionPolicyKey())));
    settings.setSystemLayoutDirection(static_cast<TextDirection>(store.getUInt32ValueForKey(WebPreferencesKey::systemLayoutDirectionKey())));
    settings.setJavaScriptRuntimeFlags(static_cast<JSC::RuntimeFlags>(store.getUInt32ValueForKey(WebPreferencesKey::javaScriptRuntimeFlagsKey())));
    settings.setStorageBlockingPolicy(static_cast<StorageBlockingPolicy>(store.getUInt32ValueForKey(WebPreferencesKey::storageBlockingPolicyKey())));
    settings.setEditableLinkBehavior(static_cast<WebCore::EditableLinkBehavior>(store.getUInt32ValueForKey(WebPreferencesKey::editableLinkBehaviorKey())));
#if ENABLE(DATA_DETECTION)
    settings.setDataDetectorTypes(static_cast<DataDetectorType>(store.getUInt32ValueForKey(WebPreferencesKey::dataDetectorTypesKey())));
#endif
    settings.setPitchCorrectionAlgorithm(static_cast<MediaPlayerEnums::PitchCorrectionAlgorithm>(store.getUInt32ValueForKey(WebPreferencesKey::pitchCorrectionAlgorithmKey())));
#if ENABLE(PAYMENT_REQUEST)
    settings.setPaymentRequestEnabled(store.getBoolValueForKey(WebPreferencesKey::applePayEnabledKey()));
#endif
    settings.setPrivateClickMeasurementEnabled(store.getBoolValueForKey(WebPreferencesKey::privateClickMeasurementEnabledKey()));

    // FIXME: This should be automated by adding a new field in WebPreferences*.yaml
    // that indicates override state for Lockdown mode. https://webkit.org/b/233100.
    if (WebProcess::singleton().isLockdownModeEnabled())
        adjustSettingsForLockdownMode(settings, &store);
    if (settings.forceLockdownFontParserEnabled())
        settings.setDownloadableBinaryFontTrustedTypes(DownloadableBinaryFontTrustedTypes::SafeFontParser);

    if (settings.developerExtrasEnabled()) {
        settings.setShowMediaStatsContextMenuItemEnabled(true);
        settings.setTrackConfigurationEnabled(true);
    }
}

void WebPage::updatePreferences(const WebPreferencesStore& store)
{
    WebProcess::singleton().updateProcessPreferences(store);

    Settings& settings = m_page->settings();
    updateSettings(store, settings);

    m_tabToLinks = store.getBoolValueForKey(WebPreferencesKey::tabsToLinksKey());

    bool isAppNapEnabled = store.getBoolValueForKey(WebPreferencesKey::pageVisibilityBasedProcessSuppressionEnabledKey());
    if (m_isAppNapEnabled != isAppNapEnabled) {
        m_isAppNapEnabled = isAppNapEnabled;
        updateThrottleState();
    }

#if PLATFORM(COCOA)
    m_pdfPluginEnabled = store.getBoolValueForKey(WebPreferencesKey::pdfPluginEnabledKey());

    m_selectionFlippingEnabled = store.getBoolValueForKey(WebPreferencesKey::selectionFlippingEnabledKey());
#endif

#if PLATFORM(IOS_FAMILY)
    setForceAlwaysUserScalable(m_forceAlwaysUserScalable || store.getBoolValueForKey(WebPreferencesKey::forceAlwaysUserScalableKey()));
#endif

    if (store.getBoolValueForKey(WebPreferencesKey::serviceWorkerEntitlementDisabledForTestingKey()))
        disableServiceWorkerEntitlement();
#if ENABLE(APP_BOUND_DOMAINS)
    bool shouldAllowServiceWorkersForAppBoundViews = m_limitsNavigationsToAppBoundDomains;
#else
    bool shouldAllowServiceWorkersForAppBoundViews = false;
#endif

    if (store.getBoolValueForKey(WebPreferencesKey::serviceWorkersEnabledKey())) {
        ASSERT(parentProcessHasServiceWorkerEntitlement() || shouldAllowServiceWorkersForAppBoundViews);
        if (!parentProcessHasServiceWorkerEntitlement() && !shouldAllowServiceWorkersForAppBoundViews)
            settings.setServiceWorkersEnabled(false);
    }

#if ENABLE(APP_BOUND_DOMAINS)
    m_needsInAppBrowserPrivacyQuirks = store.getBoolValueForKey(WebPreferencesKey::needsInAppBrowserPrivacyQuirksKey());
#endif

    if (RefPtr drawingArea = m_drawingArea)
        drawingArea->updatePreferences(store);

#if ENABLE(GPU_PROCESS) && !PLATFORM(COCOA)
    WebProcess::singleton().setUseGPUProcessForDOMRendering(m_shouldRenderDOMInGPUProcess && DrawingArea::supportsGPUProcessRendering());
#endif

#if ENABLE(IPC_TESTING_API)
    if ((m_ipcTestingAPIEnabled = store.getBoolValueForKey(WebPreferencesKey::ipcTestingAPIEnabledKey()))) {
        protect(WebProcess::singleton().parentProcessConnection())->setIgnoreInvalidMessageForTesting();
#if ENABLE(GPU_PROCESS)
        assertIsMainRunLoop();
        if (auto* gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection())
            gpuProcessConnection->connection().setIgnoreInvalidMessageForTesting();
#endif // ENABLE(GPU_PROCESS)

#if ENABLE(MODEL_PROCESS)
        if (auto* modelProcessConnection = WebProcess::singleton().existingModelProcessConnection())
            modelProcessConnection->connection().setIgnoreInvalidMessageForTesting();
#endif // ENABLE(MODEL_PROCESS)
    }
#endif // ENABLE(IPC_TESTING_API)

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->didChangeSettings();
#endif

    protect(corePage())->settingsDidChange();

    store.logNonDefaultValues();
}

#if ENABLE(DATA_DETECTION)

void WebPage::setDataDetectionResults(NSArray *detectionResults)
{
    DataDetectionResult dataDetectionResult;
    dataDetectionResult.setResults(detectionResults);
    send(Messages::WebPageProxy::SetDataDetectionResult(dataDetectionResult));
}

void WebPage::removeDataDetectedLinks(CompletionHandler<void(DataDetectionResult&&)>&& completionHandler)
{
    for (RefPtr frame = m_page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame.get());
        if (!localFrame)
            continue;
        RefPtr document = localFrame->document();
        if (!document)
            continue;

        DataDetection::removeDataDetectedLinksInDocument(*document);

        if (auto* results = localFrame->dataDetectionResultsIfExists()) {
            // FIXME: It seems odd that we're clearing out all data detection results here,
            // instead of only data detectors that correspond to links.
            results->setDocumentLevelResults(nullptr);
        }
    }
    completionHandler({ });
}

static void detectDataInFrame(RefPtr<Frame>&& frame, OptionSet<WebCore::DataDetectorType> dataDetectorTypes, const std::optional<double>& dataDetectionReferenceDate, UniqueRef<DataDetectionResult>&& mainFrameResult, CompletionHandler<void(DataDetectionResult&&)>&& completionHandler)
{
    while (frame && !is<LocalFrame>(*frame))
        frame = frame->tree().traverseNext();

    RefPtr localFrame = dynamicDowncast<LocalFrame>(frame.get());
    if (!localFrame) {
        completionHandler(WTF::move(mainFrameResult.get()));
        return;
    }

    DataDetection::detectContentInFrame(localFrame.get(), dataDetectorTypes, dataDetectionReferenceDate, [localFrame, mainFrameResult = WTF::move(mainFrameResult), dataDetectionReferenceDate, completionHandler = WTF::move(completionHandler), dataDetectorTypes](NSArray *results) mutable {
        localFrame->dataDetectionResults().setDocumentLevelResults(results);
        if (localFrame->isMainFrame())
            mainFrameResult->setResults(results);

        detectDataInFrame(localFrame->tree().traverseNext(), dataDetectorTypes, dataDetectionReferenceDate, WTF::move(mainFrameResult), WTF::move(completionHandler));
    });
}

void WebPage::detectDataInAllFrames(OptionSet<WebCore::DataDetectorType> dataDetectorTypes, CompletionHandler<void(DataDetectionResult&&)>&& completionHandler)
{
    auto mainFrameResult = makeUniqueRef<DataDetectionResult>();
    detectDataInFrame(Ref { corePage()->mainFrame() }, dataDetectorTypes, m_dataDetectionReferenceDate, WTF::move(mainFrameResult), WTF::move(completionHandler));
}

#endif // ENABLE(DATA_DETECTION)

void WebPage::layoutIfNeeded()
{
    protect(corePage())->layoutIfNeeded();
}

void WebPage::updateRendering()
{
    protect(corePage())->updateRendering();

#if PLATFORM(COCOA)
    findMatchRectsCollector().updateMatchRectsIfNeeded();
#endif
#if PLATFORM(MAC)
    findController().hideFindIndicatorIfStale();
#endif

#if PLATFORM(IOS_FAMILY)
    if (auto pendingUpdate = std::exchange(m_pendingFocusedElementUpdate, { }))
        emitDeferredFocusedElementUpdate(WTF::move(*pendingUpdate));

    findController().redraw();
    foundTextRangeController().redraw();
#endif
}

bool WebPage::hasRootFrames()
{
    bool result = m_page && !m_page->rootFrames().isEmpty();
#if ASSERT_ENABLED
    if (!result)
        ASSERT(m_page->settings().siteIsolationEnabled());
#endif
    return result;
}

String WebPage::rootFrameOriginString()
{
    auto rootFrameURL = [&] () -> URL {
        if (!m_page)
            return { };
        if (m_page->rootFrames().isEmpty())
            return { };
        RefPtr documentLoader = m_page->rootFrames().begin()->get().loader().documentLoader();
        if (!documentLoader)
            return { };
        return documentLoader->url();
    } ();

    Ref<SecurityOrigin> origin = SecurityOrigin::create(rootFrameURL);
    if (!origin->isOpaque())
        return origin->toRawString();

    // toRawString() is not supposed to work with opaque origins, and would just return "://".
    return makeString(rootFrameURL.protocol(), ':');
}

void WebPage::didUpdateRendering(OptionSet<DidUpdateRenderingFlags> flags)
{
    if (flags & DidUpdateRenderingFlags::PaintedLayers) {
#if ENABLE(GPU_PROCESS)
        if (m_remoteRenderingBackendProxy)
            m_remoteRenderingBackendProxy->didPaintLayers();
#endif
    }

    if (flags & DidUpdateRenderingFlags::NotifyUIProcess) {
        if (m_didUpdateRenderingAfterCommittingLoad)
            return;

        m_didUpdateRenderingAfterCommittingLoad = true;
        send(Messages::WebPageProxy::DidUpdateRenderingAfterCommittingLoad());
    }

    protect(corePage())->didUpdateRendering();
}

bool WebPage::shouldTriggerRenderingUpdate(unsigned rescheduledRenderingUpdateCount) const
{
#if ENABLE(GPU_PROCESS)
    static constexpr unsigned maxRescheduledRenderingUpdateCount = FullSpeedFramesPerSecond;
    if (rescheduledRenderingUpdateCount >= maxRescheduledRenderingUpdateCount)
        return true;

    static constexpr unsigned maxDelayedRenderingUpdateCount = 2;
    if (m_remoteRenderingBackendProxy && m_remoteRenderingBackendProxy->delayedRenderingUpdateCount() > maxDelayedRenderingUpdateCount)
        return false;
#endif
    return true;
}

void WebPage::finalizeRenderingUpdate(OptionSet<FinalizeRenderingUpdateFlags> flags)
{
#if !PLATFORM(COCOA)
    WTFBeginSignpost(this, FinalizeRenderingUpdate);
#endif

    protect(corePage())->finalizeRenderingUpdate(flags);
#if !PLATFORM(COCOA)
    serviceCanvasPaintEvents();
#endif
#if ENABLE(GPU_PROCESS)
    if (m_remoteRenderingBackendProxy) {
        RefPtr drawingArea = m_drawingArea;
        bool usesBackpressure = !drawingArea || drawingArea->usesRenderingUpdateBackpressure();
        m_remoteRenderingBackendProxy->finalizeRenderingUpdate(usesBackpressure ? UsesRenderingUpdateBackpressure::Yes : UsesRenderingUpdateBackpressure::No);
    }
#endif
    flushDeferredDidReceiveMouseEvent();
#if PLATFORM(MAC)
    sendFrameInspectorHighlights();
#endif

#if !PLATFORM(COCOA)
    WTFEndSignpost(this, FinalizeRenderingUpdate);
#endif
}

void WebPage::willStartRenderingUpdateDisplay()
{
    if (m_isClosed)
        return;
    protect(corePage())->willStartRenderingUpdateDisplay();
}

void WebPage::didCompleteRenderingUpdateDisplay()
{
    if (m_isClosed)
        return;
    protect(corePage())->didCompleteRenderingUpdateDisplay();
}

void WebPage::serviceCanvasPaintEvents()
{
    protect(corePage())->serviceCanvasPaintEvents();
}

void WebPage::didCompleteRenderingFrame()
{
    if (m_isClosed)
        return;
    protect(corePage())->didCompleteRenderingFrame();
}

void WebPage::releaseMemory(Critical critical)
{
#if ENABLE(GPU_PROCESS)
    if (m_remoteRenderingBackendProxy)
        m_remoteRenderingBackendProxy->releaseMemory();
#endif

#if USE(COORDINATED_GRAPHICS)
    if (RefPtr drawingArea = m_drawingArea)
        drawingArea->releaseMemory(critical);
#endif

    m_foundTextRangeController->clearCachedRanges();
}

void WebPage::willDestroyDecodedDataForAllImages()
{
}

unsigned WebPage::remoteImagesCountForTesting() const
{
#if ENABLE(GPU_PROCESS)
    if (m_remoteRenderingBackendProxy)
        return m_remoteRenderingBackendProxy->nativeImageCountForTesting();
#endif
    return 0;
}

WebInspectorBackend* WebPage::inspector(LazyCreationPolicy behavior)
{
    if (m_isClosed)
        return nullptr;
    if (!m_inspector && behavior == LazyCreationPolicy::CreateIfNeeded)
        m_inspector = WebInspectorBackend::create(*this);
    return m_inspector.get();
}

WebInspectorUI* WebPage::inspectorUI()
{
    if (m_isClosed)
        return nullptr;
    if (!m_inspectorUI)
        lazyInitialize(m_inspectorUI, WebInspectorUI::create(*this));
    return m_inspectorUI.get();
}

RemoteWebInspectorUI* WebPage::remoteInspectorUI()
{
    if (m_isClosed)
        return nullptr;
    if (!m_remoteInspectorUI)
        lazyInitialize(m_remoteInspectorUI, RemoteWebInspectorUI::create(*this));
    return m_remoteInspectorUI.get();
}

void WebPage::inspectorFrontendCountChanged(unsigned count)
{
    send(Messages::WebPageProxy::DidChangeInspectorFrontendCount(count));
}

#if ENABLE(VIDEO_PRESENTATION_MODE)
PlaybackSessionManager& WebPage::playbackSessionManager() LIFETIME_BOUND
{
    if (!m_playbackSessionManager)
        lazyInitialize(m_playbackSessionManager, PlaybackSessionManager::create(*this));
    return *m_playbackSessionManager;
}

VideoPresentationManager& WebPage::videoPresentationManager() LIFETIME_BOUND
{
    if (!m_videoPresentationManager)
        lazyInitialize(m_videoPresentationManager, VideoPresentationManager::create(*this, protect(playbackSessionManager())));
    return *m_videoPresentationManager;
}

void WebPage::videoControlsManagerDidChange()
{
#if ENABLE(FULLSCREEN_API)
    protect(fullScreenManager())->videoControlsManagerDidChange();
#endif
}

void WebPage::startPlayingPredominantVideo(CompletionHandler<void(bool)>&& completion)
{
    RefPtr mainFrame = m_mainFrame->coreLocalFrame();
    if (!mainFrame) {
        completion(false);
        return;
    }

    RefPtr view = mainFrame->view();
    if (!view) {
        completion(false);
        return;
    }

    RefPtr document = mainFrame->document();
    if (!document) {
        completion(false);
        return;
    }

    document->updateLayoutIgnorePendingStylesheets();
    const Vector candidates = [&] {
        Vector<Ref<HTMLMediaElement>> candidates;
        document->forEachMediaElement([&candidates](auto& element) {
            if (!element.canPlay())
                return;

            if (!element.isVisibleInViewport())
                return;

            candidates.append(element);
        });
        return candidates;
    }();

    RefPtr<HTMLMediaElement> largestElement;
    float largestArea = 0;
    auto unobscuredContentRect = view->unobscuredContentRect();
    auto unobscuredArea = unobscuredContentRect.area<RecordOverflow>();
    if (unobscuredArea.hasOverflowed()) {
        completion(false);
        return;
    }

    constexpr auto minimumViewportRatioForLargestMediaElement = 0.25;
    float minimumAreaForLargestElement = minimumViewportRatioForLargestMediaElement * unobscuredArea.value();
    for (auto& candidate : candidates) {
        auto intersectionRect = intersection(unobscuredContentRect, candidate->boundingBoxInRootViewCoordinates());
        if (intersectionRect.isEmpty())
            continue;

        auto area = intersectionRect.area<RecordOverflow>();
        if (area.hasOverflowed())
            continue;

        if (area <= largestArea)
            continue;

        if (area < minimumAreaForLargestElement)
            continue;

        largestArea = area;
        largestElement = candidate.ptr();
    }

    if (!largestElement) {
        completion(false);
        return;
    }

    UserGestureIndicator userGesture { IsProcessingUserGesture::Yes, document.get() };
    largestElement->play();
    completion(true);
}

#endif // ENABLE(VIDEO_PRESENTATION_MODE)

#if PLATFORM(IOS_FAMILY)
void WebPage::setSceneIdentifier(String&& sceneIdentifier)
{
    AudioSession::singleton().setSceneIdentifier(sceneIdentifier);
    protect(m_page)->setSceneIdentifier(WTF::move(sceneIdentifier));
}

void WebPage::setAllowsMediaDocumentInlinePlayback(bool allows)
{
    protect(m_page)->setAllowsMediaDocumentInlinePlayback(allows);
}
#endif

#if ENABLE(FULLSCREEN_API)
WebFullScreenManager& WebPage::fullScreenManager() LIFETIME_BOUND
{
    if (!m_fullScreenManager)
        m_fullScreenManager = WebFullScreenManager::create(*this);
    return *m_fullScreenManager;
}

void WebPage::isInFullscreenChanged(IsInFullscreenMode isInFullscreenMode)
{
    if (m_isInFullscreenMode == isInFullscreenMode)
        return;
    m_isInFullscreenMode = isInFullscreenMode;

#if ENABLE(META_VIEWPORT)
    resetViewportDefaultConfiguration(m_mainFrame.ptr());
#endif
}

void WebPage::closeFullScreen()
{
    removeReasonsToDisallowLayoutViewportHeightExpansion(DisallowLayoutViewportHeightExpansionReason::ElementFullScreen);

    send(Messages::WebFullScreenManagerProxy::CloseFullScreen());
}

void WebPage::prepareToEnterElementFullScreen()
{
    addReasonsToDisallowLayoutViewportHeightExpansion(DisallowLayoutViewportHeightExpansionReason::ElementFullScreen);
}

void WebPage::prepareToExitElementFullScreen()
{
    removeReasonsToDisallowLayoutViewportHeightExpansion(DisallowLayoutViewportHeightExpansionReason::ElementFullScreen);
}

#endif // ENABLE(FULLSCREEN_API)

void WebPage::addConsoleMessage(FrameIdentifier frameID, MessageSource messageSource, MessageLevel messageLevel, const String& message, std::optional<WebCore::ResourceLoaderIdentifier> requestID)
{
    if (RefPtr frame = WebProcess::singleton().webFrame(frameID))
        frame->addConsoleMessage(messageSource, messageLevel, message, requestID ? requestID->toUInt64() : 0);
}

void WebPage::enqueueSecurityPolicyViolationEvent(FrameIdentifier frameID, SecurityPolicyViolationEventInit&& eventInit)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;
    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;
    if (RefPtr document = coreFrame->document())
        document->enqueueSecurityPolicyViolationEvent(WTF::move(eventInit));
}

void WebPage::notifyReportObservers(FrameIdentifier frameID, Ref<WebCore::Report>&& report)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;
    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;
    if (RefPtr document = coreFrame->document())
        protect(document->reportingScope())->notifyReportObservers(WTF::move(report));
}

void WebPage::sendReportToEndpoints(FrameIdentifier frameID, URL&& baseURL, const Vector<String>& endpointURIs, const Vector<String>& endpointTokens, IPC::FormDataReference&& reportData, WebCore::ViolationReportType reportType)
{
    auto report = reportData.takeData();
    if (!report)
        return;

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame) {
        localFrame = frame->provisionalFrame();
        if (!localFrame)
            return;

        // With site isolation, the frame is still provisional at the time of a
        // CSP frame-ancestors violation, so its outgoingReferrerURL is not yet
        // set. Recover it from the provisional DocumentLoader's request so that
        // PingLoader produces the correct HTTP Referer header on the report POST.
        if (RefPtr docLoader = localFrame->loader().provisionalDocumentLoader()) {
            auto referrer = docLoader->request().httpReferrer();
            if (!referrer.isEmpty())
                localFrame->loader().setOutgoingReferrer(URL { referrer.impl() });
        }
    }

    for (auto& url : borrow(endpointURIs))
        PingLoader::sendViolationReport(*localFrame, URL { baseURL, url.impl() }, Ref { *report }, reportType);

    RefPtr document = localFrame->document();
    if (!document)
        return;

    for (auto& token : borrow(endpointTokens)) {
        if (auto url = document->endpointURIForToken(token); !url.isEmpty())
            PingLoader::sendViolationReport(*localFrame, URL { baseURL, url.impl() }, Ref { *report }, reportType);
    }
}

NotificationPermissionRequestManager* WebPage::notificationPermissionRequestManager()
{
    if (m_notificationPermissionRequestManager)
        return m_notificationPermissionRequestManager.get();

    lazyInitialize(m_notificationPermissionRequestManager, NotificationPermissionRequestManager::create(this));
    return m_notificationPermissionRequestManager.get();
}

#if ENABLE(DRAG_SUPPORT)

#if PLATFORM(GTK) || PLATFORM(WPE)
void WebPage::performDragControllerAction(DragControllerAction action, const IntPoint& clientPosition, const IntPoint& globalPosition, OptionSet<DragOperation> draggingSourceOperationMask, SelectionData&& selectionData, OptionSet<DragApplicationFlags> flags, CompletionHandler<void(std::optional<DragOperation>, DragHandlingMethod, bool, unsigned, IntRect, IntRect, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    if (!m_page)
        return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::nullopt);

    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame)
        return;

    DragData dragData(&selectionData, clientPosition, globalPosition, draggingSourceOperationMask, flags, anyDragDestinationAction(), m_identifier);
    switch (action) {
    case DragControllerAction::Entered:
    case DragControllerAction::Updated: {
        auto resolvedDragAction = m_page->dragController().dragEnteredOrUpdated(*localMainFrame, WTF::move(dragData));
        if (std::holds_alternative<RemoteUserInputEventData>(resolvedDragAction))
            return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::get<RemoteUserInputEventData>(resolvedDragAction));
        auto dragOperation = std::get<std::optional<DragOperation>>(resolvedDragAction);
        return completionHandler(dragOperation, m_page->dragController().dragHandlingMethod(), m_page->dragController().mouseIsOverFileInput(), m_page->dragController().numberOfItemsToBeAccepted(), { }, { }, std::nullopt);
    }
    case DragControllerAction::Exited:
        m_page->dragController().dragExited(*localMainFrame, WTF::move(dragData));
        return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::nullopt);

    case DragControllerAction::PerformDragOperation: {
        m_page->dragController().performDragOperation(WTF::move(dragData), *localMainFrame);
        return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::nullopt);
    }
    }
    ASSERT_NOT_REACHED();
}
#else
void WebPage::performDragControllerAction(std::optional<FrameIdentifier> frameID, DragControllerAction action, DragData&& dragData, CompletionHandler<void(std::optional<DragOperation>, DragHandlingMethod, bool, unsigned, IntRect, IntRect, std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    if (!m_page)
        return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::nullopt);

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame();
    if (!frame) {
        ASSERT_NOT_REACHED();
        return;
    }

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        return;
    }

    switch (action) {
    case DragControllerAction::Entered:
    case DragControllerAction::Updated: {
        auto resolvedDragAction = m_page->dragController().dragEnteredOrUpdated(*localFrame, WTF::move(dragData));
        if (std::holds_alternative<RemoteUserInputEventData>(resolvedDragAction))
            return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::get<RemoteUserInputEventData>(resolvedDragAction));
        auto dragOperation = std::get<std::optional<DragOperation>>(resolvedDragAction);
        return completionHandler(dragOperation, m_page->dragController().dragHandlingMethod(), m_page->dragController().mouseIsOverFileInput(), m_page->dragController().numberOfItemsToBeAccepted(), m_page->dragCaretController().caretRectInMainFrameViewCoordinates(), m_page->dragCaretController().editableElementRectInMainFrameViewCoordinates(), std::nullopt);
    }
    case DragControllerAction::Exited:
        m_page->dragController().dragExited(*localFrame, WTF::move(dragData));
        return completionHandler(std::nullopt, DragHandlingMethod::None, false, 0, { }, { }, std::nullopt);
    case DragControllerAction::PerformDragOperation:
        break;
    }
    ASSERT_NOT_REACHED();
}

void WebPage::performDragOperation(std::optional<WebCore::FrameIdentifier> frameID, WebCore::DragData&& dragData, SandboxExtension::Handle&& sandboxExtensionHandle, Vector<SandboxExtension::Handle>&& sandboxExtensionsForUpload, CompletionHandler<void(DragOperationResult dragOperationResult)>&& completionHandler)
{
    m_pendingDropSandboxExtensionHandle = WTF::move(sandboxExtensionHandle);
    m_pendingDropExtensionHandlesForFileUpload = WTF::move(sandboxExtensionsForUpload);

    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame();
    if (!frame) {
        ASSERT_NOT_REACHED();
        completionHandler(false);
        return;
    }

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame) {
        ASSERT_NOT_REACHED();
        completionHandler(false);
        return;
    }

    DragEventTargetData dragEventTargetData = m_page->dragController().performDragOperation(WTF::move(dragData), *localFrame);

    WTF::switchOn(dragEventTargetData, [&](WebCore::DragEventHandled handled) {
        completionHandler(handled == WebCore::DragEventHandled::Yes);
    }, [&](const WebCore::RemoteUserInputEventData& remoteUserInputEventData) {
        if (remoteUserInputEventData.targetFrameID != *frameID && m_pendingDropSandboxExtensionHandle && m_pendingDropExtensionHandlesForFileUpload) {
            DragEventForwardingData result {
                remoteUserInputEventData,
                WTF::move(*m_pendingDropSandboxExtensionHandle),
                WTF::move(*m_pendingDropExtensionHandlesForFileUpload)
            };
            completionHandler(WTF::move(result));
            return;
        }
        completionHandler(false);
    });
}
#endif

void WebPage::dragEnded(std::optional<FrameIdentifier> frameID, IntPoint clientPosition, IntPoint globalPosition, OptionSet<DragOperation> dragOperationMask, CompletionHandler<void(std::optional<RemoteUserInputEventData>)>&& completionHandler)
{
    IntPoint adjustedGlobalPosition(globalPosition.x() + m_page->dragController().dragOffset().x(), globalPosition.y() + m_page->dragController().dragOffset().y());

    m_page->dragController().dragEnded();
    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame();
    if (!frame)
        return completionHandler(std::nullopt);

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame)
        return completionHandler(std::nullopt);

    RefPtr view = localFrame->view();
    if (!view)
        return completionHandler(std::nullopt);

    // FIXME: These are fake modifier keys here, but they should be real ones instead.
    PlatformMouseEvent event(clientPosition, adjustedGlobalPosition, MouseButton::Left, PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), 0, WebCore::SyntheticClickType::NoTap, MouseEventInputSource::Default);
    auto remoteUserInputEventData = localFrame->eventHandler().dragSourceEndedAt(event, dragOperationMask);

    completionHandler(remoteUserInputEventData);

    m_isStartingDrag = false;
}

void WebPage::dragSourceEnded(FrameIdentifier frameID, IntPoint clientPositionInMainFrameView, IntPoint globalPosition, OptionSet<DragOperation> dragOperationMask)
{
    IntPoint adjustedGlobalPosition(globalPosition.x() + m_page->dragController().dragOffset().x(), globalPosition.y() + m_page->dragController().dragOffset().y());

    m_isStartingDrag = false;
    m_page->dragController().dragEnded();

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr localFrame = frame->coreLocalFrame();
    if (!localFrame)
        return;

    RefPtr localRootView = localFrame->rootFrame().view();
    if (!localRootView)
        return;

    auto clientPosition = roundedIntPoint(localRootView->convertFromRootViewAcrossIsolatedFrames(FloatPoint { clientPositionInMainFrameView }));

    // FIXME: These are fake modifier keys here, but they should be real ones instead.
    PlatformMouseEvent event(clientPosition, adjustedGlobalPosition, MouseButton::Left, PlatformEvent::Type::MouseMoved, 0, { }, MonotonicTime::now(), 0, WebCore::SyntheticClickType::NoTap, MouseEventInputSource::Default);
    localFrame->eventHandler().dragSourceEnded(event, dragOperationMask);
}

void WebPage::willPerformLoadDragDestinationAction()
{
    if (auto pendingDropSandboxExtensionHandle = std::exchange(m_pendingDropSandboxExtensionHandle, std::nullopt))
        m_sandboxExtensionTracker.willPerformLoadDragDestinationAction(SandboxExtension::create(WTF::move(pendingDropSandboxExtensionHandle.value())));
}

void WebPage::mayPerformUploadDragDestinationAction()
{
    if (!m_pendingDropExtensionHandlesForFileUpload)
        return;

    for (auto& extensionHandle : borrow(*m_pendingDropExtensionHandlesForFileUpload)) {
        if (auto extension = SandboxExtension::create(WTF::move(extensionHandle)))
            extension->consumePermanently();
    }

    m_pendingDropExtensionHandlesForFileUpload = std::nullopt;
}

void WebPage::didStartDrag(std::optional<FrameIdentifier> frameID)
{
    m_isStartingDrag = false;

    if (RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame()) {
        if (RefPtr localFrame = frame->coreLocalFrame())
            localFrame->eventHandler().didStartDrag();
    }
}

void WebPage::dragCancelled(std::optional<FrameIdentifier> frameID)
{
    m_isStartingDrag = false;

    if (RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : &mainWebFrame()) {
        if (RefPtr localFrame = frame->coreLocalFrame())
            localFrame->eventHandler().dragCancelled();
    }
}

#if ENABLE(MODEL_PROCESS)
void WebPage::modelDragEnded(NodeIdentifier nodeIdentifier)
{
    RefPtr node = Node::fromIdentifier(nodeIdentifier);
    if (!node)
        return;

    RefPtr modelElement = dynamicDowncast<HTMLModelElement>(node);
    if (!modelElement)
        return;

    modelElement->resetModelTransformAfterDrag();
}
#endif

#endif // ENABLE(DRAG_SUPPORT)

#if ENABLE(MODEL_PROCESS)
void WebPage::requestInteractiveModelElementAtPoint(std::optional<FrameIdentifier> frameID, IntPoint clientPosition, IntPoint interactionLocation, CompletionHandler<void(InteractiveModelElementHitTestResult&&)>&& completionHandler)
{
    RefPtr localRoot = localRootFrame(frameID);
    if (!localRoot)
        return completionHandler(std::nullopt);

    completionHandler(localRoot->eventHandler().requestInteractiveModelElementAtPoint(clientPosition, interactionLocation));
}

void WebPage::stageModeSessionDidBegin(std::optional<FrameIdentifier> frameID, NodeIdentifier nodeID, const TransformationMatrix& transform)
{
    if (RefPtr localRoot = localRootFrame(frameID))
        localRoot->eventHandler().stageModeSessionDidBegin(nodeID, transform);
}

void WebPage::stageModeSessionDidUpdate(std::optional<FrameIdentifier> frameID, std::optional<NodeIdentifier> nodeID, const TransformationMatrix& transform)
{
    if (RefPtr localRoot = localRootFrame(frameID))
        localRoot->eventHandler().stageModeSessionDidUpdate(nodeID, transform);
}

void WebPage::stageModeSessionDidEnd(std::optional<FrameIdentifier> frameID, std::optional<NodeIdentifier> nodeID)
{
    if (RefPtr localRoot = localRootFrame(frameID))
        localRoot->eventHandler().stageModeSessionDidEnd(nodeID);
}

#if ENABLE(SPATIAL_PORTAL)
void WebPage::setPortalInteractionRegionContexts(PlatformLayerIdentifier modelLayerIdentifier, Vector<std::pair<NodeIdentifier, LayerHostingContextID>>&& contexts)
{
    if (contexts.isEmpty())
        m_portalInteractionRegionContexts.remove(modelLayerIdentifier);
    else
        m_portalInteractionRegionContexts.set(modelLayerIdentifier, WTF::move(contexts));

    WebProcess::singleton().modelProcessModelPlayerManager().portalInteractionRegionContextsDidChange(*this, modelLayerIdentifier);
}

Vector<std::pair<NodeIdentifier, LayerHostingContextID>> WebPage::portalInteractionRegionContexts(PlatformLayerIdentifier modelLayerIdentifier) const
{
    return m_portalInteractionRegionContexts.get(modelLayerIdentifier);
}
#endif
#endif

WebUndoStep* WebPage::webUndoStep(WebUndoStepID stepID)
{
    return m_undoStepMap.get(stepID);
}

void WebPage::addWebUndoStep(WebUndoStepID stepID, Ref<WebUndoStep>&& entry)
{
    bool isNewEntry = m_undoStepMap.set(stepID, WTF::move(entry)).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);
}

void WebPage::removeWebEditCommand(WebUndoStepID stepID)
{
    if (auto undoStep = m_undoStepMap.take(stepID))
        undoStep->didRemoveFromUndoManager();
}

void WebPage::unapplyEditCommand(uint64_t sequence, WebUndoStepID stepID, CompletionHandler<void()>&& completionHandler)
{
    if (sequence < m_nextUndoRedoSequenceToApply)
        return completionHandler();
    m_nextUndoRedoSequenceToApply = sequence + 1;

    RefPtr step = webUndoStep(stepID);
    if (!step)
        return completionHandler();

    protect(step->step())->unapply();
    completionHandler();
}

void WebPage::reapplyEditCommand(uint64_t sequence, WebUndoStepID stepID, CompletionHandler<void()>&& completionHandler)
{
    if (sequence < m_nextUndoRedoSequenceToApply)
        return completionHandler();
    m_nextUndoRedoSequenceToApply = sequence + 1;

    RefPtr step = webUndoStep(stepID);
    if (!step)
        return completionHandler();

    setIsInRedo(true);
    protect(step->step())->reapply();
    setIsInRedo(false);
    completionHandler();
}

void WebPage::didRemoveEditCommand(WebUndoStepID commandID)
{
    removeWebEditCommand(commandID);
}

void WebPage::closeCurrentTypingCommand()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (RefPtr document = frame->document())
        protect(document->editor())->closeTyping();
}

void WebPage::setActivePopupMenu(WebPopupMenu* menu)
{
    m_activePopupMenu = menu;
}

WebColorChooser* WebPage::activeColorChooser() const
{
    return m_activeColorChooser.get();
}

void WebPage::setActiveColorChooser(WebColorChooser* colorChooser)
{
    m_activeColorChooser = colorChooser;
}

void WebPage::didEndColorPicker()
{
    if (RefPtr activeColorChooser = m_activeColorChooser.get())
        activeColorChooser->didEndChooser();
}

void WebPage::didChooseColor(const WebCore::Color& color)
{
    if (RefPtr activeColorChooser = m_activeColorChooser.get())
        activeColorChooser->didChooseColor(color);
}

void WebPage::setActiveDataListSuggestionPicker(WebDataListSuggestionPicker& dataListSuggestionPicker)
{
    m_activeDataListSuggestionPicker = dataListSuggestionPicker;
}

void WebPage::didSelectDataListOption(const String& selectedOption)
{
    if (RefPtr activeDataListSuggestionPicker = m_activeDataListSuggestionPicker.get())
        activeDataListSuggestionPicker->didSelectOption(selectedOption);
}

void WebPage::didCloseSuggestions()
{
    if (RefPtr picker = std::exchange(m_activeDataListSuggestionPicker, nullptr).get())
        picker->didCloseSuggestions();
}

void WebPage::setActiveDateTimeChooser(WebDateTimeChooser& dateTimeChooser)
{
    m_activeDateTimeChooser = dateTimeChooser;
}

void WebPage::didChooseDate(const String& date)
{
    if (RefPtr activeDateTimeChooser = m_activeDateTimeChooser.get())
        activeDateTimeChooser->didChooseDate(date);
}

void WebPage::didEndDateTimePicker()
{
    if (RefPtr chooser = std::exchange(m_activeDateTimeChooser, nullptr))
        chooser->didEndChooser();
}

void WebPage::setActiveOpenPanelResultListener(Ref<WebOpenPanelResultListener>&& openPanelResultListener)
{
    m_activeOpenPanelResultListener = WTF::move(openPanelResultListener);
}

void WebPage::setTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator)
{
    send(Messages::WebPageProxy::SetTextIndicatorFromFrame(m_mainFrame->frameID(), WTF::move(textIndicator), WebCore::TextIndicatorLifetime::Temporary));
}

void WebPage::updateTextIndicator(RefPtr<WebCore::TextIndicator>&& textIndicator)
{
    send(Messages::WebPageProxy::UpdateTextIndicatorFromFrame(m_mainFrame->frameID(), WTF::move(textIndicator)));
}

void WebPage::replaceStringMatchesFromInjectedBundle(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly)
{
    findController().replaceMatches(matchIndices, replacementText, selectionOnly);
}

void WebPage::findString(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    findController().findString(string, options, maxMatchCount, WTF::move(completionHandler));
}

void WebPage::countStringMatchesByFrame(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(Vector<std::pair<FrameIdentifier, uint32_t>>&&)>&& completionHandler)
{
    findController().countStringMatchesByFrame(string, options, maxMatchCount, WTF::move(completionHandler));
}

void WebPage::selectLastFoundRange(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, int32_t, bool)>&& completionHandler)
{
    findController().selectLastFoundRange(string, options, maxMatchCount, WTF::move(completionHandler));
}

#if ENABLE(IMAGE_ANALYSIS)
void WebPage::findStringIncludingImages(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(std::optional<FrameIdentifier>, Vector<IntRect>&&, uint32_t, int32_t, bool)>&& completionHandler)
{
    findController().findStringIncludingImages(string, options, maxMatchCount, WTF::move(completionHandler));
}
#endif

void WebPage::findStringMatches(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Vector<Vector<WebCore::IntRect>>>>&&, std::optional<WebCore::FindSelectionInFrame>)>&& completionHandler)
{
    findController().findStringMatches(string, options, maxMatchCount, WTF::move(completionHandler));
}

void WebPage::findTextRangesForStringMatches(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, Vector<WebFoundTextRange>>&&)>&& completionHandler)
{
    foundTextRangeController().findTextRangesForStringMatches(string, options, maxMatchCount, WTF::move(completionHandler));
}

void WebPage::replaceFoundTextRangeWithString(const WebFoundTextRange& range, const String& string)
{
    foundTextRangeController().replaceFoundTextRangeWithString(range, string);
}

void WebPage::decorateTextRangeWithStyle(const WebFoundTextRange& range, WebKit::FindDecorationStyle style)
{
    foundTextRangeController().decorateTextRangeWithStyle(range, style);
}

void WebPage::scrollTextRangeToVisible(const WebFoundTextRange& range)
{
    foundTextRangeController().scrollTextRangeToVisible(range);
}

void WebPage::clearAllDecoratedFoundText()
{
    hideFindUI();
    foundTextRangeController().clearAllDecoratedFoundText();
}

void WebPage::setTextSearchOperationIsActive(bool textSearchOperationIsActive)
{
    foundTextRangeController().setTextSearchOperationIsActive(textSearchOperationIsActive);
}

void WebPage::requestRectForFoundTextRange(const WebFoundTextRange& range, CompletionHandler<void(WebCore::FloatRect)>&& completionHandler)
{
    foundTextRangeController().requestRectForFoundTextRange(range, WTF::move(completionHandler));
}

void WebPage::addLayerForFindOverlay(CompletionHandler<void(std::optional<WebCore::PlatformLayerIdentifier>)>&& completionHandler)
{
    foundTextRangeController().addLayerForFindOverlay(WTF::move(completionHandler));
}

void WebPage::removeLayerForFindOverlay(CompletionHandler<void()>&& completionHandler)
{
    foundTextRangeController().removeLayerForFindOverlay();
    completionHandler();
}

void WebPage::getImageForFindMatch(uint32_t matchIndex, CompletionHandler<void(std::optional<ImageBufferParameters>&&, std::optional<ShareableBitmapHandle>&&)>&& completionHandler)
{
    findController().getImageForFindMatch(matchIndex, WTF::move(completionHandler));
}

void WebPage::selectFindMatch(uint32_t matchIndex)
{
    findController().selectFindMatch(matchIndex);
}

void WebPage::indicateFindMatch(uint32_t matchIndex)
{
    findController().indicateFindMatch(matchIndex);
}

void WebPage::hideFindUI()
{
    findController().hideFindUI();
}

#if PLATFORM(IOS_FAMILY)
void WebPage::hideFindIndicator()
{
    findController().hideFindIndicator();
}
#endif

void WebPage::updateFindUIAfterFindingAllMatches(bool found, const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, bool shouldUpdateFindIndicator)
{
    findController().scheduleFindUIUpdateAfterFindingAllMatches(found, string, options, maxMatchCount, shouldUpdateFindIndicator);
}

void WebPage::countStringMatches(const String& string, OptionSet<FindOptions> options, uint32_t maxMatchCount, CompletionHandler<void(uint32_t)>&& completionHandler)
{
    findController().countStringMatches(string, options, maxMatchCount, WTF::move(completionHandler));
}

void WebPage::replaceMatches(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly, CompletionHandler<void(uint64_t)>&& completionHandler)
{
    auto numberOfReplacements = findController().replaceMatches(matchIndices, replacementText, selectionOnly);
    completionHandler(numberOfReplacements);
}

#if !PLATFORM(IOS_FAMILY)
void WebPage::didChangeSelectedIndexForActivePopupMenu(int32_t newIndex)
{
    changeSelectedIndex(newIndex);
    m_activePopupMenu = nullptr;
}

void WebPage::changeSelectedIndex(int32_t index)
{
    if (RefPtr menu = m_activePopupMenu)
        menu->didChangeSelectedIndex(index);
}
#endif

#if PLATFORM(IOS_FAMILY)
void WebPage::didChooseFilesForOpenPanelWithDisplayStringAndIcon(const Vector<String>& files, const String& displayString, std::span<const uint8_t> iconData)
{
    RefPtr activeOpenPanelResultListener = m_activeOpenPanelResultListener;
    if (!activeOpenPanelResultListener)
        return;

    RefPtr<Icon> icon;
    if (!iconData.empty()) {
        RetainPtr<CFDataRef> dataRef = adoptCF(CFDataCreate(nullptr, iconData.data(), iconData.size()));
        RetainPtr<CGDataProviderRef> imageProviderRef = adoptCF(CGDataProviderCreateWithCFData(dataRef.get()));
        RetainPtr<CGImageRef> imageRef = adoptCF(CGImageCreateWithPNGDataProvider(imageProviderRef.get(), nullptr, true, kCGRenderingIntentDefault));
        if (!imageRef)
            imageRef = adoptCF(CGImageCreateWithJPEGDataProvider(imageProviderRef.get(), nullptr, true, kCGRenderingIntentDefault));
        icon = Icon::create(WTF::move(imageRef));
    }

    activeOpenPanelResultListener->didChooseFilesWithDisplayStringAndIcon(files, displayString, icon.get());
    m_activeOpenPanelResultListener = nullptr;
}
#endif

void WebPage::didChooseFilesForOpenPanel(const Vector<String>& files, const Vector<String>& replacementFiles)
{
    if (RefPtr activeOpenPanelResultListener = std::exchange(m_activeOpenPanelResultListener, nullptr))
        activeOpenPanelResultListener->didChooseFiles(files, replacementFiles);
}

void WebPage::didCancelForOpenPanel()
{
    if (RefPtr activeOpenPanelResultListener = std::exchange(m_activeOpenPanelResultListener, nullptr))
        activeOpenPanelResultListener->didCancelFileChoosing();
}

#if ENABLE(SANDBOX_EXTENSIONS)
void WebPage::extendSandboxForFilesFromOpenPanel(Vector<SandboxExtension::Handle>&& handles)
{
    bool result = SandboxExtension::consumePermanently(handles);
    if (!result) {
        // We have reports of cases where this fails for some unknown reason, <rdar://problem/10156710>.
        WTFLogAlways("WebPage::extendSandboxForFileFromOpenPanel(): Could not consume a sandbox extension");
    }
}
#endif

#if ENABLE(GEOLOCATION)
void WebPage::didReceiveGeolocationPermissionDecision(GeolocationIdentifier geolocationID, const String& authorizationToken, WebCore::AccuracyMode grantedAccuracyMode)
{
    m_geolocationPermissionRequestManager->didReceiveGeolocationPermissionDecision(geolocationID, authorizationToken, grantedAccuracyMode);
}
#endif

#if ENABLE(MEDIA_STREAM)

void WebPage::userMediaAccessWasGranted(UserMediaRequestIdentifier userMediaID, WebCore::CaptureDevice&& audioDevice, WebCore::CaptureDevice&& videoDevice, WebCore::MediaDeviceHashSalts&& mediaDeviceIdentifierHashSalts, Vector<SandboxExtension::Handle>&& handles, CompletionHandler<void()>&& completionHandler)
{
    SandboxExtension::consumePermanently(handles);

    m_userMediaPermissionRequestManager->userMediaAccessWasGranted(userMediaID, WTF::move(audioDevice), WTF::move(videoDevice), WTF::move(mediaDeviceIdentifierHashSalts), WTF::move(completionHandler));
}

void WebPage::userMediaAccessWasDenied(UserMediaRequestIdentifier userMediaID, uint64_t reason, String&& message, WebCore::MediaConstraintType invalidConstraint)
{
    m_userMediaPermissionRequestManager->userMediaAccessWasDenied(userMediaID, static_cast<MediaAccessDenialReason>(reason), WTF::move(message), invalidConstraint);
}

void WebPage::captureDevicesChanged()
{
    m_userMediaPermissionRequestManager->captureDevicesChanged();
}

void WebPage::voiceActivityDetected()
{
    protect(corePage())->voiceActivityDetected();
}

#if USE(GSTREAMER)
void WebPage::setOrientationForMediaCapture(uint64_t rotation)
{
    m_page->forEachDocument([&](auto& document) {
        document.orientationChanged(rotation);
    });
}

void WebPage::setMockCaptureDevicesInterrupted(bool isCameraInterrupted, bool isMicrophoneInterrupted)
{
    MockRealtimeMediaSourceCenter::setMockCaptureDevicesInterrupted(isCameraInterrupted, isMicrophoneInterrupted);
}

void WebPage::triggerMockCaptureConfigurationChange(bool forCamera, bool forMicrophone, bool forDisplay)
{
    MockRealtimeMediaSourceCenter::singleton().triggerMockCaptureConfigurationChange(forCamera, forMicrophone, forDisplay);
}
#endif // USE(GSTREAMER)

#endif // ENABLE(MEDIA_STREAM)

#if ENABLE(ENCRYPTED_MEDIA)
void WebPage::mediaKeySystemWasGranted(MediaKeySystemRequestIdentifier mediaKeySystemID, String&& mediaKeysHashSalt)
{
    m_mediaKeySystemPermissionRequestManager->mediaKeySystemWasGranted(mediaKeySystemID, WTF::move(mediaKeysHashSalt));
}

void WebPage::mediaKeySystemWasDenied(MediaKeySystemRequestIdentifier mediaKeySystemID, String&& message)
{
    m_mediaKeySystemPermissionRequestManager->mediaKeySystemWasDenied(mediaKeySystemID, WTF::move(message));
}
#endif

#if !PLATFORM(IOS_FAMILY)
void WebPage::advanceToNextMisspelling(bool startBeforeSelection)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->editor())->advanceToNextMisspelling(startBeforeSelection);
}
#endif

bool WebPage::hasRichlyEditableSelection() const
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return false;

    if (m_page->dragCaretController().isContentRichlyEditable())
        return true;

    return frame->selection().selection().isContentRichlyEditable();
}

void WebPage::changeSpellingToWord(const String& word)
{
    replaceSelectionWithText(protect(corePage()->focusController().focusedOrMainFrame()).get(), word, EditAction::InsertReplacement);
}

void WebPage::unmarkAllMisspellings()
{
    for (RefPtr frame = m_page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document())
            protect(document->markers())->removeMarkers(DocumentMarkerType::Spelling);
    }
}

void WebPage::unmarkAllBadGrammar()
{
    for (RefPtr frame = m_page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document())
            protect(document->markers())->removeMarkers(DocumentMarkerType::Grammar);
    }
}

#if USE(APPKIT)
void WebPage::uppercaseWord(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    protect(coreFrame->editor())->uppercaseWord();
}

void WebPage::lowercaseWord(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    protect(coreFrame->editor())->lowercaseWord();
}

void WebPage::capitalizeWord(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;


    protect(coreFrame->editor())->capitalizeWord();
}

void WebPage::convertToTraditionalChinese(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    protect(coreFrame->editor())->convertToTraditionalChinese();
}

void WebPage::convertToSimplifiedChinese(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

    protect(coreFrame->editor())->convertToSimplifiedChinese();
}
#endif

#if !PLATFORM(COCOA)
void WebPage::setTextForActivePopupMenu(int32_t index)
{
    if (RefPtr menu = m_activePopupMenu)
        menu->setTextForIndex(index);
}
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
void WebPage::failedToShowPopupMenu()
{
    if (!m_activePopupMenu)
        return;

    auto activePopupMenu = std::exchange(m_activePopupMenu, nullptr);
    if (auto* popupClient = activePopupMenu->client()) {
#if PLATFORM(WPE)
        popupClient->showFallbackPopupMenu();
#else
        popupClient->popupDidHide();
#endif
    }
}
#endif

#if ENABLE(CONTEXT_MENUS)
void WebPage::didSelectItemFromActiveContextMenu(const WebContextMenuItemData& item, CompletionHandler<void()>&& completionHandler)
{
    if (auto contextMenu = std::exchange(m_contextMenu, nullptr))
        contextMenu->itemSelected(item);
    completionHandler();
}
#endif

void WebPage::replaceSelectionWithText(LocalFrame* frame, const String& text, EditAction editingAction)
{
    return protect(frame->editor())->replaceSelectionWithText(text, Editor::SelectReplacement::Yes, Editor::SmartReplace::No, editingAction);
}

#if !PLATFORM(IOS_FAMILY)
void WebPage::clearSelection()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->selection())->clear();
}
#endif

void WebPage::restoreSelectionInFocusedEditableElement()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (!frame->selection().isNone())
        return;

    if (RefPtr document = frame->document()) {
        if (RefPtr element = document->focusedElement())
            element->updateFocusAppearance(SelectionRestorationMode::RestoreOrSelectAll, SelectionRevealMode::DoNotReveal);
    }
}

bool WebPage::mainFrameHasCustomContentProvider() const
{
    if (RefPtr frame = localMainFrame()) {
        auto* webFrameLoaderClient = dynamicDowncast<WebLocalFrameLoaderClient>(frame->loader().client());
        ASSERT(webFrameLoaderClient);
        return webFrameLoaderClient->frameHasCustomContentProvider();
    }

    return false;
}

void WebPage::updateMainFrameScrollOffsetPinning()
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;

    auto pinnedState = frameView->edgePinnedState();
    if (pinnedState != m_cachedMainFramePinnedState) {
        send(Messages::WebPageProxy::DidChangeScrollOffsetPinningForMainFrame(pinnedState));
        m_cachedMainFramePinnedState = pinnedState;
    }
}

void WebPage::mainFrameDidLayout()
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    unsigned pageCount = protect(corePage())->pageCountAssumingLayoutIsUpToDate();
    if (pageCount != m_cachedPageCount) {
        send(Messages::WebPageProxy::DidChangePageCount(pageCount));
        m_cachedPageCount = pageCount;
    }

#if PLATFORM(COCOA) || PLATFORM(GTK)
    if (RefPtr viewGestureGeometryCollector = m_viewGestureGeometryCollector)
        viewGestureGeometryCollector->mainFrameDidLayout();
#endif
#if PLATFORM(IOS_FAMILY)
    if (RefPtr frameView = localMainFrameView()) {
        IntSize newContentSize = frameView->contentsSize();
        LOG_WITH_STREAM(VisibleRects, stream << "WebPage " << m_identifier.toUInt64() << " mainFrameDidLayout setting content size to " << newContentSize);
        if (m_viewportConfiguration.setContentsSize(newContentSize))
            viewportConfigurationChanged();
    }
#endif
}

#if ENABLE(PDF_PLUGIN)

void WebPage::addPluginView(PluginView& pluginView)
{
    ASSERT(!m_pluginViews.contains(pluginView));
    m_pluginViews.add(pluginView);
    updateFrameHasPDFPlugin(pluginView.frameID());
}

void WebPage::removePluginView(PluginView& pluginView)
{
    ASSERT(m_pluginViews.contains(pluginView));
    m_pluginViews.remove(pluginView);
    updateFrameHasPDFPlugin(pluginView.frameID());
}

bool WebPage::frameHasPDFPlugin(LocalFrame& frame) const
{
    RefPtr document = frame.document();
    if (!document)
        return false;

    for (auto& pluginView : m_pluginViews) {
        if (&pluginView.pluginElement().document() == document)
            return true;
    }
    return false;
}

void WebPage::updateFrameHasPDFPlugin(FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr localFrame = frame->coreLocalFrame();
    send(Messages::WebPageProxy::SetFrameHasPDFPlugin(frameID, localFrame && frameHasPDFPlugin(*localFrame)));
}

#endif // ENABLE(PDF_PLUGIN)

void WebPage::sendSetWindowFrame(const FloatRect& windowFrame)
{
#if PLATFORM(COCOA)
    m_hasCachedWindowFrame = false;
#endif
    send(Messages::WebPageProxy::SetWindowFrameIPC(windowFrame));
}

#if PLATFORM(COCOA)

void WebPage::windowAndViewFramesChanged(const ViewWindowCoordinates& coordinates, CompletionHandler<void()>&& completionHandler)
{
    m_windowFrameInScreenCoordinates = coordinates.windowFrameInScreenCoordinates;
    m_windowFrameInUnflippedScreenCoordinates = coordinates.windowFrameInUnflippedScreenCoordinates;
    m_viewFrameInWindowCoordinates = coordinates.viewFrameInWindowCoordinates;

    m_accessibilityPosition = coordinates.accessibilityViewCoordinates;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    cacheAXPosition(m_accessibilityPosition);
#endif

    m_hasCachedWindowFrame = !m_windowFrameInUnflippedScreenCoordinates.isEmpty();

    if (completionHandler)
        completionHandler();
}

void WebPage::updateMouseEventTargetAfterWindowAndViewFramesChanged(const DoublePoint& mousePositionInView, const DoublePoint& currentMouseGlobalPosition)
{
    RefPtr localMainFrame = m_mainFrame->coreLocalFrame();
    if (!localMainFrame)
        return;

    setLastKnownMousePosition(localMainFrame->frameID(), mousePositionInView, currentMouseGlobalPosition);
    localMainFrame->eventHandler().updateMouseEventTargetAfterLayoutIfNeeded();
}

#endif

void WebPage::setMainFrameIsScrollable(bool isScrollable)
{
    m_mainFrameIsScrollable = isScrollable;
    protect(drawingArea())->mainFrameScrollabilityChanged(isScrollable);

    if (RefPtr frameView = localMainFrameView()) {
        frameView->setCanHaveScrollbars(isScrollable);
        frameView->setProhibitsScrolling(!isScrollable);
    }
}

bool WebPage::windowIsFocused() const
{
    return m_page->focusController().isActive();
}

bool WebPage::windowAndWebPageAreFocused() const
{
    return isVisible() && m_page->focusController().isFocused() && m_page->focusController().isActive();
}

bool WebPage::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (decoder.messageReceiverName() == Messages::WebInspectorBackend::messageReceiverName()) {
        if (RefPtr inspector = this->inspector())
            inspector->didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::WebInspectorUI::messageReceiverName()) {
        if (RefPtr inspectorUI = this->inspectorUI())
            inspectorUI->didReceiveMessage(connection, decoder);
        return true;
    }

    if (decoder.messageReceiverName() == Messages::RemoteWebInspectorUI::messageReceiverName()) {
        if (RefPtr remoteInspectorUI = this->remoteInspectorUI())
            remoteInspectorUI->didReceiveMessage(connection, decoder);
        return true;
    }

#if ENABLE(FULLSCREEN_API)
    if (decoder.messageReceiverName() == Messages::WebFullScreenManager::messageReceiverName()) {
        protect(fullScreenManager())->didReceiveMessage(connection, decoder);
        return true;
    }
#endif
    return false;
}

#if ENABLE(ASYNC_SCROLLING)
ScrollingCoordinator* WebPage::scrollingCoordinator() const
{
    return protect(corePage())->scrollingCoordinator();
}

#endif

WebPage::SandboxExtensionTracker::~SandboxExtensionTracker()
{
    invalidate();
}

void WebPage::SandboxExtensionTracker::invalidate()
{
    m_pendingProvisionalSandboxExtension = nullptr;

    if (RefPtr extension = std::exchange(m_provisionalSandboxExtension, nullptr))
        extension->revoke();

    if (RefPtr extension = std::exchange(m_committedSandboxExtension, nullptr))
        extension->revoke();
}

void WebPage::SandboxExtensionTracker::willPerformLoadDragDestinationAction(RefPtr<SandboxExtension>&& pendingDropSandboxExtension)
{
    setPendingProvisionalSandboxExtension(WTF::move(pendingDropSandboxExtension));
}

void WebPage::SandboxExtensionTracker::beginLoad(SandboxExtension::Handle&& handle)
{
    setPendingProvisionalSandboxExtension(SandboxExtension::create(WTF::move(handle)));
}

void WebPage::SandboxExtensionTracker::beginReload(WebFrame* frame, SandboxExtension::Handle&& handle)
{
    ASSERT_UNUSED(frame, frame->isMainFrame());

    // Maintain existing provisional SandboxExtension in case of a reload, if the new handle is null. This is needed
    // because the UIProcess sends us a null handle if it already sent us a handle for this path in the past.
    if (auto sandboxExtension = SandboxExtension::create(WTF::move(handle)))
        setPendingProvisionalSandboxExtension(WTF::move(sandboxExtension));
}

void WebPage::SandboxExtensionTracker::setPendingProvisionalSandboxExtension(RefPtr<SandboxExtension>&& pendingProvisionalSandboxExtension)
{
    m_pendingProvisionalSandboxExtension = WTF::move(pendingProvisionalSandboxExtension);
}

bool WebPage::SandboxExtensionTracker::shouldReuseCommittedSandboxExtension(LocalFrame& frame)
{
    ASSERT(frame.isMainFrame());

    Ref frameLoader = frame.loader();
    FrameLoadType frameLoadType = frameLoader->loadType();

    // If the page is being reloaded, it should reuse whatever extension is committed.
    if (isReload(frameLoadType))
        return true;

    if (m_pendingProvisionalSandboxExtension)
        return false;

    RefPtr documentLoader = frameLoader->documentLoader();
    RefPtr provisionalDocumentLoader = frameLoader->provisionalDocumentLoader();
    if (!documentLoader || !provisionalDocumentLoader)
        return false;

    if (documentLoader->url().protocolIsFile() && provisionalDocumentLoader->url().protocolIsFile())
        return true;

    return false;
}

void WebPage::SandboxExtensionTracker::didStartProvisionalLoad(LocalFrame& frame)
{
    if (!frame.isMainFrame())
        return;

    // We should only reuse the commited sandbox extension if it is not null. It can be
    // null if the last load was for an error page.
    if (m_committedSandboxExtension && shouldReuseCommittedSandboxExtension(frame))
        m_pendingProvisionalSandboxExtension = m_committedSandboxExtension;

    ASSERT(!m_provisionalSandboxExtension);

    m_provisionalSandboxExtension = WTF::move(m_pendingProvisionalSandboxExtension);
    if (RefPtr extension = m_provisionalSandboxExtension)
        extension->consume();
}

void WebPage::SandboxExtensionTracker::didCommitProvisionalLoad(WebFrame* frame)
{
    if (!frame->isMainFrame())
        return;

    if (RefPtr committedSandboxExtension = m_committedSandboxExtension)
        committedSandboxExtension->revoke();

    m_committedSandboxExtension = WTF::move(m_provisionalSandboxExtension);

    // We can also have a non-null m_pendingProvisionalSandboxExtension if a new load is being started.
    // This extension is not cleared, because it does not pertain to the failed load, and will be needed.
}

void WebPage::SandboxExtensionTracker::didFailProvisionalLoad(WebFrame* frame)
{
    if (!frame->isMainFrame())
        return;

    if (RefPtr extension = std::exchange(m_provisionalSandboxExtension, nullptr))
        extension->revoke();

    // We can also have a non-null m_pendingProvisionalSandboxExtension if a new load is being started
    // (notably, if the current one fails because the new one cancels it). This extension is not cleared,
    // because it does not pertain to the failed load, and will be needed.
}

void WebPage::setCustomTextEncodingName(const String& encoding)
{
    if (RefPtr localMainFrame = this->localMainFrame())
        localMainFrame->loader().reloadWithOverrideEncoding(encoding);
}

void WebPage::didRemoveBackForwardItem(BackForwardFrameItemIdentifier frameItemID)
{
    WebBackForwardListProxy::removeItem(frameItemID);
}

void WebPage::invalidateBackForwardListCache()
{
    if (RefPtr page = m_page) {
        if (auto* client = dynamicDowncast<WebBackForwardListProxy>(page->backForward().client()))
            client->invalidateCachedListCounts();
    }
}

#if PLATFORM(MAC)
void WebPage::setCaretAnimatorType(WebCore::CaretAnimatorType caretType)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->selection())->caretAnimatorInvalidated(caretType);
}

void WebPage::setCaretBlinkingSuspended(bool suspended)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    protect(frame->selection())->setCaretBlinkingSuspended(suspended);
}

#endif

void WebPage::setContentInversion(ContentInversion contentInversion)
{
    auto forcedColorsAreInverted = [&] {
        switch (contentInversion) {
        case ContentInversion::System:
            // The inverted-colors media feature then uses ScreenData::screenHasInvertedColors.
            return ForcedAccessibilityValue::System;
        case ContentInversion::Inverted:
            return ForcedAccessibilityValue::On;
        case ContentInversion::NotInverted:
            return ForcedAccessibilityValue::Off;
        }
        ASSERT_NOT_REACHED();
        return ForcedAccessibilityValue::System;
    }();

    Ref page = *m_page;
    if (page->settings().forcedColorsAreInvertedAccessibilityValue() == forcedColorsAreInverted)
        return;

    page->settings().setForcedColorsAreInvertedAccessibilityValue(forcedColorsAreInverted);
    page->accessibilitySettingsDidChange();
}

void WebPage::setUseColorAppearance(bool useDarkAppearance, bool useElevatedUserInterfaceLevel)
{
    protect(corePage())->setUseColorAppearance(useDarkAppearance ? WebCore::UseDarkAppearance::Yes : WebCore::UseDarkAppearance::No, useElevatedUserInterfaceLevel ? WebCore::UseElevatedUserInterfaceLevel::Yes : WebCore::UseElevatedUserInterfaceLevel::No);

    if (m_inspectorUI)
        m_inspectorUI->effectiveAppearanceDidChange(useDarkAppearance ? WebCore::InspectorFrontendClient::Appearance::Dark : WebCore::InspectorFrontendClient::Appearance::Light);

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->effectiveAppearanceDidChange();
#endif

#if USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER)
    if (!m_backgroundColor) {
        if (RefPtr drawingArea = m_drawingArea)
            drawingArea->backgroundColorDidChange();
    }
#endif
}

void WebPage::swipeAnimationDidStart()
{
    freezeLayerTree(LayerTreeFreezeReason::SwipeAnimation);
    corePage()->setIsInSwipeAnimation(true);
}

void WebPage::swipeAnimationDidEnd()
{
    unfreezeLayerTree(LayerTreeFreezeReason::SwipeAnimation);
    corePage()->setIsInSwipeAnimation(false);
}

static FloatBoxExtent computedPageMargin(PrintContext& printContext, const PrintInfo& printInfo)
{
    FloatSize paperSize { printInfo.availablePaperWidth + printInfo.margin.left() + printInfo.margin.right(), printInfo.availablePaperHeight + printInfo.margin.top() + printInfo.margin.bottom() };
    auto margin = printContext.computedPageMargin(paperSize, printInfo.margin);
#if PLATFORM(COCOA)
    // Auto sides keep the print margin which already leaves room for the header and footer.
    if (printInfo.minimumTopMargin > 0 && margin.top() != printInfo.margin.top())
        margin.setTop(std::max(margin.top(), printInfo.minimumTopMargin));
    if (printInfo.minimumBottomMargin > 0 && margin.bottom() != printInfo.margin.bottom())
        margin.setBottom(std::max(margin.bottom(), printInfo.minimumBottomMargin));
#endif
    FloatSize pageAreaSize { paperSize.width() - margin.left() - margin.right(), paperSize.height() - margin.top() - margin.bottom() };
    if (pageAreaSize.isEmpty())
        return printInfo.margin;
    return margin;
}

static FloatSize computedPageAreaSize(PrintContext& printContext, const PrintInfo& printInfo)
{
    auto margin = computedPageMargin(printContext, printInfo);
    auto horizontalMarginDelta = (printInfo.margin.left() - margin.left()) + (printInfo.margin.right() - margin.right());
    auto verticalMarginDelta = (printInfo.margin.top() - margin.top()) + (printInfo.margin.bottom() - margin.bottom());
    return { printInfo.availablePaperWidth + horizontalMarginDelta, printInfo.availablePaperHeight + verticalMarginDelta };
}

void WebPage::beginPrinting(FrameIdentifier frameID, const PrintInfo& printInfo)
{
    RELEASE_LOG(Printing, "Begin printing.");

    PrintContextAccessScope scope { *this };

    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreFrame = frame->coreLocalFrame();
    if (!coreFrame)
        return;

#if PLATFORM(COCOA)
    if (pdfDocumentForPrintingFrame(coreFrame.get()))
        return;
#endif

    if (!m_printContext) {
        m_printContext = PrintContext::create(coreFrame.get());
        protect(protect(corePage())->mainFrame())->dispatchBeforePrintEvent();
    }
    RefPtr printContext = m_printContext;

    updatePrintingLayerTreeFreezeState();

    auto beginLayout = [&](FloatSize size) {
        printContext->begin(size.width(), size.height());

        // PrintContext::begin() performed a synchronous layout which might have executed a
        // script that closed the WebPage, clearing m_printContext.
        // See <rdar://problem/49731211> for cases of this happening.
        printContext = m_printContext;
        return !!printContext;
    };

    // Lay out with print media first so that @page rules inside @media print size the page area.
    FloatSize availablePaperSize { printInfo.availablePaperWidth, printInfo.availablePaperHeight };
    if (!beginLayout(availablePaperSize)) {
        updatePrintingLayerTreeFreezeState();
        return;
    }

    auto pageSize = computedPageAreaSize(*printContext, printInfo);
    if (pageSize != availablePaperSize && !beginLayout(pageSize)) {
        updatePrintingLayerTreeFreezeState();
        return;
    }

    float fullPageHeight;
    printContext->computePageRects(FloatRect(0, 0, pageSize.width(), pageSize.height()), 0, 0, printInfo.pageSetupScaleFactor, fullPageHeight, true);

#if PLATFORM(GTK)
    if (!m_printOperation)
        m_printOperation = makeUnique<WebPrintOperationGtk>(printInfo);
#endif
}

void WebPage::endPrinting(CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(Printing, "End printing.");

    if (m_inActivePrintContextAccessScope) {
        m_shouldEndPrintingImmediately = true;
        completionHandler();
        return;
    }
    endPrintingImmediately();
    completionHandler();
}

void WebPage::endPrintingImmediately()
{
    RELEASE_ASSERT(!m_inActivePrintContextAccessScope);
    m_shouldEndPrintingImmediately = false;

    if (m_printContext) {
        m_printContext = nullptr;
        protect(protect(corePage())->mainFrame())->dispatchAfterPrintEvent();
    }

    updatePrintingLayerTreeFreezeState();
}

void WebPage::updatePrintingLayerTreeFreezeState()
{
    bool shouldFreeze = m_printContext || !m_printingFramesFromOtherProcesses.isEmpty();
    if (shouldFreeze == m_layerTreeFreezeReasons.contains(LayerTreeFreezeReason::Printing))
        return;

    if (shouldFreeze)
        freezeLayerTree(LayerTreeFreezeReason::Printing);
    else
        unfreezeLayerTree(LayerTreeFreezeReason::Printing);
}

void WebPage::computePagesForPrinting(FrameIdentifier frameID, const PrintInfo& printInfo, CompletionHandler<void(const Vector<WebCore::IntRect>&, double, const WebCore::FloatBoxExtent&)>&& completionHandler)
{
    PrintContextAccessScope scope { *this };
    Vector<IntRect> resultPageRects;
    double resultTotalScaleFactorForPrinting = 1;
    auto computedPageMargin = printInfo.margin;
    computePagesForPrintingImpl(frameID, printInfo, resultPageRects, resultTotalScaleFactorForPrinting, computedPageMargin);
    completionHandler(resultPageRects, resultTotalScaleFactorForPrinting, computedPageMargin);
}

void WebPage::computePagesForPrintingImpl(FrameIdentifier frameID, const PrintInfo& printInfo, Vector<WebCore::IntRect>& resultPageRects, double& resultTotalScaleFactorForPrinting, FloatBoxExtent& computedPageMargin)
{
    ASSERT(resultPageRects.isEmpty());

    beginPrinting(frameID, printInfo);

    if (RefPtr printContext = m_printContext) {
        PrintContextAccessScope scope { *this };
        resultPageRects = printContext->pageRects();
        computedPageMargin = WebKit::computedPageMargin(*printContext, printInfo);
        resultTotalScaleFactorForPrinting = totalScaleFactorForPrinting(*printContext, printInfo);
    }
#if PLATFORM(COCOA)
    else
        computePagesForPrintingPDFDocument(frameID, printInfo, resultPageRects);
#endif // PLATFORM(COCOA)

    // If we're asked to print, we should actually print at least a blank page.
    if (resultPageRects.isEmpty())
        resultPageRects.append(IntRect(0, 0, 1, 1));
}

// Converts page rects from CSS px to points.
float WebPage::totalScaleFactorForPrinting(PrintContext& printContext, const PrintInfo& printInfo)
{
    return printContext.computeAutomaticScaleFactor(computedPageAreaSize(printContext, printInfo)) * printInfo.pageSetupScaleFactor;
}

void WebPage::paintRemoteFrameContents(FrameIdentifier frameID, const IntRect& rect, GraphicsContext& context)
{
#if ENABLE(GPU_PROCESS)
    // Painting remote frames supported only for snapshot purposes.
    if (!m_remoteSnapshotState || m_remoteSnapshotState->recorder.ptr() != &context)
        return;
    // A frame can be painted more than once, as one straddling a page break is when printing. Each
    // placeholder draws the frame where it was painted, under the clip it was painted with, so the
    // frame records once, covering every part that was painted, at the largest scale it was painted at.
    // The frame's process applies its own scroll position (see drawFrameToSnapshot()). The one that this process has
    // for the RemoteFrameView lags behind it, so draw the placeholder and pass the rect relative to the frame's visible
    // content.
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr remoteFrame = webFrame ? webFrame->coreRemoteFrame() : nullptr;
    RefPtr remoteFrameView = remoteFrame ? remoteFrame->view() : nullptr;
    auto scrollPosition = remoteFrameView ? remoteFrameView->scrollPosition() : IntPoint { };
    {
        GraphicsContextStateSaver stateSaver(context);
        context.translate(scrollPosition.x(), scrollPosition.y());
        m_remoteSnapshotState->recorder->drawSnapshotFrame(frameID);
    }
    IntRect rectRelativeToVisibleContent { { saturatingDifference(rect.x(), scrollPosition.x()), saturatingDifference(rect.y(), scrollPosition.y()) }, rect.size() };
    auto& paintedFrame = m_remoteSnapshotState->paintedFrames.add(frameID, RemoteSnapshotState::PaintedFrame { }).iterator->value;
    paintedFrame.rectRelativeToVisibleContent.unite(rectRelativeToVisibleContent);
    paintedFrame.scale = paintedFrame.scale.expandedTo(context.scaleFactor());
#else
    UNUSED_PARAM(frameID);
    UNUSED_PARAM(rect);
    UNUSED_PARAM(context);
#endif
}

#if ENABLE(GPU_PROCESS) && ENABLE(PDF_PLUGIN)
bool WebPage::recordPDFPageIntoRemoteSnapshot(GraphicsContext& context, PDFPluginIdentifier pluginIdentifier, NOESCAPE const Function<RefPtr<SharedBuffer>()>& documentData, unsigned pageIndex, const FloatRect& pageRect, ImageBuffer& fallback)
{
    if (!m_remoteSnapshotState || m_remoteSnapshotState->recorder.ptr() != &context || context.renderingMode() != RenderingMode::PDFDocument)
        return false;

    RefPtr<SharedBuffer> data;
    auto documentIdentifier = m_remoteSnapshotState->recordedPDFDocuments.getOptional(pluginIdentifier);
    if (!documentIdentifier) {
        data = documentData();
        if (!data)
            return false;
        documentIdentifier = RenderingResourceIdentifier::generate();
        m_remoteSnapshotState->recordedPDFDocuments.add(pluginIdentifier, *documentIdentifier);
    }
    m_remoteSnapshotState->recorder->drawPDFPage(*documentIdentifier, WTF::move(data), pageIndex, pageRect, fallback.copyNativeImage());
    return true;
}
#endif

#if ENABLE(GPU_PROCESS)

bool WebPage::recordRemoteSnapshot(RemoteSnapshotIdentifier snapshotIdentifier, FrameIdentifier frameIdentifier, RemoteSnapshotRole role, RenderingMode renderingMode, const FloatRect& initialClip, const FloatSize& scale, const FloatSize& rootSize, Ref<MainRunLoopSuccessCallbackAggregator>&& callback, NOESCAPE const Function<void(GraphicsContext&)>& paint)
{
    // paintRemoteFrameContents() recognises the active recording by its context.
    if (m_remoteSnapshotState) {
        callback->failed();
        return false;
    }

    Ref remoteRenderingBackend = ensureRemoteRenderingBackendProxy();

    // Only the root creates the snapshot, so a frame recording into one that has been released
    // cannot bring it back.
    if (role == RemoteSnapshotRole::Root)
        remoteRenderingBackend->createSnapshot(snapshotIdentifier, frameIdentifier, rootSize);

    m_remoteSnapshotState = { snapshotIdentifier, remoteRenderingBackend->createSnapshotRecorder(initialClip, scale, snapshotIdentifier, renderingMode), WTF::move(callback), { } };
    paint(m_remoteSnapshotState->recorder);

    // Not waited for: the GPU process knows the snapshot is complete once every placeholder has been
    // resolved. Dispatched even while the UI process is blocked waiting for the snapshot, since that
    // process is the one that asks the frame's process to record it.
    Ref parentProcessConnection = *WebProcess::singleton().parentProcessConnection();
    for (auto& [paintedFrameID, paintedFrame] : borrow(m_remoteSnapshotState->paintedFrames))
        parentProcessConnection->send(Messages::WebProcessProxy::DrawFrameToSnapshot(paintedFrameID, paintedFrame.rectRelativeToVisibleContent, snapshotIdentifier, renderingMode, paintedFrame.scale, m_remoteSnapshotState->selectionInSnapshot), 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);

    remoteRenderingBackend->sinkSnapshotRecorderIntoSnapshotFrame(WTF::move(m_remoteSnapshotState->recorder), frameIdentifier, Ref { m_remoteSnapshotState->callback }->chain());
    m_remoteSnapshotState = std::nullopt;
    return true;
}

CompletionHandler<void(bool)> WebPage::failRemoteSnapshotIfRootFails(RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
    return [snapshotIdentifier, completionHandler = WTF::move(completionHandler)](bool success) mutable {
        if (!success)
            WebProcess::singleton().failSnapshot(snapshotIdentifier);
        completionHandler(success);
    };
}

#endif // ENABLE(GPU_PROCESS)

void WebPage::drawToSnapshot(const std::optional<FloatRect>& rect, bool allowTransparentBackground, RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS)
    ASSERT(m_page->settings().remoteSnapshottingEnabled());
    completionHandler = failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler));

    RefPtr localMainFrame = this->localMainFrame();

    if (!localMainFrame) {
        completionHandler(false);
        return;
    }

    Ref frameView = *localMainFrame->view();
    auto snapshotRect = IntRect { rect.value_or(FloatRect { { }, frameView->contentsSize() }) };

    recordRemoteSnapshot(snapshotIdentifier, localMainFrame->frameID(), RemoteSnapshotRole::Root, RenderingMode::PDFDocument, snapshotRect, { 1, 1 }, snapshotRect.size(), MainRunLoopSuccessCallbackAggregator::create(WTF::move(completionHandler)), [&](GraphicsContext& context) {
        drawMainFrameToPDF(*localMainFrame, context, snapshotRect, allowTransparentBackground);
    });
#else
    UNUSED_PARAM(rect);
    UNUSED_PARAM(allowTransparentBackground);
    UNUSED_PARAM(snapshotIdentifier);
    UNUSED_PARAM(completionHandler);
#endif
}

void WebPage::drawFrameToSnapshot(FrameIdentifier frameID, const IntRect& rectRelativeToVisibleContent, RemoteSnapshotIdentifier snapshotIdentifier, RenderingMode renderingMode, const FloatSize& scale, SelectionInSnapshot selectionInSnapshot)
{
#if ENABLE(GPU_PROCESS)
    ASSERT(m_page->settings().siteIsolationEnabled());

    // Nothing waits for a reply, so a frame that cannot be recorded has to be abandoned, or the
    // snapshot would wait for it forever.
    auto abandon = [&] {
        WebProcess::singleton().abandonSnapshotFrame(snapshotIdentifier, frameID);
    };

    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreLocalFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
    RefPtr frameView = coreLocalFrame ? coreLocalFrame->view() : nullptr;
    if (!frameView) {
        abandon();
        return;
    }

    // Recorded at the scale it was painted at, which the placeholders it is drawn into apply. That scale
    // comes from the process of the parent, which may not be trusted with what this frame allocates: it is
    // capped at the device scale factor times the largest page scale a viewport can allow, so that it cannot
    // make this frame rasterize everything at the maximum image buffer size. A frame painted at more than
    // that has what it rasterizes scaled up.
    constexpr float maximumViewportScale = 10;
    auto maximumScale = deviceScaleFactor() * maximumViewportScale;
    auto recordingScaleComponent = [&](float scale) {
        return std::isfinite(scale) && scale > 0 ? std::min(scale, maximumScale) : 1.f;
    };
    FloatSize recordingScale { recordingScaleComponent(scale.width()), recordingScaleComponent(scale.height()) };

    bool recorded = recordRemoteSnapshot(snapshotIdentifier, frameID, RemoteSnapshotRole::Frame, renderingMode, rectRelativeToVisibleContent, recordingScale, { }, MainRunLoopSuccessCallbackAggregator::create([](bool) { }), [&](GraphicsContext& context) {
        // Frames hosted elsewhere within this one are told the same.
        m_remoteSnapshotState->selectionInSnapshot = selectionInSnapshot;

        // Painting in view coordinates applies the current scroll position (see paintRemoteFrameContents()) and paints the
        // scroll bars. The frame view is at the location of the frame in its parent, and the rect is relative to the frame.
        auto location = frameView->location();
        GraphicsContextStateSaver stateSaver(context);
        context.translate(-location.x(), -location.y());
        IntRect viewRect { { saturatingSum(rectRelativeToVisibleContent.x(), location.x()), saturatingSum(rectRelativeToVisibleContent.y(), location.y()) }, rectRelativeToVisibleContent.size() };

        frameView->paintContentsForSnapshot(context, viewRect, nullptr, selectionInSnapshot == SelectionInSnapshot::Exclude ? LocalFrameView::ExcludeSelection : LocalFrameView::IncludeSelection, LocalFrameView::ViewCoordinates);
    });
    if (!recorded)
        abandon();
#else
    UNUSED_PARAM(frameID);
    UNUSED_PARAM(rectRelativeToVisibleContent);
    UNUSED_PARAM(snapshotIdentifier);
    UNUSED_PARAM(scale);
    UNUSED_PARAM(selectionInSnapshot);
#endif
}

void WebPage::drawMainFrameToPDF(LocalFrame& localMainFrame, GraphicsContext& context, IntRect& snapshotRect, bool allowTransparentBackground)
{
    Ref frameView = *localMainFrame.view();

    auto originalLayoutViewportOverrideRect = frameView->layoutViewportOverrideRect();
    frameView->setLayoutViewportOverrideRect(LayoutRect(snapshotRect));
    auto originalPaintBehavior = frameView->paintBehavior();

    frameView->setPaintBehavior(originalPaintBehavior | PaintBehavior::AnnotateLinks);

    auto originalColor = frameView->baseBackgroundColor();
    if (allowTransparentBackground) {
        frameView->setTransparent(true);
        frameView->setBaseBackgroundColor(Color::transparentBlack);
    }

    pdfSnapshotAtSize(localMainFrame, context, snapshotRect, { });

    if (allowTransparentBackground) {
        frameView->setTransparent(false);
        frameView->setBaseBackgroundColor(originalColor);
    }

    frameView->setLayoutViewportOverrideRect(originalLayoutViewportOverrideRect);
    frameView->setPaintBehavior(originalPaintBehavior);
}

void WebPage::pdfSnapshotAtSize(LocalFrame& localMainFrame, GraphicsContext& context, const IntRect& snapshotRect, SnapshotOptions options)
{
    Ref frameView = *localMainFrame.view();

    auto rect = snapshotRect;
    auto bitmapSize = rect.size();

    int64_t remainingHeight = bitmapSize.height();
    int64_t nextRectY = rect.y();
    while (remainingHeight > 0) {
        // PDFs have a per-page height limit of 200 inches at 72dpi.
        // We'll export one PDF page at a time, up to that maximum height.
        static const int64_t maxPageHeight = 72 * 200;
        bitmapSize.setHeight(std::min(remainingHeight, maxPageHeight));
        rect.setHeight(bitmapSize.height());
        rect.setY(nextRectY);

        context.beginPage(FloatRect { { }, bitmapSize });
        context.scale({ 1, -1 });
        context.translate(0, -bitmapSize.height());

        paintSnapshotAtSize(rect, bitmapSize, options, localMainFrame, frameView, context);

        context.endPage();

        nextRectY += bitmapSize.height();
        remainingHeight -= maxPageHeight;
    }
}

#if PLATFORM(GTK)
void WebPage::drawPagesForPrinting(FrameIdentifier frameID, const PrintInfo& printInfo, CompletionHandler<void(std::optional<SharedMemory::Handle>&&, WebCore::ResourceError&&)>&& completionHandler)
{
    beginPrinting(frameID, printInfo);
    if (RefPtr printContext = m_printContext; printContext && m_printOperation) {
        m_printOperation->startPrint(printContext.get(), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler)] (RefPtr<WebCore::FragmentedSharedBuffer>&& data, WebCore::ResourceError&& error) mutable {
            m_printOperation = nullptr;
            std::optional<SharedMemory::Handle> ipcHandle;
            if (error.isNull()) {
                auto sharedMemory = SharedMemory::copyBuffer(*data);
                ipcHandle = sharedMemory->createHandle(SharedMemory::Protection::ReadOnly);
            }
            completionHandler(WTF::move(ipcHandle), WTF::move(error));
        });
        return;
    }
    completionHandler(std::nullopt, { });
}
#endif

void WebPage::addResourceRequest(WebCore::ResourceLoaderIdentifier identifier, const WebCore::ResourceRequest& request, const DocumentLoader* loader, LocalFrame* frame)
{
    bool isHTTPRequest = request.url().protocolIsInHTTPFamily();

    // Ignore main resource loads here, since they can start in one process and end up in another.
    // See 283102@main for an explanation for how we handle main resource loads. We also ignore
    // very low priority loads like ping and beacon requests to match previous PLT heuristics.
    // We consider file requests as part of the PLT network heuristic for ease of API testing.
    if (frame && request.requester() != ResourceRequestRequester::Main && request.internalPriority() != WebCore::ResourceLoadPriority::VeryLow && (isHTTPRequest || request.url().protocolIsFile())) {
        auto frameID = frame->frameID();
        auto& identifiers = m_networkResourceRequestIdentifiersForPageLoadTiming.ensure(frameID, [] {
            return HashSet<WebCore::ResourceLoaderIdentifier> { };
        }).iterator->value;
        if (identifiers.isEmpty())
            send(Messages::WebPageProxy::StartNetworkRequestsForPageLoadTiming(frameID));
        identifiers.add(identifier);
    }

    if (!isHTTPRequest)
        return;

    if (m_mainFrameProgressCompleted && !UserGestureIndicator::processingUserGesture())
        return;

    ASSERT(!m_trackedNetworkResourceRequestIdentifiers.contains(identifier));
    bool wasEmpty = m_trackedNetworkResourceRequestIdentifiers.isEmpty();
    m_trackedNetworkResourceRequestIdentifiers.add(identifier);
    if (wasEmpty)
        send(Messages::WebPageProxy::SetNetworkRequestsInProgress(true));
}

void WebPage::removeResourceRequest(WebCore::ResourceLoaderIdentifier identifier, LocalFrame* frame)
{
    if (frame) {
        auto frameID = frame->frameID();
        Borrow networkResourceRequestIdentifiersForPageLoadTiming { m_networkResourceRequestIdentifiersForPageLoadTiming };
        if (auto it = networkResourceRequestIdentifiersForPageLoadTiming->find(frameID); it != networkResourceRequestIdentifiersForPageLoadTiming->end()) {
            if (it->value.remove(identifier) && it->value.isEmpty())
                send(Messages::WebPageProxy::EndNetworkRequestsForPageLoadTiming(frameID, WallTime::now()));
        }
    }

    if (!m_trackedNetworkResourceRequestIdentifiers.remove(identifier))
        return;

    if (m_trackedNetworkResourceRequestIdentifiers.isEmpty())
        send(Messages::WebPageProxy::SetNetworkRequestsInProgress(false));
}

void WebPage::setMediaVolume(float volume)
{
    protect(corePage())->setMediaVolume(volume);
}

void WebPage::setMuted(MediaProducerMutedStateFlags state, CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->setMuted(state);
    completionHandler();
}

void WebPage::stopMediaCapture(MediaProducerMediaCaptureKind kind, CompletionHandler<void()>&& completionHandler)
{
#if ENABLE(MEDIA_STREAM)
    protect(corePage())->stopMediaCapture(kind);
#endif
    completionHandler();
}

void WebPage::processWillSuspend()
{
    if (RefPtr manager = mediaSessionManagerIfExists())
        manager->processWillSuspend();
}

void WebPage::processDidResume()
{
    if (RefPtr manager = mediaSessionManagerIfExists())
        manager->processDidResume();
}

bool WebPage::didReceiveRemoteCommand(PlatformMediaSession::RemoteControlCommandType type, const PlatformMediaSession::RemoteCommandArgument& argument, std::optional<WebCore::MediaSessionIdentifier> targetSession)
{
    RefPtr manager = mediaSessionManagerIfExists();
    return manager && manager->processDidReceiveRemoteControlCommand(type, argument, targetSession);
}

void WebPage::setMayStartMediaWhenInWindow(bool mayStartMedia)
{
    if (mayStartMedia == m_mayStartMediaWhenInWindow)
        return;

    m_mayStartMediaWhenInWindow = mayStartMedia;
    if (m_mayStartMediaWhenInWindow && m_page->isInWindow())
        m_setCanStartMediaTimer.startOneShot(0_s);
}

void WebPage::runModal()
{
    if (m_isClosed)
        return;
    if (m_isRunningModal)
        return;

    m_isRunningModal = true;
    send(Messages::WebPageProxy::RunModal());
#if ASSERT_ENABLED
    Ref<WebPage> protector(*this);
#endif
    RunLoop::run();
}

bool WebPage::canHandleRequest(const WebCore::ResourceRequest& request)
{
    if (LegacySchemeRegistry::shouldLoadURLSchemeAsEmptyDocument(request.url().protocol()))
        return true;

    if (request.url().protocolIsBlob())
        return true;

    return platformCanHandleRequest(request);
}

void WebPage::setCompositionForTesting(const String& compositionString, uint64_t from, uint64_t length, bool suppressUnderline, const Vector<CompositionHighlight>& highlights, const HashMap<String, Vector<WebCore::CharacterRange>>& annotations)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    Ref editor = frame->editor();
    if (!editor->canEdit())
        return;

    Vector<CompositionUnderline> underlines;
    if (!suppressUnderline)
        underlines.append(CompositionUnderline(0, compositionString.length(), CompositionUnderlineColor::TextColor, Color(Color::black), false));

    editor->setComposition(compositionString, underlines, highlights, annotations, from, from + length);
}

bool WebPage::hasCompositionForTesting()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return false;

    return frame->editor().hasComposition();
}

void WebPage::confirmCompositionForTesting(const String& compositionString)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    Ref editor = frame->editor();
    if (!editor->canEdit())
        return;

    if (compositionString.isNull())
        editor->confirmComposition();
    editor->confirmComposition(compositionString);
}

void WebPage::wheelEventHandlersChanged(bool hasHandlers)
{
    if (m_hasWheelEventHandlers == hasHandlers)
        return;

    m_hasWheelEventHandlers = hasHandlers;
    recomputeShortCircuitHorizontalWheelEventsState();
}

static bool hasEnabledHorizontalScrollbar(ScrollableArea* scrollableArea)
{
    RefPtr scrollbar = scrollableArea->horizontalScrollbar();
    return scrollbar && scrollbar->enabled();
}

bool WebPage::pageContainsAnyHorizontalScrollbars() const
{
    RefPtr page = m_page;
    if (!page)
        return false;

    for (RefPtr frame = page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;

        RefPtr frameView = localFrame->view();
        if (!frameView)
            continue;

        if (hasEnabledHorizontalScrollbar(frameView.get()))
            return true;

        auto scrollableAreas = frameView->scrollableAreas();
        if (!scrollableAreas)
            continue;

        for (CheckedRef scrollableArea : *scrollableAreas) {
            if (!scrollableArea->scrollbarsCanBeActive())
                continue;

            if (hasEnabledHorizontalScrollbar(scrollableArea.ptr()))
                return true;
        }
    }

    return false;
}

void WebPage::recomputeShortCircuitHorizontalWheelEventsState()
{
    bool canShortCircuitHorizontalWheelEvents = !m_hasWheelEventHandlers;

    if (canShortCircuitHorizontalWheelEvents) {
        // Check if we have any horizontal scroll bars on the page.
        if (pageContainsAnyHorizontalScrollbars())
            canShortCircuitHorizontalWheelEvents = false;
    }

    if (m_canShortCircuitHorizontalWheelEvents == canShortCircuitHorizontalWheelEvents)
        return;

    m_canShortCircuitHorizontalWheelEvents = canShortCircuitHorizontalWheelEvents;
    send(Messages::WebPageProxy::SetCanShortCircuitHorizontalWheelEvents(m_canShortCircuitHorizontalWheelEvents));
}

Frame* WebPage::mainFrame() const
{
    return m_page ? &m_page->mainFrame() : nullptr;
}

RefPtr<WebCore::LocalFrame> WebPage::localMainFrame() const
{
    if (auto* page = m_page.get())
        return page->localMainFrame();
    return nullptr;
}

RefPtr<WebCore::Document> WebPage::localTopDocument() const
{
    if (RefPtr page = m_page)
        return page->localTopDocument();
    return nullptr;
}

FrameView* WebPage::mainFrameView() const
{
    if (RefPtr frame = mainFrame())
        return frame->virtualView();
    return nullptr;
}

LocalFrameView* WebPage::localMainFrameView() const
{
    return dynamicDowncast<LocalFrameView>(mainFrameView());
}

bool WebPage::shouldUseCustomContentProviderForResponse(const ResourceResponse& response)
{
    auto& mimeType = response.mimeType();
    if (mimeType.isNull())
        return false;

    return m_mimeTypesWithCustomContentProviders.contains(mimeType);
}

void WebPage::didApplyStyle()
{
    sendEditorStateUpdate();
}

void WebPage::didChangeContents()
{
    sendEditorStateUpdate();
}

void WebPage::didScrollSelection()
{
#if PLATFORM(MAC)
    scheduleEditorStateUpdateForSelectionGeometry();
#else
    didChangeSelectionOrOverflowScrollPosition();
#endif
}

void WebPage::didChangeSelection(LocalFrame& frame)
{
    ++m_selectionChangeIdentifier;
    didChangeOrMoveSelection(frame);
}

void WebPage::didChangeOrMoveSelection(LocalFrame& frame)
{
    didChangeSelectionOrOverflowScrollPosition();

    if (m_userIsInteracting && frame.selection().isRange())
        m_userInteractionsSincePageTransition.add(UserInteractionFlag::SelectedRange);

#if ENABLE(WRITING_TOOLS)
    protect(corePage())->updateStateForSelectedSuggestionIfNeeded();
#endif

#if PLATFORM(IOS_FAMILY)
    resetLastSelectedReplacementRangeIfNeeded();

    if (!std::exchange(m_sendAutocorrectionContextAfterFocusingElement, false))
        return;

    callOnMainRunLoop([protectedThis = Ref { *this }, frame = Ref { frame }] {
        if (!frame->document() || frame->document()->renderTreeState() != Document::RenderTreeState::Built || frame->selection().isNone()) [[unlikely]]
            return;

        protectedThis->preemptivelySendAutocorrectionContext();
    });
#endif // PLATFORM(IOS_FAMILY)
}

void WebPage::didChangeSelectionOrOverflowScrollPosition()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    // The act of getting Dictionary Popup info can make selection changes that we should not propagate to the UIProcess.
    // Specifically, if there is a caret selection, it will change to a range selection of the word around the caret. And
    // then it will change back.
    if (frame->editor().isGettingDictionaryPopupInfo())
        return;

    // Similarly, we don't want to propagate changes to the web process when inserting text asynchronously, since we will
    // end up with a range selection very briefly right before inserting the text.
    if (m_isSelectingTextWhileInsertingAsynchronously)
        return;

#if HAVE(TOUCH_BAR)
    bool hasPreviouslyFocusedDueToUserInteraction = m_userInteractionsSincePageTransition.contains(UserInteractionFlag::FocusedElement);
    if (m_userIsInteracting && m_focusedElement)
        m_userInteractionsSincePageTransition.add(UserInteractionFlag::FocusedElement);

    if (!hasPreviouslyFocusedDueToUserInteraction && m_userInteractionsSincePageTransition.contains(UserInteractionFlag::FocusedElement)) {
        RefPtr document = frame->document();
        if (document->quirks().isTouchBarUpdateSuppressedForHiddenContentEditable()) {
            m_isTouchBarUpdateSuppressedForHiddenContentEditable = true;
            send(Messages::WebPageProxy::SetIsTouchBarUpdateSuppressedForHiddenContentEditable(m_isTouchBarUpdateSuppressedForHiddenContentEditable));
        }

        if (document->quirks().isNeverRichlyEditableForTouchBar()) {
            m_isNeverRichlyEditableForTouchBar = true;
            send(Messages::WebPageProxy::SetIsNeverRichlyEditableForTouchBar(m_isNeverRichlyEditableForTouchBar));
        }

        send(Messages::WebPageProxy::SetHasFocusedElementWithUserInteraction(true));
    }

    // Abandon the current inline input session if selection changed for any other reason but an input method direct action.
    // FIXME: This logic should be in WebCore.
    // FIXME: Many changes that affect composition node do not go through didChangeSelection(). We need to do something when DOM manipulation affects the composition, because otherwise input method's idea about it will be different from Editor's.
    // FIXME: We can't cancel composition when selection changes to NoSelection, but we probably should.
    Ref editor = frame->editor();
    if (editor->hasComposition() && !frame->editor().ignoreSelectionChanges() && !frame->selection().isNone()) {
        editor->cancelComposition();
        if (RefPtr document = frame->document())
            discardedComposition(*document);
        return;
    }
#endif // HAVE(TOUCH_BAR)

    scheduleFullEditorStateUpdate();
}

void WebPage::resetFocusedElementForFrame(WebFrame* frame)
{
#if PLATFORM(GTK) || PLATFORM(WPE)
    if (frame->isMainFrame() || corePage()->focusController().focusedOrMainFrame() == frame->coreLocalFrame())
        m_page->editorClient().setInputMethodState(nullptr);
#endif

    if (!m_focusedElement)
        return;

    if (frame->isMainFrame() || m_focusedElement->document().frame() == frame->coreLocalFrame()) {
#if PLATFORM(IOS_FAMILY)
        m_pendingFocusedElementUpdate = std::nullopt;
        m_sendAutocorrectionContextAfterFocusingElement = false;
        send(Messages::WebPageProxy::ElementDidBlur());
#elif PLATFORM(MAC)
        send(Messages::WebPageProxy::SetFocusedElementInputType(InputType::None));
#endif
        m_focusedElement = nullptr;
    }
}

void WebPage::elementDidRefocus(Element& element, const FocusOptions& options)
{
    elementDidFocus(element, options);

    if (!m_userIsInteracting)
        return;

#if PLATFORM(IOS_FAMILY)
    if (m_pendingFocusedElementUpdate)
        return;
#endif

    scheduleFullEditorStateUpdate();
}

bool WebPage::shouldDispatchUpdateAfterFocusingElement(const Element& element) const
{
    if (m_focusedElement == &element || m_recentlyBlurredElement == &element) {
#if PLATFORM(IOS_FAMILY)
        return !m_isShowingInputViewForFocusedElement;
#else
        return false;
#endif
    }
    return true;
}

static bool isTextFormControlOrEditableContent(const WebCore::Element& element)
{
    return is<HTMLTextFormControlElement>(element) || element.hasEditableStyle();
}

InputType WebPage::inputTypeForElement(const WebCore::Element& element)
{
    if (is<HTMLSelectElement>(element))
        return InputType::Select;

    if (is<HTMLTextAreaElement>(element))
        return InputType::TextArea;

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->isPasswordField())
            return InputType::Password;

        if (input->isSearchField())
            return InputType::Search;

        if (input->isEmailField())
            return InputType::Email;

        if (input->isTelephoneField())
            return InputType::Phone;

        if (input->isNumberField()) {
            auto pattern = input->attributeWithoutSynchronization(HTMLNames::patternAttr);
            return pattern == "\\d*"_s || pattern == "[0-9]*"_s ? InputType::NumberPad : InputType::Number;
        }

        if (input->isDateTimeLocalField())
            return InputType::DateTimeLocal;

        if (input->isDateField())
            return InputType::Date;

        if (input->isTimeField())
            return InputType::Time;

        if (input->isWeekField())
            return InputType::Week;

        if (input->isMonthField())
            return InputType::Month;

        if (input->isURLField())
            return InputType::URL;

        if (input->isColorControl())
            return InputType::Color;

        if (input->isText()) {
            auto pattern = input->attributeWithoutSynchronization(HTMLNames::patternAttr);
            if (pattern == "\\d*"_s || pattern == "[0-9]*"_s)
                return InputType::NumberPad;

            RefPtr form = input->form();
            bool hasFormAction = form && !form->getURLAttribute(HTMLNames::actionAttr).isEmpty();
            if (hasFormAction && (input->getNameAttribute().contains("search"_s) || input->getIdAttribute().contains("search"_s) || input->attributeWithoutSynchronization(HTMLNames::titleAttr).contains("search"_s)))
                return InputType::Search;

            return InputType::Text;
        }
        return InputType::None;
    }

    if (element.hasEditableStyle())
        return InputType::ContentEditable;

    return InputType::None;
}

#if PLATFORM(IOS_FAMILY) && ENABLE(FULLSCREEN_API)
static bool shouldExitFullscreenAfterFocusingElement(const WebCore::Element& element)
{
    if (!protect(protect(element.document())->fullscreen())->isFullscreen())
        return false;

    if (RefPtr input = dynamicDowncast<const HTMLInputElement>(element))
        return input->isTextField();

    return is<HTMLTextAreaElement>(element) || element.hasEditableStyle();
}
#endif

void WebPage::elementDidFocus(Element& element, const FocusOptions& options)
{
#if PLATFORM(IOS_FAMILY)
    m_updateFocusedElementInformationTimer.stop();
#endif

    if (!shouldDispatchUpdateAfterFocusingElement(element)) {
        updateInputContextAfterBlurringAndRefocusingElementIfNeeded(element);
        m_focusedElement = element;
        m_recentlyBlurredElement = nullptr;
        return;
    }

    if (is<HTMLSelectElement>(element) || isTextFormControlOrEditableContent(element)) {
#if PLATFORM(IOS_FAMILY)
        bool isChangingFocusedElement = m_focusedElement != &element;
#endif
        m_focusedElement = element;
        m_hasPendingInputContextUpdateAfterBlurringAndRefocusingElement = false;

#if PLATFORM(IOS_FAMILY)

#if ENABLE(FULLSCREEN_API)
    if (shouldExitFullscreenAfterFocusingElement(element))
        protect(protect(element.document())->fullscreen())->fullyExitFullscreen();
#endif
        if (isChangingFocusedElement && (m_userIsInteracting || m_keyboardIsAttached))
            m_sendAutocorrectionContextAfterFocusingElement = true;

        RefPtr<API::Object> userData;
        m_formClient->willBeginInputSession(this, &element, protect(WebFrame::fromCoreFrame(*protect(element.document().frame()))).get(), m_userIsInteracting, userData);

        if (!userData) {
            auto userInfo = element.userInfo();
            if (!userInfo.isNull()) {
                if (auto data = JSON::Value::parseJSON(element.userInfo()))
                    userData = userDataFromJSONData(*data);
            }
        }
        m_pendingFocusedElementUpdate = PendingFocusedElementUpdate {
            .element = element,
            .options = options,
            .userIsInteracting = m_userIsInteracting,
            .recentlyBlurredElementSnapshot = m_recentlyBlurredElement,
            .activityStateChanges = m_lastActivityStateChanges,
            .userData = WTF::move(userData),
        };
        if (RefPtr formControlElement = dynamicDowncast<HTMLFormControlElement>(element))
            m_pendingFocusedElementUpdate->isFocusingWithValidationMessage = formControlElement->isFocusingWithValidationMessage();
        scheduleFullEditorStateUpdate();
#elif PLATFORM(MAC)
        // FIXME: This can be unified with the iOS code above by bringing ElementDidFocus to macOS.
        // This also doesn't take other noneditable controls into account, such as input type color.
        send(Messages::WebPageProxy::SetFocusedElementInputType(inputTypeForElement(element)));
#endif
        m_recentlyBlurredElement = nullptr;
    }
}

void WebPage::elementDidBlur(WebCore::Element& element)
{
    if (m_focusedElement == &element) {
#if PLATFORM(IOS_FAMILY)
        m_pendingFocusedElementUpdate = std::nullopt;
#endif
        m_recentlyBlurredElement = WTF::move(m_focusedElement);
        callOnMainRunLoop([protectedThis = Ref { *this }] {
            if (protectedThis->m_recentlyBlurredElement) {
#if PLATFORM(IOS_FAMILY)
                protectedThis->send(Messages::WebPageProxy::ElementDidBlur());
#elif PLATFORM(MAC)
                protectedThis->send(Messages::WebPageProxy::SetFocusedElementInputType(InputType::None));
#elif PLATFORM(GTK) || PLATFORM(WPE)
                RefPtr blurredElement = protectedThis->m_recentlyBlurredElement;
                protectedThis->resetInputMethodStateAfterBlur(*blurredElement);
#endif
            }
            protectedThis->m_recentlyBlurredElement = nullptr;
        });
        m_hasPendingInputContextUpdateAfterBlurringAndRefocusingElement = false;
#if PLATFORM(IOS_FAMILY)
        m_sendAutocorrectionContextAfterFocusingElement = false;
#endif
    }
}

void WebPage::focusedElementDidChangeInputMode(WebCore::Element& element, WebCore::InputMode mode)
{
    if (m_focusedElement != &element)
        return;

#if PLATFORM(IOS_FAMILY)
    ASSERT(is<HTMLElement>(element));
    ASSERT(downcast<HTMLElement>(element).canonicalInputMode() == mode);

    if (!isTextFormControlOrEditableContent(element))
        return;

    send(Messages::WebPageProxy::FocusedElementDidChangeInputMode(mode));
#elif PLATFORM(GTK) || PLATFORM(WPE)
    UNUSED_PARAM(mode);
    setInputMethodState(&element);
#else
    UNUSED_PARAM(mode);
#endif
}

#if PLATFORM(IOS_FAMILY)
void WebPage::focusedSelectElementDidChangeOptions(const WebCore::HTMLSelectElement& element)
{
    if (m_focusedElement != &element)
        return;

    m_updateFocusedElementInformationTimer.restart();
}
#endif

void WebPage::didUpdateComposition()
{
    sendEditorStateUpdate();
}

void WebPage::didEndUserTriggeredSelectionChanges()
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (!frame->editor().ignoreSelectionChanges())
        sendEditorStateUpdate();
}

void WebPage::discardedComposition(const Document& document)
{
    send(Messages::WebPageProxy::CompositionWasCanceled());
    if (document.renderTreeState() != Document::RenderTreeState::Built)
        return;

    sendEditorStateUpdate();
}

void WebPage::canceledComposition()
{
    send(Messages::WebPageProxy::CompositionWasCanceled());
    sendEditorStateUpdate();
}

void WebPage::navigateServiceWorkerClient(ScriptExecutionContextIdentifier documentIdentifier, const URL& url, CompletionHandler<void(WebCore::ScheduleLocationChangeResult)>&& callback)
{
    RefPtr document = Document::allDocumentsMap().get(documentIdentifier);
    if (!document) {
        callback(WebCore::ScheduleLocationChangeResult::Stopped);
        return;
    }
    document->navigateFromServiceWorker(url, WTF::move(callback));
}

void WebPage::setAlwaysShowsHorizontalScroller(bool alwaysShowsHorizontalScroller)
{
    if (alwaysShowsHorizontalScroller == m_alwaysShowsHorizontalScroller)
        return;

    m_alwaysShowsHorizontalScroller = alwaysShowsHorizontalScroller;

    RefPtr view = localMainFrameView();
    if (!view)
        return;

    if (!alwaysShowsHorizontalScroller)
        view->setHorizontalScrollbarLock(false);
    view->setHorizontalScrollbarMode(alwaysShowsHorizontalScroller ? ScrollbarMode::AlwaysOn : m_mainFrameIsScrollable ? ScrollbarMode::Auto : ScrollbarMode::AlwaysOff, alwaysShowsHorizontalScroller || !m_mainFrameIsScrollable);
}

void WebPage::setAlwaysShowsVerticalScroller(bool alwaysShowsVerticalScroller)
{
    if (alwaysShowsVerticalScroller == m_alwaysShowsVerticalScroller)
        return;

    m_alwaysShowsVerticalScroller = alwaysShowsVerticalScroller;

    RefPtr view = localMainFrameView();
    if (!view)
        return;

    if (!alwaysShowsVerticalScroller)
        view->setVerticalScrollbarLock(false);
    view->setVerticalScrollbarMode(alwaysShowsVerticalScroller ? ScrollbarMode::AlwaysOn : m_mainFrameIsScrollable ? ScrollbarMode::Auto : ScrollbarMode::AlwaysOff, alwaysShowsVerticalScroller || !m_mainFrameIsScrollable);
}

void WebPage::setMinimumSizeForAutoLayout(const IntSize& size)
{
    if (m_minimumSizeForAutoLayout == size)
        return;

    m_minimumSizeForAutoLayout = size;

    RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(corePage()->mainFrame());
    if (!localMainFrame)
        return;

    RefPtr view = localMainFrame->view();
    if (size.width() <= 0) {
        view->enableFixedWidthAutoSizeMode(false, { });
        return;
    }

    view->enableFixedWidthAutoSizeMode(true, { size.width(), std::max(size.height(), 1) });
}

void WebPage::setSizeToContentAutoSizeMaximumSize(const IntSize& size)
{
    if (m_sizeToContentAutoSizeMaximumSize == size)
        return;

    m_sizeToContentAutoSizeMaximumSize = size;

    RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(corePage()->mainFrame());
    if (!localMainFrame)
        return;

    RefPtr view = localMainFrame->view();
    if (size.width() <= 0 || size.height() <= 0) {
        view->enableSizeToContentAutoSizeMode(false, { });
        return;
    }

    view->enableSizeToContentAutoSizeMode(true, size);
}

void WebPage::setAutoSizingShouldExpandToViewHeight(bool shouldExpand)
{
    if (m_autoSizingShouldExpandToViewHeight == shouldExpand)
        return;

    m_autoSizingShouldExpandToViewHeight = shouldExpand;

    if (RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(corePage()->mainFrame()))
        protect(localMainFrame->view())->setAutoSizeFixedMinimumHeight(shouldExpand ? m_viewSize.height() : 0);
}

void WebPage::setViewportSizeForCSSViewportUnits(std::optional<WebCore::FloatSize> viewportSize)
{
    if (m_viewportSizeForCSSViewportUnits == viewportSize)
        return;

    m_viewportSizeForCSSViewportUnits = viewportSize;
    if (m_viewportSizeForCSSViewportUnits) {
        if (RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(corePage()->mainFrame()))
            protect(localMainFrame->view())->setSizeForCSSDefaultViewportUnits(*m_viewportSizeForCSSViewportUnits);
    }
}

void WebPage::setViewportSegments(const WebCore::ViewportSegments& segments)
{
    if (RefPtr page = corePage())
        page->setViewportSegments(segments);
}

bool WebPage::isIOSurfaceLosslessCompressionEnabled() const
{
    return m_page->settings().iOSurfaceLosslessCompressionEnabled();
}

bool WebPage::isSmartInsertDeleteEnabled()
{
    return m_page->settings().smartInsertDeleteEnabled();
}

void WebPage::setSmartInsertDeleteEnabled(bool enabled)
{
    if (m_page->settings().smartInsertDeleteEnabled() != enabled) {
        m_page->settings().setSmartInsertDeleteEnabled(enabled);
        setSelectTrailingWhitespaceEnabled(!enabled);
    }
}

bool WebPage::isSelectTrailingWhitespaceEnabled() const
{
    return m_page->settings().selectTrailingWhitespaceEnabled();
}

void WebPage::setSelectTrailingWhitespaceEnabled(bool enabled)
{
    if (m_page->settings().selectTrailingWhitespaceEnabled() != enabled) {
        m_page->settings().setSelectTrailingWhitespaceEnabled(enabled);
        setSmartInsertDeleteEnabled(!enabled);
    }
}

bool WebPage::canShowResponse(const WebCore::ResourceResponse& response) const
{
    return canShowMIMEType(response.mimeType(), [&](auto& mimeType, auto allowedPlugins) {
        return protect(protect(corePage())->pluginData())->supportsWebVisibleMimeTypeForURL(mimeType, allowedPlugins, response.url());
    });
}

bool WebPage::canShowMIMEType(const String& mimeType) const
{
    return canShowMIMEType(mimeType, [&](auto& mimeType, auto allowedPlugins) {
        return protect(protect(corePage())->pluginData())->supportsWebVisibleMimeType(mimeType, allowedPlugins);
    });
}

bool WebPage::canShowMIMEType(const String& mimeType, NOESCAPE const Function<bool(const String&, PluginData::AllowedPluginTypes)>& pluginsSupport) const
{
    if (MIMETypeRegistry::canShowMIMEType(mimeType))
        return true;

    if (!mimeType.isNull() && m_mimeTypesWithCustomContentProviders.contains(mimeType))
        return true;

    // We can use application plugins even if plugins aren't enabled.
    if (pluginsSupport(mimeType, PluginData::OnlyApplicationPlugins))
        return true;

#if ENABLE(PDFJS)
    if (m_page->settings().pdfJSViewerEnabled() && MIMETypeRegistry::isPDFMIMEType(mimeType))
        return true;
#endif

    return false;
}

void WebPage::addTextCheckingRequest(TextCheckerRequestID requestID, Ref<TextCheckingRequest>&& request)
{
    m_pendingTextCheckingRequestMap.add(requestID, WTF::move(request));
}

void WebPage::didFinishCheckingText(TextCheckerRequestID requestID, const Vector<TextCheckingResult>& result)
{
    RefPtr<TextCheckingRequest> request = m_pendingTextCheckingRequestMap.take(requestID);
    if (!request)
        return;

    request->didSucceed(result);
}

void WebPage::didCancelCheckingText(TextCheckerRequestID requestID)
{
    RefPtr<TextCheckingRequest> request = m_pendingTextCheckingRequestMap.take(requestID);
    if (!request)
        return;

    request->didCancel();
}

void WebPage::willReplaceMultipartContent(const WebFrame& frame)
{
#if PLATFORM(IOS_FAMILY)
    if (!frame.isMainFrame())
        return;

    m_previousExposedContentRect = protect(drawingArea())->exposedContentRect();
#endif
}

void WebPage::didReplaceMultipartContent(const WebFrame& frame)
{
#if PLATFORM(IOS_FAMILY)
    if (!frame.isMainFrame())
        return;

    // Restore the previous exposed content rect so that it remains fixed when replacing content
    // from multipart/x-mixed-replace streams.
    protect(drawingArea())->setExposedContentRect(m_previousExposedContentRect);
#endif
}

#if ENABLE(META_VIEWPORT)
static void setCanIgnoreViewportArgumentsToAvoidExcessiveZoomIfNeeded(ViewportConfiguration& configuration, LocalFrame* frame, bool shouldIgnoreMetaViewport)
{
    if (RefPtr document = frame ? frame->document() : nullptr; document && document->quirks().shouldIgnoreViewportArgumentsToAvoidExcessiveZoom())
        configuration.setCanIgnoreViewportArgumentsToAvoidExcessiveZoom(shouldIgnoreMetaViewport);
}

static void setCanIgnoreViewportArgumentsToAvoidEnlargedViewIfNeeded(ViewportConfiguration& configuration, LocalFrame* frame)
{
    if (RefPtr document = frame ? frame->document() : nullptr; document && document->quirks().shouldIgnoreViewportArgumentsToAvoidEnlargedView())
        configuration.setCanIgnoreViewportArgumentsToAvoidEnlargedView(true);
}

static void setUseDynamicViewportUnitsAsDefaultIfNeeded(LocalFrame* frame)
{
    if (RefPtr document = frame ? frame->document() : nullptr; document && document->quirks().shouldUseDynamicViewportUnitsAsDefault()) {
        if (RefPtr view = frame->view())
            view->setShouldUseDynamicViewportUnitsAsDefault(true);
    }
}
#endif

void WebPage::didCommitLoad(WebFrame* frame)
{
#if ENABLE(UI_SIDE_COMPOSITING)
    // Lets updateVisibleContentRects() throw away visible rect updates the UI process queued before this
    // navigation. With UI-side compositing off at runtime there are no transactions, but there are no visible
    // rect updates to throw away either.
    if (RefPtr remoteLayerTreeDrawingArea = dynamicDowncast<RemoteLayerTreeDrawingArea>(protect(drawingArea())))
        frame->setFirstLayerTreeTransactionIDAfterDidCommitLoad(remoteLayerTreeDrawingArea->nextTransactionID());
#endif
#if ENABLE(TWO_PHASE_CLICKS)
    cancelPotentialTapInFrame(*frame);
#endif

    resetFocusedElementForFrame(frame);

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    dismissVolumetricScenesForDetachedElements();
#endif

    if (frame->isMainFrame())
        m_textManipulationIncludesSubframes = false;
    else if (m_textManipulationIncludesSubframes)
        startTextManipulationForFrame(*protect(frame->coreLocalFrame()));

#if ENABLE(PDF_PLUGIN)
    if (RefPtr coreFrame = frame->coreLocalFrame()) {
        for (RefPtr<Frame> descendant = coreFrame; descendant; descendant = descendant->tree().traverseNext(coreFrame.get())) {
            RefPtr localDescendant = dynamicDowncast<LocalFrame>(*descendant);
            if (localDescendant && frameHasPDFPlugin(*localDescendant))
                send(Messages::WebPageProxy::SetFrameHasPDFPlugin(localDescendant->frameID(), true));
        }
    }
#endif

    if (!frame->isRootFrame())
        return;

#if ENABLE(VIEWPORT_RESIZING)
    m_lastShrinkToFitLayoutWidth = 0;
#endif

    if (RefPtr drawingArea = m_drawingArea)
        drawingArea->sendEnterAcceleratedCompositingModeIfNeeded();

    ASSERT(!frame->coreLocalFrame()->loader().stateMachine().creatingInitialEmptyDocument());
    unfreezeLayerTree(LayerTreeFreezeReason::ProcessSwap);

#if ENABLE(IMAGE_ANALYSIS)
    for (auto& [element, completionHandlers] : borrow(m_elementsPendingTextRecognition).get()) {
        for (auto& completionHandler : borrow(completionHandlers))
            completionHandler({ });
    }
    m_elementsPendingTextRecognition.clear();
#endif

    if (frame->isMainFrame())
        clearLoadedSubresourceDomains();

    // If previous URL is invalid, then it's not a real page that's being navigated away from.
    // Most likely, this is actually the first load to be committed in this page.
    if (frame->coreLocalFrame()->loader().previousURL().isValid())
        reportUsedFeatures();

    // Only restore the scale factor for standard frame loads (of the main frame).
    if (frame->isMainFrame() && frame->coreLocalFrame()->loader().loadType() == FrameLoadType::Standard) {
        RefPtr page = frame->coreLocalFrame()->page();

#if PLATFORM(MAC)
        // As a very special case, we disable non-default layout modes in WKView for main-frame PluginDocuments.
        // Ideally we would only worry about this in WKView or the WKViewLayoutStrategies, but if we allow
        // a round-trip to the UI process, you'll see the wrong scale temporarily. So, we reset it here, and then
        // again later from the UI process.
        if (frame->coreLocalFrame()->document()->isPluginDocument()) {
            scaleView(1);
            setUseFixedLayout(false);
        }
#endif

        if (page && page->pageScaleFactor() != 1)
            scalePage(1, IntPoint());
    }

    // This timer can race with loading and clobber the scroll position saved on the current history item.
    m_pageScrolledHysteresis.cancel();

    m_didUpdateRenderingAfterCommittingLoad = false;

#if ENABLE(UI_SIDE_COMPOSITING)
    m_hasReceivedVisibleContentRectsAfterDidCommitLoad = false;
    m_scaleWasSetByUIProcess = false;
    m_internals->lastTransactionIDWithScaleChange = frame->firstLayerTreeTransactionIDAfterDidCommitLoad();
    m_internals->lastLayerTreeTransactionIdAndPageScaleBeforeScalingPage = std::nullopt;
#endif

#if PLATFORM(IOS_FAMILY)
    if (auto scope = std::exchange(m_ignoreSelectionChangeScopeForDictation, nullptr))
        scope->invalidate();
    m_sendAutocorrectionContextAfterFocusingElement = false;
    m_hasRestoredExposedContentRectAfterDidCommitLoad = false;
    m_userHasChangedPageScaleFactor = false;
    m_previousViewportConfigurationMinimumScale = { };
    m_estimatedLatency = Seconds(1.0 / 60);
    m_shouldRevealCurrentSelectionAfterInsertion = true;
    m_lastSelectedReplacementRange = { };
    m_bidiSelectionFlippingState = BidiSelectionFlippingState::NotFlipping;

    invokePendingSyntheticClickCallback(SyntheticClickResult::PageInvalid);

#if ENABLE(IOS_TOUCH_EVENTS)
    auto queuedEvents = makeUniqueRef<EventDispatcher::TouchEventQueue>();
    WebProcess::singleton().eventDispatcher().takeQueuedTouchEventsForPage(*this, queuedEvents);
    cancelAsynchronousTouchEvents(WTF::move(queuedEvents));
#endif
    m_lastTouchLocationBeforeTap = { };
    m_hasAnyActiveTouchPoints = false;
    m_activeTextInteractionSources = { };
#endif // PLATFORM(IOS_FAMILY)

    RefPtr coreFrame = frame->coreLocalFrame();
#if ENABLE(META_VIEWPORT)
    if (frame->isMainFrame()) {
        m_isMobileDoctype = false;
        resetViewportDefaultConfiguration(frame);

        bool viewportChanged = false;

        setCanIgnoreViewportArgumentsToAvoidExcessiveZoomIfNeeded(m_viewportConfiguration, coreFrame.get(), shouldIgnoreMetaViewport());
        setCanIgnoreViewportArgumentsToAvoidEnlargedViewIfNeeded(m_viewportConfiguration, coreFrame.get());
        setUseDynamicViewportUnitsAsDefaultIfNeeded(coreFrame.get());

        m_viewportConfiguration.setPrefersHorizontalScrollingBelowDesktopViewportWidths(shouldEnableViewportBehaviorsForResizableWindows());

        LOG_WITH_STREAM(VisibleRects, stream << "WebPage " << m_identifier.toUInt64() << " didCommitLoad setting content size to " << coreFrame->view()->contentsSize());
        if (m_viewportConfiguration.setContentsSize(protect(coreFrame->view())->contentsSize()))
            viewportChanged = true;

        if (m_viewportConfiguration.setViewportArguments(protect(coreFrame->document())->viewportArguments()))
            viewportChanged = true;

        if (m_viewportConfiguration.setIsKnownToLayOutWiderThanViewport(false))
            viewportChanged = true;

        if (viewportChanged)
            viewportConfigurationChanged();

        protect(m_page)->setViewportScaleLimits(m_viewportConfiguration.scaleLimits());
    }
#endif // ENABLE(META_VIEWPORT)

    m_textAutoSizingAdjustmentTimer.stop();

#if USE(OS_STATE)
    m_loadCommitTime = WallTime::now();
#endif

#if PLATFORM(IOS_FAMILY)
    m_updateLayoutViewportHeightExpansionTimer.stop();
    m_shouldRescheduleLayoutViewportHeightExpansionTimer = false;
#endif
    removeReasonsToDisallowLayoutViewportHeightExpansion(m_disallowLayoutViewportHeightExpansionReasons);

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    if (coreFrame->isMainFrame() && !usesEphemeralSession()) {
        if (RefPtr loader = coreFrame->document()->loader(); loader
            && loader->advancedPrivacyProtections().contains(AdvancedPrivacyProtections::BaselineProtections))
            WEBPAGE_RELEASE_LOG(AdvancedPrivacyProtections, "didCommitLoad: advanced privacy protections enabled in non-ephemeral session");
    }
#endif

    themeColorChanged();

    m_lastNodeBeforeWritingSuggestions = { };

    WebProcess::singleton().updateActivePages(m_processDisplayName);

    updateMainFrameScrollOffsetPinning();

    updateMockAccessibilityElementAfterCommittingLoad();

#if ENABLE(IMAGE_ANALYSIS)
    m_elementsToExcludeFromRemoveBackground.clear();
#endif

#if USE(UICONTEXTMENU)
    m_hasActiveContextMenuInteraction = false;
#endif

    m_needsFixedContainerEdgesUpdate = true;

    flushDeferredDidReceiveMouseEvent();

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    exitImmersive([] { });
#endif

    if (frame && frame->isMainFrame())
        m_networkResourceRequestIdentifiersForPageLoadTiming.clear();
}

void WebPage::didFinishDocumentLoad(WebFrame& frame)
{
    if (!frame.isMainFrame())
        return;

#if ENABLE(VIEWPORT_RESIZING)
    shrinkToFitContent(ZoomToInitialScale::Yes);
#endif
}

void WebPage::didFinishLoad(WebFrame& frame)
{
    if (!frame.isMainFrame())
        return;

    WebProcess::singleton().sendPrewarmInformation(frame.url());

#if ENABLE(VIEWPORT_RESIZING)
    shrinkToFitContent(ZoomToInitialScale::Yes);
#endif
}

void WebPage::didSameDocumentNavigationForFrame(WebFrame& frame)
{
    RefPtr<API::Object> userData;

    auto navigationID = frame.coreLocalFrame()->loader().documentLoader()->navigationID();

    if (frame.isMainFrame())
        m_pendingNavigationID = std::nullopt;

    // Notify the bundle client.
    injectedBundleLoaderClient().didSameDocumentNavigationForFrame(*this, frame, SameDocumentNavigationType::AnchorNavigation, userData);

    // Notify the UIProcess.
    send(Messages::WebPageProxy::DidSameDocumentNavigationForFrame(frame.frameID(), navigationID, SameDocumentNavigationType::AnchorNavigation, protect(frame.coreLocalFrame()->document())->url(), UserData(WebProcess::singleton().transformObjectsToHandles(userData.get()).get())));

#if ENABLE(PDF_PLUGIN)
    for (Ref pluginView : m_pluginViews)
        pluginView->didSameDocumentNavigationForFrame(frame);
#endif
}

void WebPage::didNavigateWithinPageForFrame(WebFrame& frame)
{
    if (frame.isMainFrame())
        m_pendingNavigationID = std::nullopt;
}

void WebPage::testProcessIncomingSyncMessagesWhenWaitingForSyncReply(CompletionHandler<void(bool)>&& reply)
{
    RELEASE_ASSERT(IPC::UnboundedSynchronousIPCScope::hasOngoingUnboundedSyncIPC());
    reply(true);
}

std::optional<SimpleRange> WebPage::currentSelectionAsRange()
{
    RefPtr frame = frameWithSelection(protect(m_page));
    if (!frame)
        return std::nullopt;

    return frame->selection().selection().toNormalizedRange();
}

void WebPage::reportUsedFeatures()
{
    Vector<String> namedFeatures;
    m_loaderClient->featuresUsedInPage(*this, namedFeatures);
}

void WebPage::sendEditorStateUpdate()
{
    m_needsEditorStateVisualDataUpdate = true;
    m_pendingEditorStateUpdateIsForSelectionGeometry = false;

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->editor().ignoreSelectionChanges() || !frame->document() || frame->document()->renderTreeState() != Document::RenderTreeState::Built)
        return;

    m_pendingEditorStateUpdateStatus = PendingEditorStateUpdateStatus::NotScheduled;

    // If we immediately dispatch an EditorState update to the UI process, layout may not be up to date yet.
    // If that is the case, just send what we have (i.e. don't include post-layout data) and wait until the
    // next layer tree commit to compute and send the complete EditorState over.
    auto state = editorState();
    send(Messages::WebPageProxy::EditorStateChanged(state));
    if (!state.hasPostLayoutData() && !shouldAvoidComputingPostLayoutDataForEditorState())
        scheduleFullEditorStateUpdate();
}

void WebPage::scheduleFullEditorStateUpdate()
{
    m_needsEditorStateVisualDataUpdate = true;
    m_pendingEditorStateUpdateIsForSelectionGeometry = false;

    if (hasPendingEditorStateUpdate()) {
        if (m_isChangingSelectionForAccessibility)
            m_pendingEditorStateUpdateStatus = PendingEditorStateUpdateStatus::ScheduledDuringAccessibilitySelectionChange;
        return;
    }

    if (m_isChangingSelectionForAccessibility)
        m_pendingEditorStateUpdateStatus = PendingEditorStateUpdateStatus::ScheduledDuringAccessibilitySelectionChange;
    else
        m_pendingEditorStateUpdateStatus = PendingEditorStateUpdateStatus::Scheduled;

    protect(corePage())->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
}

void WebPage::loadAndDecodeImage(WebCore::ResourceRequest&& request, std::optional<WebCore::FloatSize> sizeConstraint, uint64_t maximumBytesFromNetwork, CompletionHandler<void(std::expected<Ref<WebCore::ShareableBitmap>, WebCore::ResourceError>&&)>&& completionHandler)
{
    auto url = request.url();
    RefPtr page = corePage();
    if (!page)
        return completionHandler(makeUnexpected(decodeError(url)));

    request.setFirstPartyForCookies(page->mainFrameURL());
    protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::LoadImageForDecoding(WTF::move(request), m_webPageProxyIdentifier, maximumBytesFromNetwork), [completionHandler = WTF::move(completionHandler), sizeConstraint, url] (std::expected<Ref<WebCore::FragmentedSharedBuffer>, WebCore::ResourceError>&& result) mutable {
        if (!result)
            return completionHandler(makeUnexpected(WTF::move(result.error())));

        RefPtr nativeImage = NativeImage::create(protect(*result).get());
        if (!nativeImage)
            return completionHandler(makeUnexpected(decodeError(url)));

        FloatSize sourceSize = nativeImage->size();
        FloatSize destinationSize = sourceSize;
        if (sizeConstraint)
            destinationSize = largestRectWithAspectRatioInsideRect(sourceSize.aspectRatio(), FloatRect({ }, sizeConstraint->shrunkTo(sourceSize))).size();

        IntSize roundedDestinationSize = flooredIntSize(destinationSize);
        auto sourceColorSpace = nativeImage->colorSpace();
        auto destinationColorSpace = sourceColorSpace.supportsOutput() ? sourceColorSpace : ColorSpace::SRGB();
        auto bitmap = ShareableBitmap::create({ roundedDestinationSize, destinationColorSpace });
        if (!bitmap)
            return completionHandler(makeUnexpected<ResourceError>({ }));

        auto context = bitmap->createGraphicsContext();
        if (!context)
            return completionHandler(makeUnexpected<ResourceError>({ }));

        context->setImageInterpolationQuality(WebCore::InterpolationQuality::High);
        context->drawNativeImage(*nativeImage, FloatRect({ }, roundedDestinationSize), FloatRect({ }, sourceSize), { CompositeOperator::Copy });

        completionHandler(bitmap.releaseNonNull());
    });
}

#if PLATFORM(MAC) || PLATFORM(WPE) || PLATFORM(GTK)
void WebPage::flushPendingThemeColorChange()
{
    if (!m_pendingThemeColorChange)
        return;

    m_pendingThemeColorChange = false;

    send(Messages::WebPageProxy::ThemeColorChanged(protect(corePage())->themeColor()));
}
#endif

#if __has_include(<WebKitAdditions/WebPageAdditionsImpl.cpp>)
#include <WebKitAdditions/WebPageAdditionsImpl.cpp>
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
void WebPage::allowImmersiveElement(CompletionHandler<void(bool)>&& completion)
{
    sendWithAsyncReply(Messages::WebPageProxy::AllowImmersiveElement(), WTF::move(completion));
}

static std::optional<ImmersiveElementDetails> immersiveElementDetails(ImmersiveElement& element)
{
    Ref htmlElement = element.asHTMLElement();
    if (RefPtr modelElement = dynamicDowncast<HTMLModelElement>(htmlElement)) {
        auto contextID = modelElement->immersiveContextID();
        if (!contextID)
            return std::nullopt;

        return ImmersiveElementDetails { *contextID };
    }

#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(htmlElement)) {
        CheckedPtr renderImage = dynamicDowncast<RenderImage>(imageElement->renderer());
        if (!renderImage)
            return std::nullopt;

        RefPtr bitmap = renderImage->createShareableBitmapForFullScreen();
        if (!bitmap)
            return std::nullopt;

        auto imageHandle = bitmap->createReadOnlyHandle();
        if (!imageHandle)
            return std::nullopt;

        RefPtr image = imageElement->image();
        return ImmersiveElementDetails { ImmersiveImageDetails { WTF::move(*imageHandle), image ? image->focalLengthIn35mm() : std::nullopt } };
    }
#endif

    return std::nullopt;
}

void WebPage::presentImmersiveElement(ImmersiveElement& element, CompletionHandler<void(bool)>&& completion)
{
    auto details = immersiveElementDetails(element);
    if (!details)
        return completion(false);

    sendWithAsyncReply(Messages::WebPageProxy::PresentImmersiveElement(WTF::move(*details)), WTF::move(completion));
}

void WebPage::dismissImmersiveElement(CompletionHandler<void()>&& completion)
{
    sendWithAsyncReply(Messages::WebPageProxy::DismissImmersiveElement(), WTF::move(completion));
}

void WebPage::exitImmersive(CompletionHandler<void()>&& completion)
{
    RefPtr localTopDocument = this->localTopDocument();
    if (RefPtr protectedImmersive = localTopDocument ? localTopDocument->immersiveIfExists() : nullptr)
        protectedImmersive->exitImmersiveIfNeeded(WTF::move(completion));
    else
        completion();
}

bool WebPage::allowsImmersiveEnvironments() const
{
    return m_allowsImmersiveEnvironments;
}
#endif

void WebPage::flushPendingEditorStateUpdate()
{
    if (!hasPendingEditorStateUpdate())
        return;

    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return;

    if (frame->editor().ignoreSelectionChanges())
        return;

    sendEditorStateUpdate();
}

void WebPage::updateWebsitePolicies(WebsitePoliciesData&& websitePolicies)
{
    RefPtr page = m_page;
    if (!page)
        return;

    if (auto* remoteMainFrameClient = m_mainFrame->remoteFrameClient()) {
        remoteMainFrameClient->applyWebsitePolicies(WTF::move(websitePolicies));
        return;
    }

    RefPtr localMainFrame = this->localMainFrame();
    RefPtr documentLoader = localMainFrame ? localMainFrame->loader().documentLoader() : nullptr;
    if (!documentLoader)
        return;

    m_allowsContentJavaScriptFromMostRecentNavigation = websitePolicies.allowsContentJavaScript;
    applyWebsitePoliciesToDocumentLoader(WTF::move(websitePolicies), *documentLoader);

#if ENABLE(VIDEO)
    page->updateMediaElementRateChangeRestrictions();
#endif

#if ENABLE(META_VIEWPORT)
    setCanIgnoreViewportArgumentsToAvoidExcessiveZoomIfNeeded(m_viewportConfiguration, localMainFrame.get(), shouldIgnoreMetaViewport());
    setCanIgnoreViewportArgumentsToAvoidEnlargedViewIfNeeded(m_viewportConfiguration, localMainFrame.get());
#endif
}

WebCore::ScrollPinningBehavior WebPage::scrollPinningBehavior()
{
    return m_internals->scrollPinningBehavior;
}

void WebPage::setScrollPinningBehavior(WebCore::ScrollPinningBehavior pinning)
{
    m_internals->scrollPinningBehavior = pinning;
    if (RefPtr localMainFrame = this->localMainFrame())
        protect(localMainFrame->view())->setScrollPinningBehavior(m_internals->scrollPinningBehavior);
}

void WebPage::setScrollbarOverlayStyle(std::optional<WebCore::ScrollbarOverlayStyle> scrollbarStyle)
{
    m_scrollbarOverlayStyle = scrollbarStyle;

    if (RefPtr page = corePage()) {
        page->forEachLocalFrame([](LocalFrame& frame) {
            if (RefPtr view = frame.view())
                view->recalculateScrollbarOverlayStyle();
        });
    }
}

Ref<DocumentLoader> WebPage::createDocumentLoader(LocalFrame& frame, ResourceRequest&& request, SubstituteData&& substituteData, ResourceRequest&& originalRequest)
{
    auto documentLoader = DocumentLoader::create(WTF::move(request), WTF::move(substituteData), WTF::move(originalRequest));

    documentLoader->setLastNavigationWasAppInitiated(m_lastNavigationWasAppInitiated);

    if (frame.isMainFrame() || m_page->settings().siteIsolationEnabled()) {
        if (m_pendingNavigationID) {
            documentLoader->setNavigationID(*m_pendingNavigationID);
            m_pendingNavigationID = std::nullopt;
            documentLoader->setRedirectResponseFromPreviousProcessForInspector(std::exchange(m_pendingRedirectResponseForInspector, { }));
        }

        if (frame.isMainFrame() && std::exchange(m_internals->pendingContentExtensionsDisabledByReload, false)) {
            documentLoader->setContentExtensionEnablement({ ContentExtensionDefaultEnablement::Disabled, { } });
            documentLoader->setContentExtensionsDisabledByReload(true);
        }

        if (m_internals->pendingWebsitePolicies) {
            m_allowsContentJavaScriptFromMostRecentNavigation = m_internals->pendingWebsitePolicies->allowsContentJavaScript;
            applyWebsitePoliciesToDocumentLoader(*std::exchange(m_internals->pendingWebsitePolicies, std::nullopt), documentLoader);
        }

        if (!frame.isMainFrame())
            documentLoader->setUnpartitionedStorageSite(std::exchange(m_pendingUnpartitionedStorageSite, std::nullopt));
    }

    // Subframes get an assignment without site isolation too, through LoadDataInFrame.
    if (auto agentClusterAssignment = std::exchange(m_pendingAgentClusterAssignment, std::nullopt))
        documentLoader->setAgentClusterAssignment(*agentClusterAssignment);

    return documentLoader;
}

Ref<DocumentLoader> WebPage::createDocumentLoader(LocalFrame& frame, ResourceRequest&& request, SubstituteData&& substituteData)
{
    return createDocumentLoader(frame, WTF::move(request), WTF::move(substituteData), { });
}

void WebPage::updateCachedDocumentLoader(DocumentLoader& documentLoader, LocalFrame& frame)
{
    if (!frame.isMainFrame())
        return;

    if (m_pendingNavigationID) {
        documentLoader.setNavigationID(*m_pendingNavigationID);
        m_pendingNavigationID = std::nullopt;
    }

    if (auto websitePolicies = std::exchange(m_internals->pendingWebsitePolicies, std::nullopt)) {
        m_allowsContentJavaScriptFromMostRecentNavigation = websitePolicies->allowsContentJavaScript;
        applyWebsitePoliciesToDocumentLoader(WTF::move(*websitePolicies), documentLoader);
    }
}

void WebPage::getBytecodeProfile(CompletionHandler<void(const String&)>&& callback)
{
    if (!commonVM().m_perBytecodeProfiler) [[likely]]
        return callback({ });

    String result = commonVM().m_perBytecodeProfiler->toJSON()->toJSONString();
    ASSERT(result.length());
    callback(result);
}

void WebPage::getSamplingProfilerOutput(CompletionHandler<void(const String&)>&& callback)
{
#if ENABLE(SAMPLING_PROFILER)
    RefPtr samplingProfiler = commonVM().samplingProfiler();
    if (!samplingProfiler)
        return callback({ });

    StringPrintStream result;
    samplingProfiler->reportTopFunctions(result);
    samplingProfiler->reportTopBytecodes(result);
    callback(result.toString());
#else
    callback({ });
#endif
}

void WebPage::didChangeScrollOffsetForFrame(LocalFrame& frame)
{
    // If this is called when tearing down a FrameView, the WebCore::Frame's
    // current FrameView will be null.
    if (!frame.view())
        return;

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // When any frame scrolls, the frame's screenPosition (content-origin-based)
    // changes and needs to be recomputed for correct accessibility geometry.
    scheduleAccessibilityFrameGeometryUpdate();
#endif

    if (!frame.isMainFrame())
        return;

    updateMainFrameScrollOffsetPinning();
}

void WebPage::postMessage(const String& messageName, API::Object* messageBody)
{
    send(Messages::WebPageProxy::HandleMessage(messageName, UserData(WebProcess::singleton().transformObjectsToHandles(messageBody))));
}

void WebPage::postMessageIgnoringFullySynchronousMode(const String& messageName, API::Object* messageBody)
{
    send(Messages::WebPageProxy::HandleMessage(messageName, UserData(WebProcess::singleton().transformObjectsToHandles(messageBody))), IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);
}

void WebPage::postSynchronousMessageForTesting(const String& messageName, API::Object* messageBody, RefPtr<API::Object>& returnData)
{
    auto& webProcess = WebProcess::singleton();

    auto sendResult = sendSync(Messages::WebPageProxy::HandleSynchronousMessage(messageName, UserData(webProcess.transformObjectsToHandles(messageBody))), Seconds::infinity(), IPC::SendSyncOption::UseFullySynchronousModeForTesting);
    if (sendResult.succeeded()) {
        auto& [returnUserData] = sendResult.reply();
        returnData = webProcess.transformHandlesToObjects(protect(returnUserData.object()).get());
    } else
        returnData = nullptr;
}

void WebPage::setShouldScaleViewToFitDocument(bool shouldScaleViewToFitDocument)
{
    if (RefPtr drawingArea = m_drawingArea)
        drawingArea->setShouldScaleViewToFitDocument(shouldScaleViewToFitDocument);
}

void WebPage::imageOrMediaDocumentSizeChanged(const IntSize& newSize)
{
    send(Messages::WebPageProxy::ImageOrMediaDocumentSizeChanged(newSize));
}

void WebPage::addUserScript(String&& source, InjectedBundleScriptWorld& world, WebCore::UserContentInjectedFrames injectedFrames, WebCore::UserScriptInjectionTime injectionTime, WebCore::UserContentMatchParentFrame matchParentFrame)
{
    Ref { m_userContentController }->addUserScript(world, makeUniqueRef<WebCore::UserScript>(WTF::move(source), URL(aboutBlankURL()), Vector<String>(), Vector<String>(), injectionTime, injectedFrames, matchParentFrame));
}

void WebPage::addUserStyleSheet(const String& source, WebCore::UserContentInjectedFrames injectedFrames)
{
    WebCore::UserStyleSheet userStyleSheet { source, aboutBlankURL(), Vector<String>(), Vector<String>(), injectedFrames };

    Ref { m_userContentController }->addUserStyleSheet(InjectedBundleScriptWorld::normalWorldSingleton(), WTF::move(userStyleSheet));
}

void WebPage::injectUserStyleSheetsScopedToThisPage()
{
    if (RefPtr page = corePage())
        Ref { m_userContentController }->injectUserStyleSheetsScopedToPage(*page, m_identifier);
}

void WebPage::removeAllUserContent()
{
    Ref { m_userContentController }->removeAllUserContent();
}

void WebPage::updateIntrinsicContentSizeIfNeeded(const WebCore::IntSize& size)
{
    m_pendingIntrinsicContentSize = std::nullopt;
    if (!minimumSizeForAutoLayout().width() && !sizeToContentAutoSizeMaximumSize().width() && !sizeToContentAutoSizeMaximumSize().height())
        return;
    ASSERT(localMainFrameView());
    ASSERT(localMainFrameView()->isFixedWidthAutoSizeEnabled() || localMainFrameView()->isSizeToContentAutoSizeEnabled());
    ASSERT(!localMainFrameView()->needsLayout());
    if (m_lastSentIntrinsicContentSize == size)
        return;
    m_lastSentIntrinsicContentSize = size;
    send(Messages::WebPageProxy::DidChangeIntrinsicContentSize(size));
}

void WebPage::flushPendingIntrinsicContentSizeUpdate()
{
    if (auto pendingSize = std::exchange(m_pendingIntrinsicContentSize, std::nullopt))
        updateIntrinsicContentSizeIfNeeded(*pendingSize);
}

void WebPage::scheduleIntrinsicContentSizeUpdate(const IntSize& size)
{
    if (!minimumSizeForAutoLayout().width() && !sizeToContentAutoSizeMaximumSize().width() && !sizeToContentAutoSizeMaximumSize().height())
        return;
    ASSERT(localMainFrameView());
    ASSERT(localMainFrameView()->isFixedWidthAutoSizeEnabled() || localMainFrameView()->isSizeToContentAutoSizeEnabled());
    ASSERT(!localMainFrameView()->needsLayout());
    m_pendingIntrinsicContentSize = size;
}

void WebPage::dispatchDidReachLayoutMilestone(OptionSet<WebCore::LayoutMilestone> milestones)
{
    RefPtr<API::Object> userData;
    injectedBundleLoaderClient().didReachLayoutMilestone(*this, milestones, userData);

    // Clients should not set userData for this message, and it won't be passed through.
    ASSERT(!userData);

    // The drawing area might want to defer dispatch of didLayout to the UI process.
    if (RefPtr drawingArea = m_drawingArea) {
        static auto paintMilestones = OptionSet<WebCore::LayoutMilestone> { WebCore::LayoutMilestone::DidHitRelevantRepaintedObjectsAreaThreshold, WebCore::LayoutMilestone::DidFirstPaintAfterSuppressedIncrementalRendering, WebCore::LayoutMilestone::DidRenderSignificantAmountOfText, WebCore::LayoutMilestone::DidFirstMeaningfulPaint };
        auto drawingAreaRelatedMilestones = milestones & paintMilestones;
        if (drawingAreaRelatedMilestones && drawingArea->addMilestonesToDispatch(drawingAreaRelatedMilestones))
            milestones.remove(drawingAreaRelatedMilestones);
        if (milestones.isEmpty())
            return;
    }
    if (milestones.contains(WebCore::LayoutMilestone::DidFirstLayout) && localMainFrameView()) {
        // Ensure we never send DidFirstLayout milestone without updating the intrinsic size.
        updateIntrinsicContentSizeIfNeeded(localMainFrameView()->autoSizingIntrinsicContentSize());
    }

    send(Messages::WebPageProxy::DidReachLayoutMilestone(milestones, WallTime::now()));
}

void WebPage::didRestoreScrollPosition()
{
    send(Messages::WebPageProxy::DidRestoreScrollPosition());
}

void WebPage::setUserInterfaceLayoutDirection(uint32_t direction)
{
    m_userInterfaceLayoutDirection = static_cast<WebCore::UserInterfaceLayoutDirection>(direction);
    protect(corePage())->setUserInterfaceLayoutDirection(m_userInterfaceLayoutDirection);
}

#if ENABLE(GAMEPAD)

void WebPage::gamepadActivity(const Vector<std::optional<GamepadData>>& gamepadDatas, EventMakesGamepadsVisible eventVisibilty)
{
    WebGamepadProvider::singleton().gamepadActivity(gamepadDatas, eventVisibilty);
}

void WebPage::gamepadsRecentlyAccessed()
{
    send(Messages::WebPageProxy::GamepadsRecentlyAccessed());
}

#if PLATFORM(VISION)
void WebPage::allowGamepadAccess()
{
    corePage()->allowGamepadAccess();
}
#endif

#endif // ENABLE(GAMEPAD)

#if ENABLE(POINTER_LOCK)
void WebPage::didAcquirePointerLock()
{
    protect(corePage()->pointerLockController())->didAcquirePointerLock();
}

void WebPage::didNotAcquirePointerLock()
{
    protect(corePage()->pointerLockController())->didNotAcquirePointerLock();
}

void WebPage::didLosePointerLock()
{
    protect(corePage()->pointerLockController())->didLosePointerLock();
}
#endif

void WebPage::didGetLoadDecisionForIcon(bool decision, CallbackID loadIdentifier, CompletionHandler<void(const IPC::SharedBufferReference&)>&& completionHandler)
{
    RefPtr localMainFrame = dynamicDowncast<WebCore::LocalFrame>(corePage()->mainFrame());
    if (!localMainFrame)
        return completionHandler({ });
    RefPtr documentLoader = localMainFrame->loader().documentLoader();
    if (!documentLoader)
        return completionHandler({ });

    documentLoader->didGetLoadDecisionForIcon(decision, loadIdentifier.toInteger(), [completionHandler = WTF::move(completionHandler)] (WebCore::FragmentedSharedBuffer* iconData) mutable {
        completionHandler(IPC::SharedBufferReference(RefPtr { iconData }));
    });
}

WebURLSchemeHandlerProxy* WebPage::urlSchemeHandlerForScheme(StringView scheme)
{
    return m_schemeToURLSchemeHandlerProxyMap.get<StringViewHashTranslator>(scheme);
}

void WebPage::stopAllURLSchemeTasks()
{
    HashSet<Ref<WebURLSchemeHandlerProxy>> handlers;
    for (auto& handler : borrow(m_schemeToURLSchemeHandlerProxyMap).values())
        handlers.add(handler);

    for (auto& handler : handlers)
        handler->stopAllTasks();
}

void WebPage::registerURLSchemeHandler(WebURLSchemeHandlerIdentifier handlerIdentifier, const String& scheme)
{
    WEBPAGE_RELEASE_LOG(Process, "registerURLSchemeHandler: Registered handler %" PRIu64 " for the '%s' scheme", handlerIdentifier.toUInt64(), scheme);
    WebCore::LegacySchemeRegistry::registerURLSchemeAsHandledBySchemeHandler(scheme);
    WebCore::LegacySchemeRegistry::registerURLSchemeAsCORSEnabled(scheme);
    Ref handler = m_schemeToURLSchemeHandlerProxyMap.add(scheme, WebURLSchemeHandlerProxy::create(*this, handlerIdentifier)).iterator->value;
    m_identifierToURLSchemeHandlerProxyMap.add(handlerIdentifier, handler.get());
}

void WebPage::urlSchemeTaskWillPerformRedirection(WebURLSchemeHandlerIdentifier handlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, ResourceResponse&& response, ResourceRequest&& request, CompletionHandler<void(WebCore::ResourceRequest&&)>&& completionHandler)
{
    RefPtr handler = m_identifierToURLSchemeHandlerProxyMap.get(handlerIdentifier);
    ASSERT(handler);

    auto actualNewRequest = request;
    handler->taskDidPerformRedirection(taskIdentifier, WTF::move(response), WTF::move(request), WTF::move(completionHandler));
}

void WebPage::urlSchemeTaskDidPerformRedirection(WebURLSchemeHandlerIdentifier handlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, ResourceResponse&& response, ResourceRequest&& request)
{
    RefPtr handler = m_identifierToURLSchemeHandlerProxyMap.get(handlerIdentifier);
    ASSERT(handler);

    handler->taskDidPerformRedirection(taskIdentifier, WTF::move(response), WTF::move(request), [] (ResourceRequest&&) {});
}

void WebPage::urlSchemeTaskDidReceiveResponse(WebURLSchemeHandlerIdentifier handlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, ResourceResponse&& response)
{
    RefPtr handler = m_identifierToURLSchemeHandlerProxyMap.get(handlerIdentifier);
    ASSERT(handler);

    handler->taskDidReceiveResponse(taskIdentifier, WTF::move(response));
}

void WebPage::urlSchemeTaskDidReceiveData(WebURLSchemeHandlerIdentifier handlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, Ref<WebCore::SharedBuffer>&& data)
{
    RefPtr handler = m_identifierToURLSchemeHandlerProxyMap.get(handlerIdentifier);
    ASSERT(handler);

    handler->taskDidReceiveData(taskIdentifier, WTF::move(data));
}

void WebPage::urlSchemeTaskDidComplete(WebURLSchemeHandlerIdentifier handlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, const ResourceError& error)
{
    RefPtr handler = m_identifierToURLSchemeHandlerProxyMap.get(handlerIdentifier);
    ASSERT(handler);

    handler->taskDidComplete(taskIdentifier, error);
}

void WebPage::setIsSuspended(bool suspended, CompletionHandler<void(std::optional<bool>)>&& completionHandler)
{
    if (m_isSuspended == suspended)
        return completionHandler({ });

    m_isSuspended = suspended;

    if (!suspended)
        return completionHandler({ });

    // Unfrozen on drawing area reset.
    freezeLayerTree(LayerTreeFreezeReason::PageSuspended);

    // Only the committed WebPage gets application visibility notifications from the UIProcess, so make sure
    // we don't hold a BackgroundApplication freeze reason when transitioning from committed to suspended.
    unfreezeLayerTree(LayerTreeFreezeReason::BackgroundApplication);

    WebProcess::singleton().sendPrewarmInformation(m_mainFrame->url());

    completionHandler(suspendForProcessSwap());
}

void WebPage::suspendWithFrameItem(BackForwardFrameItemIdentifier identifier, CompletionHandler<void(bool)>&& completionHandler)
{
    if (BackForwardCache::singleton().isInBackForwardCache(identifier))
        return completionHandler(true);

    RefPtr page = corePage();
    if (!page) {
        WEBPAGE_RELEASE_LOG_ERROR(ProcessSwapping, "suspendWithFrameItem: No corePage");
        return completionHandler(false);
    }

    unfreezeLayerTree(LayerTreeFreezeReason::BackgroundApplication);
    flushDeferredDidReceiveMouseEvent();
    findController().hideFindUI();

    if (!BackForwardCache::singleton().addIfCacheable(identifier, *page, LoadWillContinueInAnotherProcess::Yes)) {
        WEBPAGE_RELEASE_LOG_ERROR(ProcessSwapping, "suspendWithFrameItem: addIfCacheable failed");
        return completionHandler(false);
    }

    if (RefPtr frame = m_mainFrame->coreLocalFrame())
        frame->detachFromAllOpenedFrames();

    m_isSuspended = true;
    WEBPAGE_RELEASE_LOG(ProcessSwapping, "suspendWithFrameItem: Successfully cached page");
    completionHandler(true);
}

void WebPage::restoreWithFrameItem(BackForwardFrameItemIdentifier identifier, std::optional<std::pair<URL, SecurityOriginData>>&& mainFrameURLAndOrigin, CompletionHandler<void(bool)>&& completionHandler)
{
    bool wasPrepared = m_cachedPageForRestorationID == identifier;
    std::unique_ptr<CachedPage> cachedPage;
    if (wasPrepared) {
        m_cachedPageForRestorationID = std::nullopt;
        cachedPage = std::exchange(m_cachedPageForRestoration, nullptr);
    } else if (!BackForwardCache::singleton().isInBackForwardCache(identifier))
        return completionHandler(true);

    RefPtr page = corePage();
    if (!page) {
        WEBPAGE_RELEASE_LOG_ERROR(ProcessSwapping, "restoreWithFrameItem: No corePage");
        return completionHandler(false);
    }

    if (!wasPrepared)
        cachedPage = BackForwardCache::singleton().take(identifier, page);
    if (!cachedPage) {
        WEBPAGE_RELEASE_LOG_ERROR(ProcessSwapping, "restoreWithFrameItem: take failed, cache entry missing or expired");
        m_isSuspended = false;
        return completionHandler(false);
    }

    // Re-establish the authoritative main-frame URL/origin before restoring. It must come from the
    // UIProcess, not a local read here: the cross-site top-document broadcast races ahead of this
    // restore, so this process's top URL is still the stale cross-site value.
    if (mainFrameURLAndOrigin)
        page->setMainFrameURLAndOrigin(mainFrameURLAndOrigin->first, mainFrameURLAndOrigin->second.securityOrigin());

    m_isSuspended = false;
    detachResidualSubframesForBackForwardCacheRestore(*page);

    cachedPage->restore(*page);
    page->completeFramesRestoredWithoutCommit();
    completionHandler(true);
}

void WebPage::prepareToRestoreWithFrameItem(BackForwardFrameItemIdentifier identifier)
{
    RefPtr page = corePage();
    if (!page)
        return;

    m_cachedPageForRestorationID = identifier;
    m_cachedPageForRestoration = BackForwardCache::singleton().take(identifier, page);
}

void WebPage::cancelRestoreWithFrameItem(BackForwardFrameItemIdentifier identifier)
{
    if (m_cachedPageForRestorationID != identifier)
        return;

    m_cachedPageForRestorationID = std::nullopt;
    m_cachedPageForRestoration = nullptr;
}

void WebPage::detachResidualSubframesForBackForwardCacheRestore(WebCore::Page& page)
{
    // Only reached in an iframe process: the main frame is remote, so every child belongs to
    // the outgoing navigation and detaching all of them is safe.
    ASSERT(!page.localMainFrame());

    Ref mainFrame = page.mainFrame();
    const Vector children = [&] {
        Vector<Ref<WebCore::Frame>> children;
        for (RefPtr child = mainFrame->tree().firstChild(); child; child = child->tree().nextSibling())
            children.append(*child);
        return children;
    }();
    for (auto& child : children) {
        if (RefPtr localChild = dynamicDowncast<WebCore::LocalFrame>(child.get()))
            localChild->loader().detachFromParent();
        else {
            child->disconnectOwnerElement();
            if (RefPtr parent = child->tree().parent())
                parent->tree().removeChild(child);
            child->disconnectView();
        }
    }
}

void WebPage::hasStorageAccess(RegistrableDomain&& subFrameDomain, RegistrableDomain&& topFrameDomain, WebFrame& frame, CompletionHandler<void(bool)>&& completionHandler)
{
    if (hasPageLevelStorageAccess(topFrameDomain, subFrameDomain)) {
        completionHandler(true);
        return;
    }

    protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::HasStorageAccess(WTF::move(subFrameDomain), WTF::move(topFrameDomain), frame.frameID(), m_webPageProxyIdentifier), WTF::move(completionHandler));
}

void WebPage::requestStorageAccess(RegistrableDomain&& subFrameDomain, RegistrableDomain&& topFrameDomain, WebFrame& frame, StorageAccessScope scope, HasUserGestureOrNoUserGestureRequired hasUserGestureOrNoUserGestureRequired, CompletionHandler<void(WebCore::RequestStorageAccessResult)>&& completionHandler)
{
    protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::RequestStorageAccess(WTF::move(subFrameDomain), WTF::move(topFrameDomain), frame.frameID(), m_webPageProxyIdentifier, scope, hasUserGestureOrNoUserGestureRequired), [this, protectedThis = Ref { *this }, completionHandler = WTF::move(completionHandler), frame = Ref { frame }, webPageProxyID = m_webPageProxyIdentifier, frameID = frame.frameID()](RequestStorageAccessResult result) mutable {
        if (result.wasGranted == StorageAccessWasGranted::Yes) {
            switch (result.scope) {
            case StorageAccessScope::PerFrame:
                if (RefPtr localFrameLoaderClient = frame->localFrameLoaderClient())
                    localFrameLoaderClient->setHasFrameSpecificStorageAccess({ frameID, webPageProxyID });
                break;
            case StorageAccessScope::PerPage:
                addDomainWithPageLevelStorageAccess(result.topFrameDomain, result.subFrameDomain);
                break;
            }
        }
        completionHandler(result);
    });
}

void WebPage::setLoginStatus(WebCore::LocalFrame& frame, RegistrableDomain&& domain, IsLoggedIn loggedInStatus, CompletionHandler<void()>&& completionHandler)
{
    RefPtr page = corePage();
    if (!page)
        return completionHandler();
    if (loggedInStatus == IsLoggedIn::LoggedIn)
        didDetectPossibleLogin(frame, LoginDetectionMethod::LoginStatus);
    auto lastAuthentication = page->lastAuthentication() ? std::optional(*page->lastAuthentication()) : std::nullopt;
    protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::SetLoginStatus(WTF::move(domain), loggedInStatus, lastAuthentication), WTF::move(completionHandler));
}

void WebPage::didDetectPossibleLogin(WebCore::LocalFrame& frame, LoginDetectionMethod method)
{
    RefPtr document = frame.document();
    if (!document)
        return;

    RefPtr webFrame = WebFrame::fromCoreFrame(frame);
    if (!webFrame)
        return;

    if (!m_notifiedLoginDetectionDocuments.add(*document).isNewEntry)
        return;

    send(Messages::WebPageProxy::DidDetectPossibleLogin(webFrame->frameID(), method));
}

void WebPage::isLoggedIn(RegistrableDomain&& domain, CompletionHandler<void(bool)>&& completionHandler)
{
    protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::IsLoggedIn(WTF::move(domain)), WTF::move(completionHandler));
}

void WebPage::addDomainWithPageLevelStorageAccess(const RegistrableDomain& topLevelDomain, const RegistrableDomain& resourceDomain)
{
    m_internals->domainsWithPageLevelStorageAccess.add(topLevelDomain, HashSet<RegistrableDomain> { }).iterator->value.add(resourceDomain);

    // Some sites have quirks where multiple login domains require storage access.
    if (auto additionalLoginDomain = WebCore::findAdditionalLoginDomain(topLevelDomain, resourceDomain))
        m_internals->domainsWithPageLevelStorageAccess.add(topLevelDomain, HashSet<RegistrableDomain> { }).iterator->value.add(*additionalLoginDomain);
}

bool WebPage::hasPageLevelStorageAccess(const RegistrableDomain& topLevelDomain, const RegistrableDomain& resourceDomain) const
{
    Borrow domainsWithPageLevelStorageAccess { m_internals->domainsWithPageLevelStorageAccess };
    auto it = domainsWithPageLevelStorageAccess->find(topLevelDomain);
    return it != domainsWithPageLevelStorageAccess->end() && it->value.contains(resourceDomain);
}

void WebPage::clearPageLevelStorageAccess()
{
    m_internals->domainsWithPageLevelStorageAccess.clear();
}

void WebPage::revokeFrameSpecificStorageAccess()
{
    for (RefPtr frame = m_mainFrame->coreFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        if (auto* client = dynamicDowncast<WebLocalFrameLoaderClient>(localFrame->loader().client()))
            client->revokeFrameSpecificStorageAccess();
    }
}

void WebPage::wasLoadedWithDataTransferFromPrevalentResource()
{
    if (RefPtr localTopDocument = this->localTopDocument())
        localTopDocument->wasLoadedWithDataTransferFromPrevalentResource();
}

void WebPage::didLoadFromRegistrableDomain(RegistrableDomain&& targetDomain)
{
    RefPtr coreMainFrame = m_mainFrame->coreFrame();
    if (!coreMainFrame)
        return;

    RefPtr mainFrameOrigin = coreMainFrame->frameDocumentSecurityOrigin();
    if (!mainFrameOrigin)
        return;

    if (targetDomain != RegistrableDomain(mainFrameOrigin->data()))
        m_internals->loadedSubresourceDomains.add(targetDomain);
}

void WebPage::getLoadedSubresourceDomains(CompletionHandler<void(Vector<RegistrableDomain>)>&& completionHandler)
{
    completionHandler(copyToVector(m_internals->loadedSubresourceDomains));
}

void WebPage::clearLoadedSubresourceDomains()
{
    m_internals->loadedSubresourceDomains.clear();
}

const HashSet<WebCore::RegistrableDomain>& WebPage::loadedSubresourceDomains() const LIFETIME_BOUND
{
    return m_internals->loadedSubresourceDomains;
}

#if ENABLE(DEVICE_ORIENTATION)
void WebPage::shouldAllowDeviceOrientationAndMotionAccess(FrameIdentifier frameID, FrameInfoData&& frameInfo, bool mayPrompt, CompletionHandler<void(DeviceOrientationOrMotionPermissionState)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageProxy::ShouldAllowDeviceOrientationAndMotionAccess(frameID, WTF::move(frameInfo), mayPrompt), WTF::move(completionHandler));
}

void WebPage::clearDeviceOrientationAndMotionPermissions()
{
    if (RefPtr page = corePage())
        page->clearDeviceOrientationAndMotionPermissions();
}
#endif

void WebPage::showShareSheet(ShareDataWithParsedURL&& shareData, WTF::CompletionHandler<void(bool)>&& callback)
{
    sendWithAsyncReply(Messages::WebPageProxy::ShowShareSheet(WTF::move(shareData)), WTF::move(callback));
}

void WebPage::showContactPicker(WebCore::ContactsRequestData&& requestData, CompletionHandler<void(std::optional<Vector<WebCore::ContactInfo>>&&)>&& callback)
{
    sendWithAsyncReply(Messages::WebPageProxy::ShowContactPicker(WTF::move(requestData)), WTF::move(callback));
}

#if ENABLE(WEB_AUTHN)
void WebPage::showDigitalCredentialsChooser(std::optional<WebCore::FrameIdentifier> frameID, const WebCore::DigitalCredentialsRequestData& requestData, CompletionHandler<void(std::expected<WebCore::DigitalCredentialsResponseData, WebCore::ExceptionData>&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageProxy::ShowDigitalCredentialsChooser(frameID, requestData), WTF::move(completionHandler));
}

void WebPage::dismissDigitalCredentialsChooser(CompletionHandler<void(bool)>&& completionHandler)
{
    sendWithAsyncReply(Messages::WebPageProxy::DismissDigitalCredentialsChooser(), WTF::move(completionHandler));
}
#endif

WebCore::DOMPasteAccessResponse WebPage::requestDOMPasteAccess(DOMPasteAccessCategory pasteAccessCategory, FrameIdentifier frameID, const String& originIdentifier)
{
#if PLATFORM(IOS_FAMILY)
    // FIXME: Computing and sending an autocorrection context is a workaround for the fact that autocorrection context
    // requests on iOS are currently synchronous in the web process. This allows us to immediately fulfill pending
    // autocorrection context requests in the UI process on iOS before handling the DOM paste request. This workaround
    // should be removed once <rdar://problem/16207002> is resolved.
    preemptivelySendAutocorrectionContext();
#endif

    AXRelayProcessSuspendedNotification(*this);

    auto sendResult = sendSyncWithDelayedReply(Messages::WebPageProxy::RequestDOMPasteAccess(pasteAccessCategory, frameID, rectForElementAtInteractionLocation(), originIdentifier));
    auto [response] = sendResult.takeReplyOr(WebCore::DOMPasteAccessResponse::DeniedForGesture);
    return response;
}

void WebPage::simulateDeviceMotionChange(double xAcceleration, double yAcceleration, double zAcceleration, double xAccelerationIncludingGravity, double yAccelerationIncludingGravity, double zAccelerationIncludingGravity, double xRotationRate, double yRotationRate, double zRotationRate)
{
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    for (RefPtr frame = mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame.get());
        if (!localFrame)
            continue;

        if (RefPtr document = localFrame->document())
            document->simulateDeviceMotionChange(xAcceleration, yAcceleration, zAcceleration, xAccelerationIncludingGravity, yAccelerationIncludingGravity, zAccelerationIncludingGravity, xRotationRate, yRotationRate, zRotationRate);
    }
#endif
}

void WebPage::simulateDeviceOrientationChange(double alpha, double beta, double gamma)
{
#if ENABLE(DEVICE_ORIENTATION) && PLATFORM(IOS_FAMILY)
    for (RefPtr frame = mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame.get());
        if (!localFrame)
            continue;

        if (RefPtr document = localFrame->document())
            document->simulateDeviceOrientationChange(alpha, beta, gamma);
    }
#endif
}

#if USE(SYSTEM_PREVIEW)
void WebPage::systemPreviewActionTriggered(WebCore::SystemPreviewInfo previewInfo, const String& message)
{
    RefPtr document = Document::allDocumentsMap().get(*previewInfo.element.documentIdentifier);
    if (!document)
        return;

    auto pageID = document->pageID();
    if (!pageID || previewInfo.element.webPageIdentifier != pageID.value())
        return;

    document->dispatchSystemPreviewActionEvent(previewInfo, message);
}
#endif

#if ENABLE(SPEECH_SYNTHESIS)
void WebPage::speakingErrorOccurred()
{
    if (RefPtr observer = protect(corePage()->speechSynthesisClient())->observer())
        observer->speakingErrorOccurred();
}

void WebPage::boundaryEventOccurred(bool wordBoundary, unsigned charIndex, unsigned charLength)
{
    if (RefPtr observer = protect(corePage()->speechSynthesisClient())->observer())
        observer->boundaryEventOccurred(wordBoundary, charIndex, charLength);
}

void WebPage::voicesDidChange()
{
    if (RefPtr observer = protect(corePage()->speechSynthesisClient())->observer())
        observer->voicesChanged();
}
#endif

#if ENABLE(ATTACHMENT_ELEMENT)

void WebPage::insertAttachment(const String& identifier, std::optional<uint64_t>&& fileSize, const String& fileName, const String& contentType, CompletionHandler<void()>&& callback)
{
    RefPtr frame = corePage()->focusController().focusedOrMainFrame();
    if (!frame)
        return callback();

    protect(frame->editor())->insertAttachment(identifier, WTF::move(fileSize), AtomString { fileName }, AtomString { contentType });
    callback();
}

void WebPage::updateAttachmentAttributes(const String& identifier, std::optional<uint64_t>&& fileSize, const String& contentType, const String& fileName, const IPC::SharedBufferReference& associatedElementData, CompletionHandler<void()>&& callback)
{
    if (RefPtr attachment = attachmentElementWithIdentifier(identifier)) {
        protect(attachment->document())->updateLayout();
        attachment->updateAttributes(WTF::move(fileSize), AtomString { contentType }, AtomString { fileName });
        attachment->updateAssociatedElementWithData(contentType, associatedElementData.isNull() ? WebCore::SharedBuffer::create() : associatedElementData.unsafeBuffer().releaseNonNull());
    }
    callback();
}

RefPtr<HTMLAttachmentElement> WebPage::attachmentElementWithIdentifier(const String& identifier) const
{
    // Each document tracks its own attachments. With site isolation the main frame may be remote, so check every local frame.
    if (!m_page)
        return nullptr;

    for (RefPtr frame = m_page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document()) {
            if (RefPtr attachment = document->attachmentForIdentifier(identifier))
                return attachment;
        }
    }
    return nullptr;
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

#if ENABLE(APPLICATION_MANIFEST)

void WebPage::getApplicationManifest(CompletionHandler<void(const std::optional<WebCore::ApplicationManifest>&)>&& completionHandler)
{
    RefPtr mainFrameDocument = m_mainFrame->coreLocalFrame()->document();
    RefPtr loader = mainFrameDocument ? mainFrameDocument->loader() : nullptr;
    if (!loader)
        return completionHandler(std::nullopt);

    loader->loadApplicationManifest(WTF::move(completionHandler));
}

#endif // ENABLE(APPLICATION_MANIFEST)

void WebPage::getTextFragmentMatch(CompletionHandler<void(const String&)>&& completionHandler)
{
    if (!m_mainFrame->coreLocalFrame()) {
        completionHandler({ });
        return;
    }

    RefPtr document = m_mainFrame->coreLocalFrame()->document();
    if (!document) {
        completionHandler({ });
        return;
    }

    auto fragmentDirective = document->fragmentDirective();
    if (fragmentDirective.isEmpty()) {
        completionHandler({ });
        return;
    }
    FragmentDirectiveParser fragmentDirectiveParser(fragmentDirective);
    auto parsedTextDirectives = fragmentDirectiveParser.parsedTextDirectives();
    const Vector highlightRanges = FragmentDirectiveRangeFinder::findRangesFromTextDirectives(parsedTextDirectives, *document);
    if (highlightRanges.isEmpty()) {
        completionHandler({ });
        return;
    }

    completionHandler(plainText(highlightRanges.first()));
}

void WebPage::updateCurrentModifierState(OptionSet<PlatformEvent::Modifier> modifiers)
{
    PlatformKeyboardEvent::setCurrentModifierState(modifiers);
}

#if !PLATFORM(IOS_FAMILY)

WebCore::IntRect WebPage::rectForElementAtInteractionLocation() const
{
    return { };
}

void WebPage::updateInputContextAfterBlurringAndRefocusingElementIfNeeded(Element&)
{
}

#endif // !PLATFORM(IOS_FAMILY)

void WebPage::setCanShowPlaceholder(const WebCore::ElementContext& elementContext, bool canShowPlaceholder)
{
    RefPtr<Element> element = elementForContext(elementContext);
    if (RefPtr textFormControl = dynamicDowncast<HTMLTextFormControlElement>(element))
        textFormControl->setCanShowPlaceholder(canShowPlaceholder);
}

RefPtr<Element> WebPage::elementForContext(const ElementContext& elementContext) const
{
    if (elementContext.webPageIdentifier != m_identifier)
        return nullptr;

    RefPtr element = elementContext.nodeIdentifier ? dynamicDowncast<Element>(Node::fromIdentifier(*elementContext.nodeIdentifier)) : nullptr;
    if (!element)
        return nullptr;

    if (!element->isConnected() || element->document().identifier() != elementContext.documentIdentifier || element->document().page() != m_page.get())
        return nullptr;

    return element;
}

std::optional<WebCore::ElementContext> WebPage::contextForElement(const WebCore::Element& element) const
{
    Ref document = element.document();
    if (!m_page || document->page() != m_page.get())
        return std::nullopt;

    RefPtr frame = document->frame();
    if (!frame)
        return std::nullopt;

    return WebCore::ElementContext { element.boundingBoxInMainFrameViewCoordinates(), m_identifier, document->identifier(), element.nodeIdentifier() };
}

void WebPage::startTextManipulations(Vector<WebCore::TextManipulationController::ExclusionRule>&& exclusionRules, bool includeSubframes, CompletionHandler<void()>&& completionHandler)
{
    if (!m_page)
        return completionHandler();

    m_internals->textManipulationExclusionRules = WTF::move(exclusionRules);
    m_textManipulationIncludesSubframes = includeSubframes;
    if (m_textManipulationIncludesSubframes) {
        for (RefPtr<Frame> frame = m_mainFrame->coreFrame(); frame; frame = frame->tree().traverseNext())
            startTextManipulationForFrame(*frame);
    } else if (RefPtr frame = m_mainFrame->coreLocalFrame())
        startTextManipulationForFrame(*frame);

    // For now, we assume startObservingParagraphs find all paragraphs synchronously at once.
    completionHandler();
}

void WebPage::startTextManipulationForFrame(WebCore::Frame& frame)
{
    RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
    RefPtr document = localFrame ? localFrame->document() : nullptr;
    if (!document || document->textManipulationControllerIfExists())
        return;

    auto exclusionRules = *m_internals->textManipulationExclusionRules;
    protect(document->textManipulationController())->startObservingParagraphs([webPage = WeakPtr { *this }] (Document& document, const Vector<WebCore::TextManipulationItem>& items) {
        RefPtr frame = document.frame();
        if (!webPage || !frame)
            return;

        RefPtr webFrame = WebFrame::fromCoreFrame(*frame);
        if (!webFrame)
            return;

        webPage->send(Messages::WebPageProxy::DidFindTextManipulationItems(items));
    }, WTF::move(exclusionRules));
}

void WebPage::completeTextManipulation(const Vector<WebCore::TextManipulationItem>& items,
    CompletionHandler<void(const WebCore::TextManipulationController::ManipulationResult&)>&& completionHandler)
{
    if (!m_page) {
        completionHandler({ });
        return;
    }

    if (items.isEmpty()) {
        completionHandler({ });
        return;
    }

    auto currentFrameID = items[0].frameID;

    auto completeManipulationForItems = [&](const Vector<WebCore::TextManipulationItem>& items) -> WebCore::TextManipulationController::ManipulationResult {
        ASSERT(!items.isEmpty());
        RefPtr frame = WebProcess::singleton().webFrame(currentFrameID);
        if (!frame)
            return { };

        RefPtr coreFrame = frame->coreLocalFrame();
        if (!coreFrame)
            return { };

        CheckedPtr controller = coreFrame->document()->textManipulationControllerIfExists();
        if (!controller)
            return { };

        return controller->completeManipulation(items);
    };

    bool containsItemsForMultipleFrames = std::ranges::any_of(items, [&](auto& item) {
        return currentFrameID != item.frameID;
    });
    if (!containsItemsForMultipleFrames)
        return completionHandler(completeManipulationForItems(items));

    WebCore::TextManipulationController::ManipulationResult resultForAllItems;

    auto completeManipulationForCurrentFrame = [&](uint64_t startIndexForCurrentFrame, Vector<WebCore::TextManipulationItem> itemsForCurrentFrame) {
        auto result = completeManipulationForItems(std::exchange(itemsForCurrentFrame, { }));
        for (auto& failure : result.failures)
            failure.index += startIndexForCurrentFrame;
        for (auto& index : result.succeededIndexes)
            index += startIndexForCurrentFrame;
        resultForAllItems.failures.appendVector(WTF::move(result.failures));
        resultForAllItems.succeededIndexes.appendVector(WTF::move(result.succeededIndexes));
    };

    Borrow borrowedItems = items;
    uint64_t indexForCurrentItem = 0;
    uint64_t itemCount = 0;
    for (auto& item : borrowedItems) {
        if (currentFrameID != item.frameID) {
            RELEASE_ASSERT(indexForCurrentItem >= itemCount);
            completeManipulationForCurrentFrame(indexForCurrentItem - itemCount, borrowedItems->subspan(indexForCurrentItem - itemCount, itemCount));
            currentFrameID = item.frameID;
            itemCount = 0;
        }
        ++indexForCurrentItem;
        ++itemCount;
    }
    RELEASE_ASSERT(indexForCurrentItem >= itemCount);
    completeManipulationForCurrentFrame(indexForCurrentItem - itemCount, borrowedItems->subspan(indexForCurrentItem - itemCount, itemCount));

    completionHandler(resultForAllItems);
}

PAL::SessionID WebPage::sessionID() const
{
    return WebProcess::singleton().sessionID();
}

bool WebPage::usesEphemeralSession() const
{
    return sessionID().isEphemeral();
}

void WebPage::configureLoggingChannel(const String& channelName, WTFLogChannelState state, WTFLogLevel level)
{
#if ENABLE(GPU_PROCESS)
    assertIsMainRunLoop();
    if (RefPtr gpuProcessConnection = WebProcess::singleton().existingGPUProcessConnection())
        gpuProcessConnection->configureLoggingChannel(channelName, state, level);
#endif

#if ENABLE(MODEL_PROCESS)
    if (auto* modelProcessConnection = WebProcess::singleton().existingModelProcessConnection())
        modelProcessConnection->configureLoggingChannel(channelName, state, level);
#endif

    send(Messages::WebPageProxy::ConfigureLoggingChannel(channelName, state, level));
}

#if !PLATFORM(COCOA)

void WebPage::getPDFFirstPageSize(WebCore::FrameIdentifier, CompletionHandler<void(WebCore::FloatSize)>&& completionHandler)
{
    completionHandler({ });
}

void WebPage::getProcessDisplayName(CompletionHandler<void(String&&)>&& completionHandler)
{
    completionHandler({ });
}

void WebPage::updateMockAccessibilityElementAfterCommittingLoad()
{
}

#endif

#if !PLATFORM(IOS_FAMILY) || !ENABLE(DRAG_SUPPORT)

void WebPage::didFinishLoadingImageForElement(WebCore::HTMLImageElement&)
{
}

#endif

#if ENABLE(MODEL_PROCESS)
void WebPage::setHasModelElement(bool hasModelElement)
{
    send(Messages::WebPageProxy::SetHasModelElement(hasModelElement));
}
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void WebPage::enterVolumetricSceneForElement(WebCore::Element& element, CompletionHandler<void(bool)>&& completion)
{
    RefPtr modelPlayer = WebCore::ElementVolumetricScene::playerForElement(element);
    if (!modelPlayer)
        return completion(false);

    auto nodeID = element.nodeIdentifier();
    if (m_volumetricSceneElements.contains(nodeID))
        return completion(false);

    unsigned activeSceneCount = 0;
    for (auto& request : m_volumetricSceneElements.values()) {
        if (request.state == VolumetricSceneState::Pending || request.state == VolumetricSceneState::Presented)
            ++activeSceneCount;
    }
    if (activeSceneCount >= maximumVolumetricSceneCount)
        return completion(false);

    m_volumetricSceneElements.set(nodeID, VolumetricSceneRequest { WeakPtr { element }, VolumetricSceneState::Pending });

    modelPlayer->enterVolumetricPresentation([weakThis = WeakPtr { *this }, nodeID, completion = WTF::move(completion)](std::optional<WebCore::LayerHostingContextIdentifier> contextID) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !contextID) {
            if (protectedThis)
                protectedThis->m_volumetricSceneElements.remove(nodeID);
            return completion(false);
        }

        auto it = protectedThis->m_volumetricSceneElements.find(nodeID);
        if (it == protectedThis->m_volumetricSceneElements.end())
            return completion(false);

        if (it->value.state == VolumetricSceneState::CancelledWhilePending) {
            protectedThis->volumetricSceneDidClose(nodeID);
            return completion(false);
        }

        it->value.state = VolumetricSceneState::Presented;
        bool needsReconnection = std::exchange(it->value.needsReconnection, false);
        RefPtr element = it->value.element.get();

        protectedThis->sendWithAsyncReply(Messages::WebPageProxy::PresentVolumetricScene(nodeID, VolumetricSceneContentContext { *contextID }), [weakThis, nodeID, completion = WTF::move(completion)](bool success) mutable {
            if (!success) {
                if (RefPtr protectedThis = weakThis.get())
                    protectedThis->volumetricSceneDidClose(nodeID);
            }
            completion(success);
        });

        if (element)
            protectedThis->notifyModelPlayerOfVolumetricSceneChange(*element);

        if (needsReconnection && element)
            protectedThis->reconnectVolumetricSceneForElement(*element);
    });
}

void WebPage::exitVolumetricSceneForElement(WebCore::Element& element)
{
    auto nodeID = element.nodeIdentifier();
    auto it = m_volumetricSceneElements.find(nodeID);
    if (it == m_volumetricSceneElements.end())
        return;

    if (it->value.state == VolumetricSceneState::Pending) {
        it->value.state = VolumetricSceneState::CancelledWhilePending;
        return;
    }

    if (it->value.state != VolumetricSceneState::Presented)
        return;

    // Teardown happens in volumetricSceneDidClose(), the single exit path.
    it->value.state = VolumetricSceneState::Dismissing;
    send(Messages::WebPageProxy::DismissVolumetricScene(nodeID));
}

void WebPage::reconnectVolumetricSceneForElement(WebCore::Element& element)
{
    RefPtr modelPlayer = WebCore::ElementVolumetricScene::playerForElement(element);
    if (!modelPlayer)
        return;

    auto nodeID = element.nodeIdentifier();
    auto it = m_volumetricSceneElements.find(nodeID);
    if (it == m_volumetricSceneElements.end())
        return;

    // Rebinding a scene that has not been asked for yet would arrive before the request that creates it.
    if (it->value.state == VolumetricSceneState::Pending) {
        it->value.needsReconnection = true;
        return;
    }

    if (it->value.state != VolumetricSceneState::Presented)
        return;

    modelPlayer->enterVolumetricPresentation([weakThis = WeakPtr { *this }, nodeID](std::optional<WebCore::LayerHostingContextIdentifier> contextID) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || !contextID)
            return;
        protectedThis->send(Messages::WebPageProxy::ReconnectVolumetricSceneToContentContext(nodeID, VolumetricSceneContentContext { *contextID }));
    });

    notifyModelPlayerOfVolumetricSceneChange(element);
}

void WebPage::dismissVolumetricScenesForDetachedElements()
{
    Vector<WebCore::NodeIdentifier> detached;
    for (auto& [nodeID, request] : m_volumetricSceneElements) {
        RefPtr element = request.element.get();
        if (!element || !element->document().page())
            detached.append(nodeID);
    }

    for (auto nodeID : detached) {
        auto it = m_volumetricSceneElements.find(nodeID);
        if (it == m_volumetricSceneElements.end())
            continue;

        if (it->value.state == VolumetricSceneState::Pending || it->value.state == VolumetricSceneState::CancelledWhilePending) {
            it->value.state = VolumetricSceneState::CancelledWhilePending;
            continue;
        }

        if (it->value.state == VolumetricSceneState::Presented)
            send(Messages::WebPageProxy::DismissVolumetricScene(nodeID));
        volumetricSceneDidClose(nodeID);
    }
}

void WebPage::volumetricSceneAsTextForTesting(const WebCore::Element& element, CompletionHandler<void(String&&)>&& completionHandler)
{
    auto nodeID = element.nodeIdentifier();
    auto it = m_volumetricSceneElements.find(nodeID);
    if (it == m_volumetricSceneElements.end() || it->value.state != VolumetricSceneState::Presented)
        return completionHandler({ });

    sendWithAsyncReply(Messages::WebPageProxy::VolumetricSceneAsTextForTesting(nodeID), WTF::move(completionHandler));
}

void WebPage::volumetricSceneDidClose(WebCore::NodeIdentifier nodeID)
{
    RefPtr element = m_volumetricSceneElements.take(nodeID).element.get();
    if (!element)
        return;

    WebCore::ElementVolumetricScene::volumetricSceneDidClose(*element);
    notifyModelPlayerOfVolumetricSceneChange(*element);
}

void WebPage::updateVolumetricSceneSize(WebCore::NodeIdentifier nodeID, WebCore::FloatSize volumeSizeInMeters)
{
    auto it = m_volumetricSceneElements.find(nodeID);
    if (it == m_volumetricSceneElements.end())
        return;

    RefPtr element = it->value.element.get();
    if (!element)
        return;

    if (RefPtr modelPlayer = WebCore::ElementVolumetricScene::playerForElement(*element))
        modelPlayer->updateVolumetricPresentationSize(volumeSizeInMeters);
}

void WebPage::updateVolumetricSceneHitSphere(WebCore::ModelPlayer& modelPlayer, const WebCore::FloatPoint3D& center, float radius)
{
    auto it = findPresentedVolumetricScene(modelPlayer);
    if (it != m_volumetricSceneElements.end())
        send(Messages::WebPageProxy::UpdateVolumetricSceneHitSphere(it->key, center, radius));
}

auto WebPage::findPresentedVolumetricScene(const WebCore::ModelPlayer& modelPlayer) const -> VolumetricSceneMap::const_iterator
{
    return std::ranges::find_if(m_volumetricSceneElements, [&](auto& entry) {
        if (entry.value.state != VolumetricSceneState::Presented)
            return false;

        RefPtr element = entry.value.element;
        return element && WebCore::ElementVolumetricScene::playerForElement(*element).get() == &modelPlayer;
    });
}

void WebPage::notifyModelPlayerOfVolumetricSceneChange(const WebCore::Element& element)
{
#if ENABLE(SPATIAL_PORTAL)
    if (RefPtr modelPlayer = WebCore::ElementVolumetricScene::playerForElement(element))
        WebProcess::singleton().modelProcessModelPlayerManager().volumetricSceneDidChange(*this, *modelPlayer);
#else
    UNUSED_PARAM(element);
#endif
}

void WebPage::updateVolumetricSceneContentSize(WebCore::ModelPlayer& modelPlayer, const WebCore::FloatSize& contentSize)
{
#if ENABLE(SPATIAL_PORTAL)
    if (contentSize.isEmpty())
        return;

    auto it = findPresentedVolumetricScene(modelPlayer);
    if (it == m_volumetricSceneElements.end())
        return;

    RefPtr element = it->value.element;
    if (!element || !element->establishesSpatialPortal())
        return;

    send(Messages::WebPageProxy::UpdateVolumetricSceneContentSize(it->key, contentSize));
#else
    UNUSED_PARAM(modelPlayer);
    UNUSED_PARAM(contentSize);
#endif
}

std::optional<Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>> WebPage::volumetricSceneInteractionRegionContexts(const WebCore::ModelPlayer& modelPlayer) const
{
    auto it = findPresentedVolumetricScene(modelPlayer);
    if (it == m_volumetricSceneElements.end())
        return std::nullopt;
    return it->value.interactionRegionContexts;
}

void WebPage::setVolumetricSceneInteractionRegionContexts(WebCore::NodeIdentifier nodeID, Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&& contexts)
{
    auto it = m_volumetricSceneElements.find(nodeID);
    if (it == m_volumetricSceneElements.end())
        return;

    it->value.interactionRegionContexts = WTF::move(contexts);
#if ENABLE(SPATIAL_PORTAL)
    RefPtr element = it->value.element;
    if (RefPtr modelPlayer = element ? WebCore::ElementVolumetricScene::playerForElement(*element) : nullptr)
        WebProcess::singleton().modelProcessModelPlayerManager().volumetricSceneInteractionRegionContextsDidChange(*this, *modelPlayer);
#endif
}

#endif // ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void WebPage::textAutoSizingAdjustmentTimerFired()
{
    protect(corePage())->recomputeTextAutoSizingInAllFrames();
}

void WebPage::textAutosizingUsesIdempotentModeChanged()
{
    if (!m_page->settings().textAutosizingUsesIdempotentMode())
        m_textAutoSizingAdjustmentTimer.stop();
}

#if ENABLE(WEBXR)
PlatformXRSystemProxy& WebPage::xrSystemProxy()
{
    if (!m_xrSystemProxy)
        lazyInitialize(m_xrSystemProxy, makeUniqueWithoutRefCountedCheck<PlatformXRSystemProxy>(*this));
    return *m_xrSystemProxy;
}
#endif

void WebPage::setOverriddenMediaType(const String& mediaType)
{
    if (mediaType == m_overriddenMediaType)
        return;

    m_overriddenMediaType = AtomString(mediaType);
    protect(corePage())->updateStyleAfterChangeInEnvironment();
}

void WebPage::updateCORSDisablingPatterns(Vector<String>&& patterns)
{
    RefPtr page = m_page;
    if (!page)
        return;

    m_corsDisablingPatterns = WTF::move(patterns);
    page->setCORSDisablingPatterns(parseAndAllowAccessToCORSDisablingPatterns(m_corsDisablingPatterns));
}

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
void WebPage::isAnyAnimationAllowedToPlayDidChange(bool anyAnimationCanPlay)
{
    send(Messages::WebPageProxy::IsAnyAnimationAllowedToPlayDidChange(anyAnimationCanPlay));
}
#endif

void WebPage::isPlayingMediaDidChange(WebCore::MediaProducerMediaStateFlags state)
{
    send(Messages::WebPageProxy::IsPlayingMediaDidChange(state));
}

#if ENABLE(MEDIA_USAGE)
void WebPage::addMediaUsageManagerSession(MediaSessionIdentifier identifier, const String& bundleIdentifier, const URL& pageURL)
{
    send(Messages::WebPageProxy::AddMediaUsageManagerSession(identifier, bundleIdentifier, pageURL));
}

void WebPage::updateMediaUsageManagerSessionState(MediaSessionIdentifier identifier, const MediaUsageInfo& usage)
{
    send(Messages::WebPageProxy::UpdateMediaUsageManagerSessionState(identifier, usage));
}

void WebPage::removeMediaUsageManagerSession(MediaSessionIdentifier identifier)
{
    send(Messages::WebPageProxy::RemoveMediaUsageManagerSession(identifier));
}
#endif // ENABLE(MEDIA_USAGE)

#if ENABLE(IMAGE_ANALYSIS)

void WebPage::requestTextRecognition(Element& element, TextRecognitionOptions&& options, CompletionHandler<void(RefPtr<Element>&&)>&& completion)
{
    RefPtr htmlElement = dynamicDowncast<HTMLElement>(element);
    if (!htmlElement) {
        if (completion)
            completion({ });
        return;
    }

    if (corePage()->hasCachedTextRecognitionResult(*htmlElement)) {
        if (completion) {
            RefPtr<Element> imageOverlayHost;
            if (ImageOverlay::hasOverlay(*htmlElement))
                imageOverlayHost = element;
            completion(WTF::move(imageOverlayHost));
        }
        return;
    }

    auto matchIndex = m_elementsPendingTextRecognition.findIf([&] (auto& elementAndCompletionHandlers) {
        return elementAndCompletionHandlers.first == &element;
    });

    if (matchIndex != notFound) {
        if (completion)
            m_elementsPendingTextRecognition[matchIndex].second.append(WTF::move(completion));
        return;
    }

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer());
    if (!renderImage) {
        if (completion)
            completion({ });
        return;
    }

    Vector<CompletionHandler<void(RefPtr<Element>&&)>> completionHandlers;
    if (completion)
        completionHandlers.append(WTF::move(completion));
    m_elementsPendingTextRecognition.append({ WeakPtr { element }, WTF::move(completionHandlers) });

    auto bitmap = renderImage->createShareableBitmapAsyncForImageAnalysis(options.allowSnapshots == TextRecognitionOptions::AllowSnapshots::Yes ? WebCore::CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages::Yes : WebCore::CreateShareableBitmapFromImageOptions::UseSnapshotForTransparentImages::No)->whenSettled(RunLoop::mainSingleton(), [weakThis = WeakPtr { *this }, weakElement = WeakPtr { *htmlElement }, options = WTF::move(options)](auto&& result) mutable {

        auto resolveAndRemoveHandlerFollowingError = [weakPage = weakThis](WeakPtr<WebCore::HTMLElement, WebCore::WeakPtrImplWithEventTargetData>& originalElement) {
            RefPtr page = weakPage.get();
            if (!page)
                return;

            Vector<CompletionHandler<void(RefPtr<WebCore::Element>&&)>> completionHandlers;
            page->m_elementsPendingTextRecognition.removeAllMatching([&] (auto& elementAndCompletionHandlers) {
                auto& [element, pendingCompletionHandlers] = elementAndCompletionHandlers;
                if (element.get() && originalElement != element)
                    return false;

                completionHandlers.appendVector(WTF::move(pendingCompletionHandlers));
                return true;
            });

            for (auto& completionHandler : borrow(completionHandlers)) {
                if (completionHandler)
                    completionHandler({ });
            }
        };

        if (!weakThis || !result || !weakElement) {
            resolveAndRemoveHandlerFollowingError(weakElement);
            return;
        }

        auto bitmapHandle = protect(*result)->createHandle();
        if (!bitmapHandle) {
            resolveAndRemoveHandlerFollowingError(weakElement);
            return;
        }

        CheckedPtr renderImage = dynamicDowncast<RenderImage>(weakElement->renderer());
        if (!renderImage) {
            resolveAndRemoveHandlerFollowingError(weakElement);
            return;
        }

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        RefPtr cachedImage = renderImage->cachedImage();
        auto imageURL = cachedImage ? protect(weakElement->document())->encodingParseURL(cachedImage->url().string()) : URL { };
        protectedThis->sendWithAsyncReply(Messages::WebPageProxy::RequestTextRecognition(WTF::move(imageURL), WTF::move(*bitmapHandle), options.sourceLanguageIdentifier, options.targetLanguageIdentifier), [weakThis, weakElement, resolveAndRemoveHandlerFollowingError = WTF::move(resolveAndRemoveHandlerFollowingError)] (auto&& result) mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            RefPtr htmlElement = weakElement.get();
            if (!htmlElement) {
                resolveAndRemoveHandlerFollowingError(weakElement);
                return;
            }

            ImageOverlay::updateWithTextRecognitionResult(*htmlElement, result);

            auto matchIndex = protectedThis->m_elementsPendingTextRecognition.findIf([&] (auto& elementAndCompletionHandlers) {
                return elementAndCompletionHandlers.first == htmlElement.get();
            });

            if (matchIndex == notFound)
                return;

            RefPtr imageOverlayHost = ImageOverlay::hasOverlay(*htmlElement) ? htmlElement.get() : nullptr;
            auto elementAndCompletionHandlers = WTF::move(borrow(protectedThis->m_elementsPendingTextRecognition)[matchIndex]);
            protectedThis->m_elementsPendingTextRecognition.removeAt(matchIndex);

            for (auto& completionHandler : borrow(elementAndCompletionHandlers.second))
                completionHandler(imageOverlayHost.copyRef());
        });
    });
}

void WebPage::updateWithTextRecognitionResult(const TextRecognitionResult& result, const ElementContext& context, const FloatPoint& location, CompletionHandler<void(TextRecognitionUpdateResult)>&& completionHandler)
{
    auto elementToUpdate = elementForContext(context);
    RefPtr htmlElementToUpdate = dynamicDowncast<HTMLElement>(elementToUpdate);
    if (!htmlElementToUpdate) {
        completionHandler(TextRecognitionUpdateResult::NoText);
        return;
    }

    RefPtr localRoot { htmlElementToUpdate->document().rootFrame() };
    RefPtr localRootView = localRoot ? localRoot->view() : nullptr;
    if (!localRootView) {
        completionHandler(TextRecognitionUpdateResult::NoText);
        return;
    }

    ImageOverlay::updateWithTextRecognitionResult(*htmlElementToUpdate, result);
    auto hitTestResult = localRoot->eventHandler().hitTestResultAtPoint(roundedIntPoint(localRootView->rootViewToContentsAcrossIsolatedFrames(location)), {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::Active,
        HitTestRequest::Type::AllowVisibleChildFrameContentOnly,
    });

    RefPtr nodeAtLocation = hitTestResult.innerNonSharedNode();
    auto updateResult = ([&] {
        if (!nodeAtLocation || nodeAtLocation->shadowHost() != elementToUpdate || !ImageOverlay::isInsideOverlay(*nodeAtLocation))
            return TextRecognitionUpdateResult::NoText;

#if ENABLE(DATA_DETECTION)
        if (DataDetection::findDataDetectionResultElementInImageOverlay(localRootView->convertFromRootViewAcrossIsolatedFrames(location), *htmlElementToUpdate))
            return TextRecognitionUpdateResult::DataDetector;
#endif

        if (ImageOverlay::isOverlayText(*nodeAtLocation))
            return TextRecognitionUpdateResult::Text;

        return TextRecognitionUpdateResult::NoText;
    })();

    completionHandler(updateResult);
}

void WebPage::startVisualTranslation(const String& sourceLanguageIdentifier, const String& targetLanguageIdentifier)
{
    RefPtr frame = m_mainFrame->coreFrame();
    if (!frame)
        return;

    protect(protect(corePage())->imageAnalysisQueue())->enqueueAllImagesIfNeeded(*frame, sourceLanguageIdentifier, targetLanguageIdentifier);
}

#endif // ENABLE(IMAGE_ANALYSIS)

void WebPage::setDisplayedTranslationLocaleIdentifier(String&& localeIdentifier)
{
    if (RefPtr page = m_page)
        page->setDisplayedTranslationLocaleIdentifier(WTF::move(localeIdentifier));
}

void WebPage::requestImageBitmap(const ElementContext& context, CompletionHandler<void(std::optional<ShareableBitmap::Handle>&&, const String& sourceMIMEType)>&& completion)
{
    RefPtr element = elementForContext(context);
    if (!element) {
        completion({ }, { });
        return;
    }

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(element->renderer());
    if (!renderImage) {
        completion({ }, { });
        return;
    }

    auto bitmap = renderImage->createShareableBitmapForImageBitmapRequest();
    if (!bitmap) {
        completion({ }, { });
        return;
    }

    auto handle = bitmap->createHandle();
    if (!handle) {
        completion({ }, { });
        return;
    }

    String mimeType;
    if (RefPtr cachedImage = renderImage->cachedImage()) {
        if (RefPtr image = cachedImage->image())
            mimeType = image->mimeType();
    }
    ASSERT(!mimeType.isEmpty());
    completion(WTF::move(*handle), mimeType);
}

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS) && USE(UICONTEXTMENU)
void WebPage::showMediaControlsContextMenu(FloatRect&& targetFrame, Vector<MediaControlsContextMenuItem>&& items, WebCore::HTMLMediaElementIdentifier identifier, CompletionHandler<void(MediaControlsContextMenuItem::ID)>&& completionHandler)
{
    RefPtr frame = m_mainFrame->coreFrame();
    if (!frame) {
        completionHandler(MediaControlsContextMenuItem::invalidID);
        return;
    }

    sendWithAsyncReply(Messages::WebPageProxy::ShowMediaControlsContextMenu(WTF::move(targetFrame), WTF::move(items), protect(WebFrame::fromCoreFrame(*frame))->info(), identifier), WTF::move(completionHandler));
}
#endif // ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS) && USE(UICONTEXTMENU)

#if !PLATFORM(IOS_FAMILY)

void WebPage::animationDidFinishForElement(const WebCore::Element& animatedElement)
{
#if PLATFORM(MAC)
    scheduleEditorStateUpdateAfterAnimationIfNeeded(animatedElement);
#endif
}

#endif

#if ENABLE(APP_BOUND_DOMAINS)
void WebPage::setIsNavigatingToAppBoundDomain(std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain, WebFrame& frame)
{
    frame.setIsNavigatingToAppBoundDomain(isNavigatingToAppBoundDomain);

    m_navigationHasOccured = true;
}

void WebPage::notifyPageOfAppBoundBehavior()
{
    if (!m_navigationHasOccured && !m_limitsNavigationsToAppBoundDomains)
        send(Messages::WebPageProxy::SetHasExecutedAppBoundBehaviorBeforeNavigation());
}
#endif

#if ENABLE(GPU_PROCESS)
RemoteRenderingBackendProxy& WebPage::ensureRemoteRenderingBackendProxy() LIFETIME_BOUND
{
    if (!m_remoteRenderingBackendProxy)
        lazyInitialize(m_remoteRenderingBackendProxy, RemoteRenderingBackendProxy::create(*this));
    return *m_remoteRenderingBackendProxy;
}
#endif

Vector<Ref<SandboxExtension>> WebPage::consumeSandboxExtensions(Vector<SandboxExtension::Handle>&& sandboxExtensions)
{
    return WTF::compactMap(WTF::move(sandboxExtensions), [](SandboxExtension::Handle&& sandboxExtension) -> RefPtr<SandboxExtension> {
        auto extension = SandboxExtension::create(WTF::move(sandboxExtension));
        if (!extension)
            return nullptr;
        bool ok = extension->consume();
        ASSERT_UNUSED(ok, ok);
        return extension;
    });
}

void WebPage::revokeSandboxExtensions(Vector<Ref<SandboxExtension>>& sandboxExtensions)
{
    for (Ref sandboxExtension : borrow(sandboxExtensions))
        sandboxExtension->revoke();
    sandboxExtensions.clear();
}

void WebPage::createTextFragmentDirectiveFromSelection(CompletionHandler<void(URL&&)>&& completionHandler)
{
    auto url = protect(corePage())->fragmentDirectiveURLForSelectedText();
    completionHandler(WTF::move(url));
}

void WebPage::getTextFragmentRanges(CompletionHandler<void(const Vector<EditingRange>&&)>&& completionHandler)
{
    RefPtr focusedOrMainFrame = corePage()->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame) {
        completionHandler({ });
        return;
    }
    RefPtr document = focusedOrMainFrame->document();

    RefPtr frame = document->frame();
    if (!frame) {
        completionHandler({ });
        return;
    }

    Vector<EditingRange> editingRanges;
    if (RefPtr highlightRegistry = document->fragmentHighlightRegistryIfExists()) {
        for (auto& highlight : highlightRegistry->map()) {
            for (auto& highlightRange : highlight.value->highlightRanges()) {
                Ref<AbstractRange> range = highlightRange->range();
                editingRanges.append(EditingRange::fromRange(*frame, makeSimpleRange(range)));
            }
        }
    }

    completionHandler(WTF::move(editingRanges));
}

#if ENABLE(APP_HIGHLIGHTS)
WebCore::CreateNewGroupForHighlight WebPage::highlightIsNewGroup() const
{
    return m_internals->highlightIsNewGroup;
}

WebCore::HighlightRequestOriginatedInApp WebPage::highlightRequestOriginatedInApp() const
{
    return m_internals->highlightRequestOriginatedInApp;
}

void WebPage::createAppHighlightInSelectedRange(FrameIdentifier frameID, WebCore::CreateNewGroupForHighlight createNewGroup, WebCore::HighlightRequestOriginatedInApp requestOriginatedInApp, CompletionHandler<void(WebCore::AppHighlight&&)>&& completionHandler)
{
    SetForScope highlightIsNewGroupScope { m_internals->highlightIsNewGroup, createNewGroup };
    SetForScope highlightRequestOriginScope { m_internals->highlightRequestOriginatedInApp, requestOriginatedInApp };

    // Always reply, so the UI process isn't left waiting for a highlight that will never come.
    auto replyWithoutHighlight = [&] {
        completionHandler({ WebCore::SharedBuffer::create(), std::nullopt, createNewGroup, requestOriginatedInApp });
    };

    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr frame = webFrame ? webFrame->coreLocalFrame() : nullptr;
    if (!frame)
        return replyWithoutHighlight();

    RefPtr document = frame->document();
    if (!document)
        return replyWithoutHighlight();

    auto selectionRange = frame->selection().selection().toNormalizedRange();
    if (!selectionRange)
        return replyWithoutHighlight();

    protect(document->appHighlightRegistry())->addAnnotationHighlightWithRange(StaticRange::create(selectionRange.value()));
    document->appHighlightStorage().storeAppHighlight(StaticRange::create(selectionRange.value()), [completionHandler = WTF::move(completionHandler), protectedThis = Ref { *this }, this] (WebCore::AppHighlight&& highlight) mutable {
        highlight.isNewGroup = m_internals->highlightIsNewGroup;
        highlight.requestOriginatedInApp = m_internals->highlightRequestOriginatedInApp;
        completionHandler(WTF::move(highlight));
    });
}

void WebPage::restoreAppHighlightsAndScrollToIndex(Vector<SharedMemory::Handle>&& memoryHandles, const std::optional<unsigned> index)
{
    RefPtr focusedOrMainFrame = corePage()->focusController().focusedOrMainFrame();
    if (!focusedOrMainFrame)
        return;
    RefPtr document = focusedOrMainFrame->document();
    if (!document)
        return;

    unsigned i = 0;
    for (auto&& handle : borrow(memoryHandles)) {
        auto sharedMemory = SharedMemory::map(WTF::move(handle), SharedMemory::Protection::ReadOnly);
        if (!sharedMemory)
            continue;

        document->appHighlightStorage().restoreAndScrollToAppHighlight(sharedMemory->createSharedBuffer(handle.size()), i == index ? ScrollToHighlight::Yes : ScrollToHighlight::No);
        i++;
    }
}

void WebPage::setAppHighlightsVisibility(WebCore::HighlightVisibility appHighlightVisibility)
{
    m_appHighlightsVisible = appHighlightVisibility;
    protect(corePage())->forEachDocument([&](auto& document) {
        protect(document.appHighlightRegistry())->setHighlightVisibility(appHighlightVisibility);
    });
}

#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
void WebPage::createMediaSessionCoordinator(const String& identifier, CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr document = m_mainFrame->coreLocalFrame()->document();
    if (!document || !document->window()) {
        completionHandler(false);
        return;
    }

    protect(corePage())->setMediaSessionCoordinator(RemoteMediaSessionCoordinator::create(*this, identifier));
    completionHandler(true);
}
#endif

void WebPage::lastNavigationWasAppInitiated(CompletionHandler<void(bool)>&& completionHandler)
{
    RefPtr localTopDocument = this->localTopDocument();
    if (!localTopDocument)
        return completionHandler(false);
    return completionHandler(localTopDocument->loader()->lastNavigationWasAppInitiated());
}

void WebPage::scrollToRect(const WebCore::FloatRect& targetRect, const WebCore::FloatPoint&)
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;
    frameView->setScrollPosition(IntPoint(targetRect.minXMinYCorner()));
}

void WebPage::setContentOffset(std::optional<int> x, std::optional<int> y, WebCore::ScrollIsAnimated animated)
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;

    auto options = WebCore::ScrollPositionChangeOptions::createProgrammatic();
    options.animated = animated;

    frameView->setScrollOffsetWithOptions(x, y, options);
}

void WebPage::scrollToEdge(WebCore::RectEdges<bool> edges, WebCore::ScrollIsAnimated animated)
{
    RefPtr frameView = localMainFrameView();
    if (!frameView)
        return;

    auto options = WebCore::ScrollPositionChangeOptions::createProgrammatic();
    options.animated = animated;
    if (animated == WebCore::ScrollIsAnimated::Yes)
        options.animationCurve = WebCore::documentEdgeScrollAnimationCurve();

    frameView->scrollToEdgeWithOptions(edges, options);
}

#if ENABLE(IMAGE_ANALYSIS) && ENABLE(VIDEO)
void WebPage::beginTextRecognitionForVideoInElementFullScreen(const HTMLVideoElement& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return;

    auto rectInRootView = renderer->videoBoxInMainFrameView();
    if (rectInRootView.isEmpty())
        return;

    m_elementIsPerformingTextRecognitionInElementFullScreen = element.identifier();
    element.bitmapImageForCurrentTime()->whenSettled(RunLoop::mainSingleton(), [weakThis = WeakPtr { *this }, rectInRootView, identifier = element.identifier()](auto&& result) {
        if (!result)
            return;
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis || protectedThis->m_elementIsPerformingTextRecognitionInElementFullScreen != identifier)
            return;
        if (auto handle = protect(*result)->createHandle())
            protectedThis->send(Messages::WebPageProxy::BeginTextRecognitionForVideoInElementFullScreen(identifier, WTF::move(*handle), rectInRootView));
        protectedThis->m_elementIsPerformingTextRecognitionInElementFullScreen.reset();
    });
}

void WebPage::cancelTextRecognitionForVideoInElementFullScreen()
{
    m_elementIsPerformingTextRecognitionInElementFullScreen.reset();
    send(Messages::WebPageProxy::CancelTextRecognitionForVideoInElementFullScreen());
}
#endif // ENABLE(IMAGE_ANALYSIS) && ENABLE(VIDEO)


#if ENABLE(IMAGE_ANALYSIS)

void WebPage::shouldAllowRemoveBackground(const ElementContext& context, CompletionHandler<void(bool)>&& completion) const
{
    auto element = elementForContext(context);
    completion(element && !m_elementsToExcludeFromRemoveBackground.contains(*element));
}

#endif

#if HAVE(UIKIT_RESIZABLE_WINDOWS)

void WebPage::setIsWindowResizingEnabled(bool value)
{
    if (m_isWindowResizingEnabled == value)
        return;

    m_isWindowResizingEnabled = value;
    m_viewportConfiguration.setPrefersHorizontalScrollingBelowDesktopViewportWidths(shouldEnableViewportBehaviorsForResizableWindows());
}

#endif // HAVE(UIKIT_RESIZABLE_WINDOWS)

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)

void WebPage::setInteractionRegionsEnabled(bool enable)
{
    WEBPAGE_RELEASE_LOG(Process, "setInteractionRegionsEnabled: enable state = %d for page %p", (int)enable, (void*)m_page.get());
    if (!m_page)
        return;

    m_page->setInteractionRegionsEnabled(enable);
}

#endif // ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)

bool WebPage::handlesPageScaleGesture()
{
#if !ENABLE(PDF_PLUGIN)
    return false;
#else
    RefPtr plugin = mainFramePlugIn();
    return plugin && plugin->pluginHandlesPageScaleFactor();
#endif
}

void WebPage::generateTestReport(RefPtr<StringImpl>&& message, RefPtr<StringImpl>&& group)
{
    if (RefPtr localTopDocument = this->localTopDocument())
        protect(localTopDocument->reportingScope())->generateTestReport(String { WTF::move(message) }, String { WTF::move(group) });
}

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
void WebPage::updateImageAnimationEnabled()
{
    Ref page = *corePage();
    auto imageAnimationEnabled = WebProcess::singleton().imageAnimationEnabled();
    page->setSystemImageAnimationEnabled(imageAnimationEnabled);
    page->setImageAnimationEnabled(imageAnimationEnabled);
}

void WebPage::pauseAllAnimations(CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->setImageAnimationEnabled(false);
    completionHandler();
}

void WebPage::playAllAnimations(CompletionHandler<void()>&& completionHandler)
{
    protect(corePage())->setImageAnimationEnabled(true);
    completionHandler();
}
#endif // ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)

#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
void WebPage::updateVideoAutoplayPreviewsEnabled()
{
    protect(corePage())->setVideoAutoplayPreviewsEnabled(WebProcess::singleton().videoAutoplayPreviewsEnabled());
}
#endif // ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
void WebPage::updatePrefersNonBlinkingCursor()
{
    if (RefPtr page = corePage()) {
        page->setPrefersNonBlinkingCursor(WebProcess::singleton().prefersNonBlinkingCursor());
        page->forEachDocument([&](auto& document) {
            document.selection().setPrefersNonBlinkingCursor(WebProcess::singleton().prefersNonBlinkingCursor());
        });
    }
}
#endif

bool WebPage::isUsingUISideCompositing() const
{
#if PLATFORM(COCOA)
    return true;
#else
    return false;
#endif
}

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

void WebPage::setLinkDecorationFilteringData(Vector<WebCore::LinkDecorationFilteringData>&& stringsMoveIn)
{
    const auto strings = WTF::move(stringsMoveIn);
    m_internals->linkDecorationFilteringData.clear();

    for (auto& data : strings) {
        if (data.linkDecoration.isNull()) {
            WEBPAGE_RELEASE_LOG_ERROR(ResourceLoadStatistics, "Unable to set link decoration filtering data (invalid key)");
            ASSERT_NOT_REACHED();
            continue;
        }

        auto it = m_internals->linkDecorationFilteringData.ensure(data.linkDecoration, [] {
            return Internals::LinkDecorationFilteringConditionals { };
        }).iterator;

        if (!data.domain.isEmpty()) {
            it->value.domains.add(data.domain);
        }

        if (!data.path.isEmpty())
            it->value.paths.append(data.path);
    }
}

void WebPage::setAllowedQueryParametersForAdvancedPrivacyProtections(Vector<LinkDecorationFilteringData>&& allowStringsMoveIn)
{
    const auto allowStrings = WTF::move(allowStringsMoveIn);
    m_internals->allowedQueryParametersForAdvancedPrivacyProtections.clear();
    for (auto& data : allowStrings) {
        if (data.domain.string().isNull())
            continue;

        m_internals->allowedQueryParametersForAdvancedPrivacyProtections.ensure(data.domain, [&] {
            return HashSet<String> { };
        }).iterator->value.add(data.linkDecoration);
    }
}

void WebPage::setDocumentURLMutationData(Vector<WebCore::DocumentURLMutationData>&& rules)
{
    m_internals->documentURLMutationData = WTF::move(rules);
    WEBPAGE_RELEASE_LOG(ResourceLoadStatistics, "setDocumentURLMutationData: %zu rules", m_internals->documentURLMutationData.size());
}

#endif // ENABLE(ADVANCED_PRIVACY_PROTECTIONS)

bool WebPage::shouldSkipDecidePolicyForResponse(const WebCore::ResourceResponse& response) const
{
    if (!m_skipDecidePolicyForResponseIfPossible)
        return false;

    auto statusCode = response.httpStatusCode();
    if (statusCode == httpStatus204NoContent || statusCode >= httpStatus400BadRequest)
        return false;

    if (response.mimeType() != "text/html"_s)
        return false;

    if (response.url().protocolIsFile())
        return false;

    // Only the UI process determines these policies.
    if (response.httpHeaderFields().contains(HTTPHeaderName::DocumentIsolationPolicy) || response.httpHeaderFields().contains(HTTPHeaderName::OriginAgentCluster))
        return false;

    // The UI process checks that a document in a process for documents with a Document-Isolation-Policy has one.
    if (ScriptExecutionContext::crossOriginMode() == CrossOriginMode::Isolated && m_page->settings().documentIsolationPolicyEnabled() && m_page->settings().siteIsolationEnabled())
        return false;

    if (const Vector components = response.httpHeaderField(HTTPHeaderName::ContentDisposition).split(';'); !components.isEmpty() && equalIgnoringASCIICase(components[0].trim(isASCIIWhitespaceWithoutFF<char16_t>), "attachment"_s))
        return false;

    return true;
}

const Logger& WebPage::logger() const
{
    if (!m_logger) {
        m_logger = Logger::create(this);
        m_logger->setEnabled(this, isAlwaysOnLoggingAllowed());
    }

    return *m_logger;
}

uint64_t WebPage::logIdentifier() const
{
    return intHash(m_identifier.toUInt64());
}

void WebPage::useRedirectionForCurrentNavigation(WebCore::ResourceResponse&& response)
{
    RefPtr localMainFrame = this->localMainFrame();
    if (!localMainFrame) {
        WEBPAGE_RELEASE_LOG_ERROR(Loading, "WebPage::useRedirectionForCurrentNavigation failed without frame");
        return;
    }

    RefPtr loader = localMainFrame->loader().policyDocumentLoader();
    if (!loader)
        loader = localMainFrame->loader().provisionalDocumentLoader();

    if (!loader) {
        WEBPAGE_RELEASE_LOG_ERROR(Loading, "WebPage::useRedirectionForCurrentNavigation failed without loader");
        return;
    }

    if (RefPtr resourceLoader = loader->mainResourceLoader()) {
        WEBPAGE_RELEASE_LOG(Loading, "WebPage::useRedirectionForCurrentNavigation to network process");
        protect(WebProcess::singleton().ensureNetworkProcessConnection().connection())->send(Messages::NetworkConnectionToWebProcess::UseRedirectionForCurrentNavigation(*resourceLoader->identifier(), response), 0);
        return;
    }

    WEBPAGE_RELEASE_LOG(Loading, "WebPage::useRedirectionForCurrentNavigation as substiute data");
    loader->setRedirectionAsSubstituteData(WTF::move(response));
}

void WebPage::dispatchLoadEventToFrameOwnerElement(WebCore::FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;

    RefPtr coreRemoteFrame = frame->coreRemoteFrame();
    if (!coreRemoteFrame)
        return;

    if (RefPtr ownerElement = coreRemoteFrame->ownerElement())
        ownerElement->dispatchEvent(Event::create(eventNames().loadEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void WebPage::renderFallbackContentInFrameOwnerElement(WebCore::FrameIdentifier frameID)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame || frame->page() != this)
        return;

    RefPtr coreFrame = frame->coreFrame();
    if (!coreFrame)
        return;

    if (RefPtr objectElement = dynamicDowncast<HTMLObjectElement>(coreFrame->ownerElement()))
        objectElement->renderFallbackContent();
}

void WebPage::addResourceTimingFromSubframe(WebCore::FrameIdentifier childFrameID, WebCore::ResourceTiming&& resourceTiming)
{
    RefPtr childFrame = WebProcess::singleton().webFrame(childFrameID);
    if (!childFrame)
        return;

    RefPtr coreChildFrame = childFrame->coreFrame();
    if (!coreChildFrame)
        return;

    RefPtr localFrame = dynamicDowncast<WebCore::LocalFrame>(coreChildFrame->tree().parent());
    if (!localFrame || !localFrame->document())
        return;

    if (RefPtr ownerElement = coreChildFrame->ownerElement())
        resourceTiming.overrideInitiatorType(ownerElement->localName());

    WebCore::ResourceTimingInformation::addResourceTimingToDocument(*protect(localFrame->document()), WTF::move(resourceTiming));
}

void WebPage::frameWasFocusedInAnotherProcess(std::optional<WebCore::FrameIdentifier>&& frameID)
{
    RefPtr frame = frameID ? WebProcess::singleton().webFrame(*frameID) : nullptr;
    RefPtr coreFrame = frame ? frame->coreFrame() : nullptr;
    CheckedRef focusController { corePage()->focusController() };
    if (RefPtr oldFrame = focusController->localFocusedFrame(); oldFrame && oldFrame != coreFrame) {
        if (RefPtr remoteFrame = dynamicDowncast<WebCore::RemoteFrame>(coreFrame))
            focusController->remoteFrameWillGainFocus(*remoteFrame);
        focusController->setFocusedElement(nullptr, oldFrame.get());
        if (focusController->focusedFrame() != oldFrame.get())
            return;
        // A blur handler refocused an element in oldFrame without broadcasting, since the focused
        // frame didn't change. Reassert it so the refocus wins over the other process's focus.
        if (RefPtr oldDocument = oldFrame->document(); oldDocument && oldDocument->focusedElement()) {
            send(Messages::WebPageProxy::FocusedFrameChanged(oldFrame->frameID()));
            return;
        }
    }
    focusController->setFocusedFrame(coreFrame.get(), WebCore::BroadcastFocusedFrame::No);
}

void WebPage::focusedFrameProcessDidTerminate(WebCore::FrameIdentifier frameID)
{
    CheckedRef focusController { corePage()->focusController() };
    if (RefPtr focusedFrame = focusController->focusedFrame(); focusedFrame && focusedFrame->frameID() == frameID)
        focusController->setFocusedFrame(nullptr, WebCore::BroadcastFocusedFrame::No);
}

void WebPage::remotePostMessage(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts& message, std::optional<WebCore::UserGestureTokenData>&& userGestureToken, Vector<Vector<WebCore::RemoteMessageCallFrame>>&& senderStackTrace)
{
    remotePostMessageInternal(source, sourceOrigin, target, WTF::move(targetOrigin), message, WTF::move(userGestureToken), WTF::move(senderStackTrace), { });
}

void WebPage::remotePostMessageAndNotifyWhenDispatched(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts& message, std::optional<WebCore::UserGestureTokenData>&& userGestureToken, Vector<Vector<WebCore::RemoteMessageCallFrame>>&& senderStackTrace, CompletionHandler<void()>&& completionHandler)
{
    CompletionHandlerCallingScope didDispatch { [completionHandler = WTF::move(completionHandler)] mutable {
        if (RefPtr networkProcessConnection = WebProcess::singleton().existingNetworkProcessConnection()) {
            networkProcessConnection->connection().sendWithAsyncReply(Messages::NetworkConnectionToWebProcess::FlushNetworkProcessIPC(), WTF::move(completionHandler));
            return;
        }
        completionHandler();
    } };

    remotePostMessageInternal(source, sourceOrigin, target, WTF::move(targetOrigin), message, WTF::move(userGestureToken), WTF::move(senderStackTrace), WTF::move(didDispatch));
}

void WebPage::remotePostMessageInternal(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts& message, std::optional<WebCore::UserGestureTokenData>&& userGestureToken, Vector<Vector<WebCore::RemoteMessageCallFrame>>&& senderStackTrace, CompletionHandlerCallingScope&& didDispatch)
{
    RefPtr targetFrame = WebProcess::singleton().webFrame(target);
    if (!targetFrame || targetFrame->page() != this)
        return;

    if (!targetFrame->coreLocalFrame())
        return;

    RefPtr targetWindow = targetFrame->coreLocalFrame()->window();
    if (!targetWindow)
        return;

    RefPtr targetCoreFrame = targetWindow->frame();
    if (!targetCoreFrame)
        return;

    RefPtr sourceFrame = WebProcess::singleton().webFrame(source);
    RefPtr sourceWindow = sourceFrame && sourceFrame->coreFrame() ? &sourceFrame->coreFrame()->windowProxy() : nullptr;

    CheckedRef script = targetCoreFrame->script();
    auto globalObject = script->globalObject(WebCore::mainThreadNormalWorldSingleton());
    if (!globalObject)
        return;

    targetWindow->postMessageFromRemoteFrame(*globalObject, WTF::move(sourceWindow), sourceOrigin, WTF::move(targetOrigin), message, WTF::move(userGestureToken), senderStackTrace, WTF::move(didDispatch));
}

void WebPage::renderTreeAsTextForTesting(WebCore::FrameIdentifier frameID, uint64_t baseIndent, OptionSet<WebCore::RenderAsTextFlag> behavior, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing in web process\n"_s);
    }

    RefPtr coreLocalFrame = webFrame->coreLocalFrame();
    if (!coreLocalFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing LocalFrame in web process\n"_s);
    }

    CheckedPtr renderer = coreLocalFrame->contentRenderer();
    if (!renderer) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing RenderView in web process\n"_s);
    }

    auto ts = WebCore::createTextStream(*renderer);
    ts.setIndent(baseIndent);
    WebCore::externalRepresentationForLocalFrame(ts, *coreLocalFrame, behavior);
    completionHandler(ts.release());
}

void WebPage::layerTreeAsTextForTesting(WebCore::FrameIdentifier frameID, uint64_t baseIndent, OptionSet<WebCore::LayerTreeAsTextOptions> options, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing in web process\n"_s);
    }

    RefPtr coreLocalFrame = webFrame->coreLocalFrame();
    if (!coreLocalFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing LocalFrame in web process\n"_s);
    }

    CheckedPtr renderer = coreLocalFrame->contentRenderer();
    if (!renderer) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing RenderView in web process\n"_s);
    }

    auto ts = WebCore::createTextStream(*renderer);
    ts << protect(protect(coreLocalFrame->contentRenderer())->compositor())->layerTreeAsText(options, baseIndent);
    completionHandler(ts.release());
}

void WebPage::frameTextForTesting(WebCore::FrameIdentifier frameID, CompletionHandler<void(String&&)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame) {
        ASSERT_NOT_REACHED();
        return completionHandler("Test Error - WebFrame missing in web process\n"_s);
    }
    constexpr bool includeSubframes { true };
    completionHandler(webFrame->frameTextForTesting(includeSubframes));
}

void WebPage::requestAllTextAndRects(CompletionHandler<void(Vector<std::pair<String, WebCore::FloatRect>>&&)>&& completion)
{
    RefPtr page = corePage();
    if (!page)
        return completion({ });

    completion(WTF::map(TextExtraction::extractAllTextAndRects(*page), [](auto&& textAndRect) {
        return std::pair { WTF::move(textAndRect.first), textAndRect.second.raw() };
    }));
}

void WebPage::requestTargetedElement(TargetedElementRequest&& request, CompletionHandler<void(Vector<WebCore::TargetedElementInfo>&&)>&& completion)
{
    RefPtr page = corePage();
    if (!page)
        return completion({ });

    completion(protect(page->elementTargetingController())->findTargets(WTF::move(request)));
}

void WebPage::requestTargetedElementsForText(TargetedElementRequest&& request, CompletionHandler<void(WebCore::TargetedTextSearchResult&&)>&& completion)
{
    RefPtr page = corePage();
    if (!page || !std::holds_alternative<String>(request.data))
        return completion({ });

    completion(protect(page->elementTargetingController())->searchTextInLocalFrames(WTF::move(request)));
}

void WebPage::requestTargetedFrameContent(Vector<WebCore::FrameIdentifier>&& frameIDsMoveIn, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, WebCore::TargetedFrameContent>&&)>&& completion)
{
    const auto frameIDs = WTF::move(frameIDsMoveIn);
    RefPtr page = corePage();
    if (!page)
        return completion({ });

    HashMap<WebCore::FrameIdentifier, WebCore::TargetedFrameContent> contentByFrame;
    for (auto frameID : frameIDs) {
        RefPtr webFrame = WebFrame::webFrame(frameID);
        RefPtr localFrame = webFrame ? webFrame->coreLocalFrame() : nullptr;
        if (!localFrame || localFrame->page() != page.get())
            continue;

        if (auto content = protect(page->elementTargetingController())->contentForLocalFrame(*localFrame))
            contentByFrame.add(frameID, WTF::move(*content));
    }

    completion(WTF::move(contentByFrame));
}

void WebPage::requestAllTargetableElements(float hitTestInterval, CompletionHandler<void(Vector<Vector<WebCore::TargetedElementInfo>>&&)>&& completion)
{
    RefPtr page = corePage();
    if (!page)
        return completion({ });

    completion(protect(page->elementTargetingController())->findAllTargets(hitTestInterval));
}

void WebPage::hasTextExtractionFilterRules(CompletionHandler<void(bool)>&& completion)
{
    completion(!m_textExtractionFilterRules.isEmpty());
}

void WebPage::updateTextExtractionFilterRules(Vector<WebCore::TextExtraction::FilterRuleData>&& ruleData)
{
    m_textExtractionFilterRules = TextExtraction::extractRules(WTF::move(ruleData));
    m_textExtractionFilterPage = nullptr;
}

void WebPage::applyTextExtractionFilter(const String& input, CompletionHandler<void(const String&)>&& completion)
{
    if (m_textExtractionFilterRules.isEmpty())
        return completion(input);

    RefPtr mainFrame = corePage() ? corePage()->localMainFrame() : nullptr;
    RefPtr document = mainFrame ? mainFrame->document() : nullptr;
    auto documentURL = document ? document->url() : URL { };

    if (!m_textExtractionFilterPage)
        m_textExtractionFilterPage = TextExtraction::createScriptFilteringPage();

    TextExtraction::applyScriptFilteringRules(input, documentURL, m_textExtractionFilterRules, protect(*m_textExtractionFilterPage), WTF::move(completion));
}

template<typename T> T WebPage::contentsToRootView(WebCore::FrameIdentifier frameID, T geometry)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return geometry;

    RefPtr coreFrame = webFrame->coreFrame();
    if (!coreFrame) {
        ASSERT_NOT_REACHED();
        return geometry;
    }

    RefPtr view = coreFrame->virtualView();
    if (!view) {
        ASSERT_NOT_REACHED();
        return geometry;
    }

    return view->contentsToRootView(geometry);
}

template<typename T> T WebPage::rootViewToContents(WebCore::FrameIdentifier frameID, T geometry)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return geometry;

    RefPtr coreFrame = webFrame->coreFrame();
    if (!coreFrame) {
        ASSERT_NOT_REACHED();
        return geometry;
    }

    RefPtr view = coreFrame->virtualView();
    if (!view) {
        ASSERT_NOT_REACHED();
        return geometry;
    }

    return view->rootViewToContents(geometry);
}

void WebPage::contentsToMainFrameViewRect(FrameIdentifier frameID, FloatRect rect, CompletionHandler<void(FloatRect)>&& completionHandler)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = webFrame ? webFrame->coreFrame() : nullptr;
    RefPtr view = coreFrame ? coreFrame->virtualView() : nullptr;

    if (!view) {
        completionHandler(rect);
        return;
    }
    completionHandler(view->contentsToMainFrameView(rect));
}

RefPtr<InjectedBundleScriptWorld> WebPage::scriptWorldForContentWorld(const ContentWorldData& worldData)
{
    m_userContentController->addContentWorldIfNecessary(worldData);
    return m_userContentController->worldForIdentifier(worldData.identifier);
}

void WebPage::hitTestAtPoint(WebCore::FrameIdentifier frameID, WebCore::FloatPoint point, const ContentWorldData& worldData, CompletionHandler<void(NodeHitTestResult)>&& completionHandler)
{
    RefPtr frame = WebFrame::webFrame(frameID);
    if (!frame)
        return completionHandler({ HitTestAtPointError::FrameNotFound });

    auto options = WebFrame::defaultHitTestRequestTypes();
    options.remove(HitTestRequest::Type::AllowChildFrameContent);
    options.add(HitTestRequest::Type::SkipTransformToRootFrameCoordinates);
    RefPtr result = frame->hitTest(roundedIntPoint(point), options);
    if (!result)
        return completionHandler({ HitTestAtPointError::FrameNotFound });

    RefPtr node = result->coreHitTestResult().innerNonSharedNode();
    if (!node)
        return completionHandler({ NodeHitTestResult::HitNode { std::nullopt, makeWebHitTestResultData(result->coreHitTestResult(), false) } });

    if (RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(node.get())) {
        if (RefPtr contentFrame = frameOwner->contentFrame()) {
            auto transformedCoordinates = rootViewToContents(contentFrame->frameID(), contentsToRootView(frameID, point));
            switch (contentFrame->frameType()) {
            case Frame::FrameType::Remote:
                return completionHandler( { NodeHitTestResult::RemoteFrameInfo { contentFrame->frameID(), transformedCoordinates } });
            case Frame::FrameType::Local:
                return hitTestAtPoint(contentFrame->frameID(), transformedCoordinates, worldData, WTF::move(completionHandler));
            }
        }
    }

    RefPtr nodeFrame = node->document().frame();
    if (!nodeFrame)
        return completionHandler({ HitTestAtPointError::Unknown });

    RefPtr nodeWebFrame = WebFrame::fromCoreFrame(*nodeFrame);
    if (!nodeWebFrame)
        return completionHandler({ HitTestAtPointError::Unknown });

    m_userContentController->addContentWorldIfNecessary(worldData);
    RefPtr world = m_userContentController->worldForIdentifier(worldData.identifier);
    if (!world)
        return completionHandler({ HitTestAtPointError::Unknown });

    auto handleAndInfo = nodeWebFrame->createAndPrepareToSendJSHandle(*node, *world);
    if (!handleAndInfo)
        return completionHandler({ HitTestAtPointError::Unknown });

    completionHandler({ NodeHitTestResult::HitNode { WTF::move(handleAndInfo->second), makeWebHitTestResultData(result->coreHitTestResult(), false) } });
}

void WebPage::adjustVisibilityForTargetedElements(Vector<TargetedElementAdjustment>&& adjustments, CompletionHandler<void(bool)>&& completion)
{
    RefPtr page = corePage();
    completion(page && protect(page->elementTargetingController())->adjustVisibility(WTF::move(adjustments)));
}

void WebPage::resetVisibilityAdjustmentsForTargetedElements(const Vector<TargetedElementIdentifiers>& identifiers, CompletionHandler<void(bool)>&& completion)
{
    RefPtr page = corePage();
    completion(page && protect(page->elementTargetingController())->resetVisibilityAdjustments(identifiers));
}

void WebPage::takeSnapshotForTargetedElement(NodeIdentifier nodeID, ScriptExecutionContextIdentifier documentID, CompletionHandler<void(std::optional<ShareableBitmapHandle>&&)>&& completion)
{
    RefPtr page = corePage();
    if (!page)
        return completion({ });

    RefPtr image = protect(page->elementTargetingController())->snapshotIgnoringVisibilityAdjustment(nodeID, documentID);
    if (!image)
        return completion({ });

    auto bitmap = ShareableBitmap::create({ IntSize { image->size() } });
    if (!bitmap)
        return completion({ });

    auto context = bitmap->createGraphicsContext();
    if (!context)
        return completion({ });

    context->drawNativeImage(*image);
    completion(bitmap->createHandle(SharedMemory::Protection::ReadOnly));
}

void WebPage::takeRemoteSnapshotForTargetedElement(NodeIdentifier nodeID, ScriptExecutionContextIdentifier documentID, RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS)
    ASSERT(m_page->settings().remoteSnapshottingEnabled());
    Ref callback = MainRunLoopSuccessCallbackAggregator::create(failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler)));

    bool painted = protect(m_page->elementTargetingController())->paintSnapshotIgnoringVisibilityAdjustment(nodeID, documentID, [&](LocalFrame& mainFrame, Element& element, const IntRect& elementRect) {
        float scaleFactor = m_page->deviceScaleFactor() * (m_page->delegatesScaling() ? m_page->pageScaleFactor() : 1);
        auto elementBitmapSize = calculateImageBufferBackendSize(elementRect.size(), scaleFactor);
        recordRemoteSnapshot(snapshotIdentifier, mainFrame.frameID(), RemoteSnapshotRole::Root, RenderingMode::DisplayList, IntRect { { }, elementBitmapSize }, { 1, 1 }, elementBitmapSize, callback.copyRef(), [&](GraphicsContext& context) {
            context.applyDeviceScaleFactor(scaleFactor);
            context.translate(-elementRect.location());
            protect(mainFrame.view())->paintContentsForSnapshot(context, elementRect, &element, LocalFrameView::IncludeSelection, LocalFrameView::DocumentCoordinates);
        });
    });
    if (!painted)
        callback->failed();
#else
    UNUSED_PARAM(nodeID);
    UNUSED_PARAM(documentID);
    UNUSED_PARAM(snapshotIdentifier);
    completionHandler(false);
#endif
}

void WebPage::snapshotCSSPageBoxesForTesting(const IntSize& defaultPageBoxSize, int defaultPageMargin, Vector<std::pair<unsigned, unsigned>>&& pageRanges, CompletionHandler<void(std::optional<ShareableBitmapHandle>&&)>&& completionHandler)
{
    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    if (!coreFrame)
        return completionHandler({ });

    // FIXME: Dispatch beforeprint and afterprint, as beginPrinting() does, and wait for loads that printing starts (rdar://191464243).
    Ref printContext = PrintContext::create(coreFrame.get());
    auto snapshotSize = printContext->beginCSSPageBoxes(defaultPageBoxSize, defaultPageMargin, pageRanges);
    if (snapshotSize.isEmpty())
        return completionHandler({ });

    auto snapshot = WebImage::create(snapshotSize, ImageOption::Shareable, ColorSpace::SRGB(), &m_page->chrome().client());
    if (!snapshot->context())
        return completionHandler({ });

    printContext->spoolCSSPageBoxes(*snapshot->context());
    printContext->end();
    completionHandler(snapshot->createHandle(SharedMemory::Protection::ReadOnly));
}

void WebPage::remoteSnapshotCSSPageBoxesForTesting(const IntSize& defaultPageBoxSize, int defaultPageMargin, Vector<std::pair<unsigned, unsigned>>&& pageRanges, RemoteSnapshotIdentifier snapshotIdentifier, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS)
    ASSERT(m_page->settings().remoteSnapshottingEnabled());
    completionHandler = failRemoteSnapshotIfRootFails(snapshotIdentifier, WTF::move(completionHandler));

    RefPtr coreFrame = m_mainFrame->coreLocalFrame();
    if (!coreFrame)
        return completionHandler(false);

    // FIXME: Dispatch beforeprint and afterprint, as beginPrinting() does, and wait for loads that printing starts (rdar://191464243).
    Ref printContext = PrintContext::create(coreFrame.get());
    auto snapshotSize = printContext->beginCSSPageBoxes(defaultPageBoxSize, defaultPageMargin, pageRanges);
    if (snapshotSize.isEmpty())
        return completionHandler(false);

    recordRemoteSnapshot(snapshotIdentifier, coreFrame->frameID(), RemoteSnapshotRole::Root, RenderingMode::DisplayList, IntRect { { }, snapshotSize }, { 1, 1 }, snapshotSize, MainRunLoopSuccessCallbackAggregator::create(WTF::move(completionHandler)), [&](GraphicsContext& context) {
        printContext->spoolCSSPageBoxes(context);
    });
    // Frames in other processes record themselves after recordRemoteSnapshot() asks them to, so they must still be printing then.
    printContext->end();
#else
    UNUSED_PARAM(defaultPageBoxSize);
    UNUSED_PARAM(defaultPageMargin);
    UNUSED_PARAM(pageRanges);
    UNUSED_PARAM(snapshotIdentifier);
    completionHandler(false);
#endif
}

void WebPage::numberOfVisibilityAdjustmentRects(CompletionHandler<void(uint64_t)>&& completion)
{
    RefPtr page = corePage();
    completion(page ? protect(page->elementTargetingController())->numberOfVisibilityAdjustmentRects() : 0);
}

#if HAVE(SPATIAL_TRACKING_LABEL)
void WebPage::setDefaultSpatialTrackingLabel(const String& label)
{
    if (RefPtr page = corePage())
        page->setDefaultSpatialTrackingLabel(label);
}
#endif

void WebPage::startObservingNowPlayingMetadata()
{
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    RefPtr sessionManager = mediaSessionManager();
    if (!sessionManager || m_nowPlayingMetadataObserver)
        return;

    m_nowPlayingMetadataObserver = NowPlayingMetadataObserver::create([weakThis = WeakPtr { *this }](auto& metadata) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->send(Messages::WebPageProxy::NowPlayingMetadataChanged { metadata });
    });

    sessionManager->addNowPlayingMetadataObserver(Ref { *m_nowPlayingMetadataObserver });
#endif
}

void WebPage::stopObservingNowPlayingMetadata()
{
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    RefPtr nowPlayingMetadataObserver = std::exchange(m_nowPlayingMetadataObserver, nullptr);
    if (!nowPlayingMetadataObserver)
        return;

    if (RefPtr sessionManager = mediaSessionManager())
        sessionManager->removeNowPlayingMetadataObserver(*nowPlayingMetadataObserver);
#endif
}

void WebPage::didAdjustVisibilityWithSelectors(Vector<String>&& selectors)
{
    send(Messages::WebPageProxy::DidAdjustVisibilityWithSelectors(WTF::move(selectors)));
}

void WebPage::frameNameWasChangedInAnotherProcess(FrameIdentifier frameID, const String& frameName)
{
    RefPtr webFrame = WebProcess::singleton().webFrame(frameID);
    if (!webFrame)
        return;
    if (RefPtr coreFrame = webFrame->coreFrame())
        coreFrame->tree().setSpecifiedName(AtomString(frameName));
}

void WebPage::updateLastNodeBeforeWritingSuggestions(const KeyboardEvent& event)
{
    if (event.type() != eventNames().keydownEvent)
        return;

    if (RefPtr frame = corePage()->focusController().focusedOrMainFrame())
        m_lastNodeBeforeWritingSuggestions = protect(frame->editor())->nodeBeforeWritingSuggestions();
}

void WebPage::didAddOrRemoveViewportConstrainedObjects()
{
    m_needsFixedContainerEdgesUpdate = true;

#if PLATFORM(IOS_FAMILY)
    scheduleLayoutViewportHeightExpansionUpdate();
#endif
}

void WebPage::addReasonsToDisallowLayoutViewportHeightExpansion(OptionSet<DisallowLayoutViewportHeightExpansionReason> reasons)
{
    bool wasEmpty = m_disallowLayoutViewportHeightExpansionReasons.isEmpty();
    m_disallowLayoutViewportHeightExpansionReasons.add(reasons);

    if (!m_page->settings().layoutViewportHeightExpansionFactor())
        return;

    if (wasEmpty && !m_disallowLayoutViewportHeightExpansionReasons.isEmpty())
        send(Messages::WebPageProxy::SetAllowsLayoutViewportHeightExpansion(false));
}

void WebPage::removeReasonsToDisallowLayoutViewportHeightExpansion(OptionSet<DisallowLayoutViewportHeightExpansionReason> reasons)
{
    bool wasEmpty = m_disallowLayoutViewportHeightExpansionReasons.isEmpty();
    m_disallowLayoutViewportHeightExpansionReasons.remove(reasons);

    if (!m_page->settings().layoutViewportHeightExpansionFactor())
        return;

    if (!wasEmpty && m_disallowLayoutViewportHeightExpansionReasons.isEmpty())
        send(Messages::WebPageProxy::SetAllowsLayoutViewportHeightExpansion(true));
}

void WebPage::simulateClickOverFirstMatchingTextInViewportWithUserInteraction(const String& targetText, CompletionHandler<void(bool)>&& completion)
{
    ASSERT(!targetText.isEmpty());

    RefPtr localMainFrame = m_mainFrame->coreLocalFrame();
    if (!localMainFrame)
        return completion(false);

    RefPtr view = localMainFrame->view();
    if (!view)
        return completion(false);

    RefPtr document = localMainFrame->document();
    if (!document)
        return completion(false);

    RefPtr bodyElement = document->body();
    if (!bodyElement)
        return completion(false);

    struct Candidate {
        Ref<HTMLElement> target;
        IntPoint location;
    };

    Vector<Candidate> candidates;

    auto removeNonHitTestableCandidates = [&] {
        candidates.removeAllMatching([&](auto& targetAndLocation) {
            auto& [target, location] = targetAndLocation;
            auto result = localMainFrame->eventHandler().hitTestResultAtPoint(location, {
                HitTestRequest::Type::ReadOnly,
                HitTestRequest::Type::Active,
            });
            RefPtr innerNode = result.innerNonSharedNode();
            return !innerNode || !target->isShadowIncludingInclusiveAncestorOf(innerNode.get());
        });
    };

    static constexpr OptionSet findOptions = {
        FindOption::CaseInsensitive,
        FindOption::AtWordStarts,
        FindOption::TreatMedialCapitalAsWordStart,
        FindOption::DoNotRevealSelection,
        FindOption::DoNotSetSelection,
    };

    auto unobscuredContentRect = view->unobscuredContentRect();
    auto searchRange = makeRangeSelectingNodeContents(*bodyElement);
    while (is_lt(treeOrder<ComposedTree>(searchRange.start, searchRange.end))) {
        auto range = findPlainText(searchRange, targetText, findOptions);

        if (range.collapsed())
            break;

        searchRange.start = range.end;

        RefPtr target = [&] -> RefPtr<HTMLElement> {
            for (RefPtr ancestor = range.start.container.ptr(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
                RefPtr element = dynamicDowncast<HTMLElement>(*ancestor);
                if (!element)
                    continue;

                if (element->willRespondToMouseClickEvents() || element->isLink())
                    return element;
            }
            return { };
        }();

        if (!target)
            continue;

        auto textRects = RenderObject::absoluteBorderAndTextRects(range, {
            RenderObject::BoundingRectBehavior::RespectClipping,
            RenderObject::BoundingRectBehavior::UseVisibleBounds,
            RenderObject::BoundingRectBehavior::IgnoreTinyRects,
            RenderObject::BoundingRectBehavior::IgnoreEmptyTextSelections,
        });

        auto indexOfFirstRelevantTextRect = textRects.findIf([&](auto& textRect) {
            return unobscuredContentRect.intersects(enclosingIntRect(textRect));
        });

        if (indexOfFirstRelevantTextRect == notFound)
            continue;

        candidates.append({ target.releaseNonNull(), roundedIntPoint(textRects[indexOfFirstRelevantTextRect].center()) });
    }

    removeNonHitTestableCandidates();
    WEBPAGE_RELEASE_LOG(MouseHandling, "Simulating click - found %zu candidate(s) from visible text", candidates.size());

    if (candidates.isEmpty()) {
        // Fall back to checking DOM attributes and accessibility labels.
        auto hitTestResult = HitTestResult { LayoutRect { unobscuredContentRect } };
        document->hitTest({ HitTestSource::User, { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::CollectMultipleElements } }, hitTestResult);
        for (auto& node : hitTestResult.listBasedTestResult()) {
            RefPtr element = dynamicDowncast<HTMLElement>(node);
            if (!element)
                continue;

            bool isCandidate = false;
            if (auto ariaLabel = element->attributeWithoutSynchronization(HTMLNames::aria_labelAttr); !ariaLabel.isEmpty())
                isCandidate = containsPlainText(ariaLabel.string(), targetText, findOptions);

            if (!isCandidate) {
                if (RefPtr input = dynamicDowncast<HTMLInputElement>(element); input && (input->isSubmitButton() || input->isTextButton())) {
                    if (auto value = input->visibleValue(); !value.isEmpty())
                        isCandidate = containsPlainText(value, targetText, findOptions);
                }
            }

            if (!isCandidate)
                continue;

            if (auto rendererAndBounds = element->boundingAbsoluteRectWithoutLayout())
                candidates.append({ element.releaseNonNull(), enclosingIntRect(rendererAndBounds->second).center() });
        }

        removeNonHitTestableCandidates();
        WEBPAGE_RELEASE_LOG(MouseHandling, "Simulating click - found %zu candidate(s) from DOM attributes", candidates.size());
    }

    if (candidates.isEmpty()) {
        WEBPAGE_RELEASE_LOG(MouseHandling, "Simulating click - no matches found");
        return completion(false);
    }

    if (candidates.size() > 1) {
        WEBPAGE_RELEASE_LOG(MouseHandling, "Simulating click - too many matches found (%zu)", candidates.size());
        // FIXME: We'll want to add a way to disambiguate between multiple matches in the future. For now, just exit without
        // trying to simulate a click.
        return completion(false);
    }

    Borrow borrowedCandidates = candidates;
    auto& [target, location] = borrowedCandidates->first();

    SetForScope userIsInteractingChange { m_userIsInteracting, true };

    auto locationInWindow = view->contentsToWindow(location);
    auto makeSyntheticEvent = [&](PlatformEvent::Type type) -> PlatformMouseEvent {
        return { locationInWindow, locationInWindow, MouseButton::Left, type, 1, { }, MonotonicTime::now(), ForceAtClick, SyntheticClickType::OneFingerTap, MouseEventInputSource::Default, mousePointerID };
    };

    WEBPAGE_RELEASE_LOG(MouseHandling, "Simulating click - dispatching events");
    localMainFrame->eventHandler().handleMousePressEvent(makeSyntheticEvent(PlatformEvent::Type::MousePressed)).wasHandled();
    if (m_isClosed)
        return completion(false);

    localMainFrame->eventHandler().handleMouseReleaseEvent(makeSyntheticEvent(PlatformEvent::Type::MouseReleased)).wasHandled();
    completion(true);
}

#if ENABLE(MEDIA_STREAM)
void WebPage::updateCaptureState(const WebCore::Document& document, bool isActive, WebCore::MediaProducerMediaCaptureKind kind, CompletionHandler<void(std::optional<WebCore::Exception>&&)>&& completionHandler)
{
    RefPtr frame = document.frame();
    if (!frame) {
        completionHandler(WebCore::Exception { ExceptionCode::InvalidStateError, "no frame available"_s });
        return;
    }

    RefPtr webFrame = WebFrame::fromCoreFrame(*frame);
    ASSERT(webFrame);

    sendWithAsyncReply(Messages::WebPageProxy::ValidateCaptureStateUpdate(UserMediaRequestIdentifier::generate(), document.clientOrigin(), webFrame->info(), isActive, kind), [weakThis = WeakPtr { *this }, isActive, kind, completionHandler = WTF::move(completionHandler)] (auto&& error) mutable {
        completionHandler(WTF::move(error));
        if (error)
            return;

        RefPtr webPage = weakThis.get();
        RefPtr page = webPage ? webPage->corePage() : nullptr;
        if (page)
            page->updateCaptureState(isActive, kind);
    });
}
#endif

void WebPage::updateOpener(WebCore::FrameIdentifier frameID, std::optional<WebCore::FrameIdentifier> newOpenerIdentifier)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    if (!frame)
        return;
    RefPtr coreFrame = frame->coreFrame();
    if (!coreFrame)
        return;

    if (!newOpenerIdentifier) {
        coreFrame->disownOpener(WebCore::Frame::NotifyUIProcess::No);
        if (RefPtr provisionalFrame = frame->provisionalFrame())
            provisionalFrame->disownOpener(WebCore::Frame::NotifyUIProcess::No);
        if (coreFrame->isMainFrame())
            m_mainFrameOpenerURL = { };
        return;
    }

    RefPtr newOpener = WebProcess::singleton().webFrame(newOpenerIdentifier);
    if (!newOpener)
        return;
    RefPtr coreNewOpener = newOpener->coreFrame();
    if (!coreNewOpener)
        return;

    coreFrame->updateOpener(*coreNewOpener, WebCore::Frame::NotifyUIProcess::No);
    if (RefPtr provisionalFrame = frame->provisionalFrame())
        provisionalFrame->updateOpener(*coreNewOpener, WebCore::Frame::NotifyUIProcess::No);
    if (coreFrame->isMainFrame())
        m_mainFrameOpenerURL = newOpener->url();
}

void WebPage::setFramePrinting(WebCore::FrameIdentifier frameID, bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize shouldAdjustViewSize)
{
    RefPtr frame = WebProcess::singleton().webFrame(frameID);
    RefPtr coreFrame = frame ? frame->coreFrame() : nullptr;
    RefPtr localFrame = dynamicDowncast<LocalFrame>(coreFrame);

    if (printing) {
        if (!coreFrame)
            return;
        if (localFrame && m_printingFramesFromOtherProcesses.add(frameID).isNewEntry) {
            updatePrintingLayerTreeFreezeState();
            localFrame->dispatchBeforePrintEvent();
        }
        coreFrame->setPrinting(true, pageSize, originalPageSize, maximumShrinkRatio, shouldAdjustViewSize, WebCore::Frame::NotifyUIProcess::No);
    } else {
        bool wasPrinting = m_printingFramesFromOtherProcesses.remove(frameID);
        if (wasPrinting)
            updatePrintingLayerTreeFreezeState();
        if (!coreFrame)
            return;
        coreFrame->setPrinting(false, pageSize, originalPageSize, maximumShrinkRatio, shouldAdjustViewSize, WebCore::Frame::NotifyUIProcess::No);
        if (wasPrinting && localFrame)
            localFrame->dispatchAfterPrintEvent();
    }
}

bool WebPage::isAlwaysOnLoggingAllowed() const
{
    RefPtr page { protect(corePage()) };
    return page && page->isAlwaysOnLoggingAllowed();
}

#if PLATFORM(IOS_FAMILY)

bool WebPage::canShowWhileLocked() const
{
    return m_page && m_page->canShowWhileLocked();
}

#else

void WebPage::callAfterPendingSyntheticClick(CompletionHandler<void(SyntheticClickResult)>&& completion)
{
    completion(SyntheticClickResult::Failed);
}

#endif

#if HAVE(AUDIT_TOKEN)
void WebPage::setPresentingApplicationAuditTokenAndBundleIdentifier(CoreIPCAuditToken&& auditToken, String&& bundleIdentifier)
{
    RefPtr page = corePage();
    if (!page)
        return;

    page->setPresentingApplicationAuditToken(auditToken.auditToken());
    page->setPresentingApplicationBundleIdentifier(WTF::move(bundleIdentifier));
}
#endif

void WebPage::frameViewLayoutOrVisualViewportChanged(const LocalFrameView& frameView)
{
#if ENABLE(PDF_PLUGIN)
    Ref frame = frameView.frame();
    if (RefPtr plugin = pluginViewForFrame(frame.ptr()))
        plugin->frameViewLayoutOrVisualViewportChanged(frameView.unobscuredContentRect());
#else
    UNUSED_PARAM(frameView);
#endif
}

RefPtr<MediaSessionManagerInterface> WebPage::mediaSessionManager() const
{
    RefPtr page { corePage() };
    return page ? page->mediaSessionManager() : nullptr;

}

MediaSessionManagerInterface* WebPage::mediaSessionManagerIfExists() const
{
    auto* page = corePage();
    return page ? page->mediaSessionManagerIfExists() : nullptr;

}

#if ENABLE(MODEL_ELEMENT)
bool WebPage::shouldDisableModelLoadDelaysForTesting() const
{
    return m_page && m_page->shouldDisableModelLoadDelaysForTesting();
}
#endif

std::unique_ptr<FrameInfoData> WebPage::takeMainFrameNavigationInitiator()
{
    return std::exchange(m_mainFrameNavigationInitiator, nullptr);
}

#if !PLATFORM(IOS_FAMILY)
bool WebPage::hasAccessoryMousePointingDevice() const
{
    return true;
}
#endif

#if ENABLE(VIDEO)
void WebPage::setCaptionDisplaySettingsPreviewProfileID(const String& profileID)
{
    if (RefPtr captionPreferences = m_pageGroup->corePageGroup()->captionPreferences())
        captionPreferences->setCaptionPreviewProfileID(profileID);
}

void WebPage::showCaptionDisplaySettingsPreview(HTMLMediaElementIdentifier identifier)
{
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    if (RefPtr mediaElement = protect(playbackSessionManager())->mediaElementWithContextId(identifier))
        mediaElement->showCaptionDisplaySettingsPreview();
#else
    UNUSED_PARAM(identifier);
#endif
}

void WebPage::hideCaptionDisplaySettingsPreview(HTMLMediaElementIdentifier identifier)
{
#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    if (RefPtr mediaElement = protect(playbackSessionManager())->mediaElementWithContextId(identifier))
        mediaElement->hideCaptionDisplaySettingsPreview();
#else
    UNUSED_PARAM(identifier);
#endif
}
#endif

void WebPage::updateRemoteIntersectionObservers()
{
    if (RefPtr page = m_page) {
        page->forEachDocument([] (Document& document) {
            document.updateRemoteIntersectionObservers();
        });
    }
}

} // namespace WebKit

#undef WEBPAGE_RELEASE_LOG
#undef WEBPAGE_RELEASE_LOG_ERROR
