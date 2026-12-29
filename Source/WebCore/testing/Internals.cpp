/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2013-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "Internals.h"

#include "AXCrossProcessSearch.h"
#include "AXFormActivityMonitor.h"
#include "AXObjectCacheInlines.h"
#include "AnimationTimeline.h"
#include "AnimationTimelinesController.h"
#include "AudioSession.h"
#include "AudioTrackPrivateMediaStream.h"
#include "Autofill.h"
#include "BackForwardCache.h"
#include "BackForwardController.h"
#include "BitmapImage.h"
#include "Blob.h"
#include "BoundaryPointInlines.h"
#include "CSSKeyframesRule.h"
#include "CSSMediaRule.h"
#include "CSSPropertyParser.h"
#include "CSSPropertyParserConsumer+ColorInlines.h"
#include "CSSSelectorParser.h"
#include "CSSStyleRule.h"
#include "CSSSupportsRule.h"
#include "CacheStorageConnection.h"
#include "CacheStorageProvider.h"
#include "CachedImage.h"
#include "CachedMatchFinder.h"
#include "CanvasBase.h"
#include "CanvasRenderingContext.h"
#include "CertificateInfo.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ClientOrigin.h"
#include "ColorChooser.h"
#include "ColorSerialization.h"
#include "ComposedTreeIterator.h"
#include "ContainerNodeInlines.h"
#include "ContextDestructionObserverInlines.h"
#include "CookieJar.h"
#include "CrossOriginPreflightResultCache.h"
#include "CueMatch.h"
#include "Cursor.h"
#include "DOMAsyncIterator.h"
#include "DOMPointReadOnly.h"
#include "DOMRect.h"
#include "DOMRectList.h"
#include "DOMStringList.h"
#include "DOMURL.h"
#include "DOMWrapperWorld.h"
#include "DeprecatedGlobalSettings.h"
#include "DiagnosticLoggingClient.h"
#include "DisabledAdaptations.h"
#include "DisplayList.h"
#include "DocumentFullscreen.h"
#include "DocumentInlines.h"
#include "DocumentLoader.h"
#include "DocumentMarkerController.h"
#include "DocumentMarkers.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentTimeline.h"
#include "DocumentView.h"
#include "Editor.h"
#include "Element.h"
#include "ElementRareData.h"
#include "EventHandler.h"
#include "EventListener.h"
#include "EventLoop.h"
#include "EventNames.h"
#include "EventTargetForTesting.h"
#include "ExtendableEvent.h"
#include "ExtensionStyleSheets.h"
#include "FetchRequest.h"
#include "FetchResponse.h"
#include "File.h"
#include "FileSystemHandle.h"
#include "FloatQuad.h"
#include "FontCache.h"
#include "FormController.h"
#include "FourCC.h"
#include "FragmentDirectiveGenerator.h"
#include "FrameInspectorController.h"
#include "FrameLoader.h"
#include "FrameMemoryMonitor.h"
#include "FrameSelection.h"
#include "FrameSnapshotting.h"
#include "GeolocationController.h"
#include "GraphicsLayer.h"
#include "GraphicsTypes.h"
#include "HEVCUtilities.h"
#include "HTMLAnchorElement.h"
#include "HTMLAttachmentElement.h"
#include "HTMLCanvasElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLLinkElement.h"
#include "HTMLNames.h"
#include "HTMLPictureElement.h"
#include "HTMLPlugInElement.h"
#include "HTMLPreloadScanner.h"
#include "HTMLSelectElement.h"
#include "HTMLTextAreaElement.h"
#include "HTMLVideoElement.h"
#include "HighlightRegistry.h"
#include "History.h"
#include "HistoryController.h"
#include "HistoryItem.h"
#include "HitTestResult.h"
#include "IDBRequest.h"
#include "IDBTransaction.h"
#include "IPAddressSpace.h"
#include "ImageData.h"
#include "ImageOverlay.h"
#include "ImageOverlayController.h"
#include "ImageTypes.h"
#include "InlineIteratorLineBox.h"
#include "InspectorBackendClient.h"
#include "InspectorDebuggableType.h"
#include "InspectorFrontendClientLocal.h"
#include "InspectorOverlay.h"
#include "InstrumentingAgents.h"
#include "IntRect.h"
#include "InternalSettings.h"
#include "InternalsMapLike.h"
#include "InternalsSetLike.h"
#include "JSDOMPromiseDeferred.h"
#include "JSDOMRect.h"
#include "JSFile.h"
#include "JSInternals.h"
#include "JSNode.h"
#include "JSWindowProxy.h"
#include "LayoutIntegrationLineLayout.h"
#include "LegacySchemeRegistry.h"
#include "LoaderStrategy.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "Location.h"
#include "LogInitialization.h"
#include "MallocStatistics.h"
#include "MediaControlsHost.h"
#include "MediaDevices.h"
#include "MediaKeySession.h"
#include "MediaKeys.h"
#include "MediaMetadata.h"
#include "MediaPlayer.h"
#include "MediaProducer.h"
#include "MediaResourceLoader.h"
#include "MediaSession.h"
#include "MediaSessionActionDetails.h"
#include "MediaSessionArtworkSizing.h"
#include "MediaStrategy.h"
#include "MediaStreamTrack.h"
#include "MediaUsageInfo.h"
#include "MemoryCache.h"
#include "MemoryInfo.h"
#include "MemoryRelease.h"
#include "MessagePort.h"
#include "MockAudioDestinationCocoa.h"
#include "MockLibWebRTCPeerConnection.h"
#include "MockPageOverlay.h"
#include "MockPageOverlayClient.h"
#include "Navigation.h"
#include "Navigator.h"
#include "NavigatorBeacon.h"
#include "NavigatorMediaDevices.h"
#include "NetworkLoadInformation.h"
#include "NetworkingContext.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PageOverlay.h"
#include "PageOverlayController.h"
#include "PathUtilities.h"
#include "PhoneNumberPossessionCoordinator.h"
#include "PictureInPictureSupport.h"
#include "PlatformKeyboardEvent.h"
#include "PlatformMediaEngineConfigurationFactory.h"
#include "PlatformMediaSession.h"
#include "PlatformMediaSessionManager.h"
#include "PlatformRenderTheme.h"
#include "PlatformScreen.h"
#include "PlatformStrategies.h"
#include "PluginData.h"
#include "PluginViewBase.h"
#include "PolicyContainer.h"
#include "PrintContext.h"
#include "PseudoElement.h"
#include "PushSubscription.h"
#include "PushSubscriptionData.h"
#include "QuirkTable.h"
#include "RTCController.h"
#include "RTCNetworkManager.h"
#include "Range.h"
#include "ReadableStream.h"
#include "RenderBlockFlow.h"
#include "RenderEmbeddedObject.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerScrollableArea.h"
#include "RenderListBox.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderTreeAsText.h"
#include "RenderView.h"
#include "RenderedDocumentMarker.h"
#include "RequestedGPU.h"
#include "ResolvedStyle.h"
#include "ResourceLoadObserver.h"
#include "SMILTimeContainer.h"
#include "SVGDocumentExtensions.h"
#include "SVGPathStringBuilder.h"
#include "SVGSVGElement.h"
#include "SWClientConnection.h"
#include "ScriptController.h"
#include "ScriptDisallowedScope.h"
#include "ScriptExecutionContextInlines.h"
#include "ScriptedAnimationController.h"
#include "ScrollTimeline.h"
#include "ScrollToOptions.h"
#include "ScrollbarsControllerMock.h"
#include "ScrollingCoordinator.h"
#include "ScrollingMomentumCalculator.h"
#include "SearchInputType.h"
#include "SecurityOrigin.h"
#include "SelectorFilter.h"
#include "SerializedScriptValue.h"
#include "ServiceWorker.h"
#include "ServiceWorkerProvider.h"
#include "ServiceWorkerRegistration.h"
#include "ServiceWorkerRegistrationData.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "ShouldPartitionCookie.h"
#include "SimulatedWebGLContextEvent.h"
#include "SocketProvider.h"
#include "SourceBuffer.h"
#include "SpeechSynthesisUtterance.h"
#include "SpellChecker.h"
#include "StaticNodeList.h"
#include "StorageNamespace.h"
#include "StorageNamespaceProvider.h"
#include "StreamTransferUtilities.h"
#include "StringCallback.h"
#include "StyleAdjuster.h"
#include "StyleBackgroundLayers.h"
#include "StyleDocumentScope.h"
#include "StyleExtractor.h"
#include "StyleGridPosition.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "StyleResolver.h"
#include "StyleRule.h"
#include "StyleSheetContents.h"
#include "SystemSoundManager.h"
#include "TextControlInnerElements.h"
#include "TextIterator.h"
#include "TextPainter.h"
#include "TextPlaceholderElement.h"
#include "TextRecognitionOptions.h"
#include "ThreadableBlobRegistry.h"
#include "TreeScopeInlines.h"
#include "TypeConversions.h"
#include "UserContentURLPattern.h"
#include "UserGestureIndicator.h"
#include "UserMediaController.h"
#include "VideoConfiguration.h"
#include "ViewTransition.h"
#include "ViewportArguments.h"
#include "ViewportConfiguration.h"
#include "VoidCallback.h"
#include "WebAnimation.h"
#include "WebAnimationUtilities.h"
#include "WebCodecsVideoDecoder.h"
#include "WebCoreJSClientData.h"
#include "WebCoreTestSupport.h"
#include "WebRTCProvider.h"
#include "WindowProxy.h"
#include "WorkerThread.h"
#include "WorkletGlobalScope.h"
#include "WritableStream.h"
#include "WritingDirection.h"
#include "XMLHttpRequest.h"
#include <JavaScriptCore/CodeBlock.h>
#include <JavaScriptCore/FunctionExecutable.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/HeapIterationScope.h>
#include <JavaScriptCore/InspectorAgentBase.h>
#include <JavaScriptCore/InspectorFrontendChannel.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSCJSValue.h>
#include <JavaScriptCore/JSCellInlines.h>
#include <JavaScriptCore/JSONObject.h>
#include <JavaScriptCore/MarkedSpaceInlines.h>
#include <JavaScriptCore/SourceTaintedness.h>
#include <wtf/Borrow.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/HexNumber.h>
#include <wtf/JSONValues.h>
#include <wtf/Language.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/MonotonicTime.h>
#include <wtf/NativePromise.h>
#include <wtf/ProcessID.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URLHelpers.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>

#if USE(CG)
#include "PDFDocumentImage.h"
#endif

#if ENABLE(MOUSE_CURSOR_SCALE)
#include <wtf/dtoa.h>
#endif

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
#include "LegacyCDM.h"
#include "LegacyMockCDM.h"
#endif

#if ENABLE(ENCRYPTED_MEDIA)
#include "MockCDMFactory.h"
#endif

#if ENABLE(VIDEO)
#include "CaptionUserPreferences.h"
#include "HTMLMediaElement.h"
#include "MockCaptionDisplaySettingsClientCallback.h"
#include "PageGroup.h"
#include "TextTrack.h"
#include "TextTrackCueGeneric.h"
#include "TimeRanges.h"
#include "VTTCue.h"
#endif

#if ENABLE(WEBGL)
#include "WebGLRenderingContext.h"
#endif

#if ENABLE(SPEECH_SYNTHESIS)
#include "LocalDOMWindowSpeechSynthesis.h"
#include "PlatformSpeechSynthesizerMock.h"
#include "SpeechSynthesis.h"
#endif

#if ENABLE(MEDIA_STREAM)
#if PLATFORM(COCOA)
#include "AudioMediaStreamTrackRendererUnit.h"
#endif
#include "MediaStream.h"
#include "MockRealtimeMediaSourceCenter.h"
#include "VideoFrame.h"
#endif

#if ENABLE(MEDIA_RECORDER)
#include "MediaRecorder.h"
#include "MediaRecorderPrivateMock.h"
#endif

#if ENABLE(WEB_RTC)
#include "RTCDtlsTransport.h"
#include "RTCPeerConnection.h"
#endif

#if USE(LIBWEBRTC)
#include "LibWebRTCProvider.h"
#endif

#if ENABLE(CONTENT_FILTERING)
#include "MockContentFilterSettings.h"
#endif

#if ENABLE(WEB_AUDIO)
#include "AudioContext.h"
#include "AudioWorkletGlobalScope.h"
#include "WaveShaperDSPKernel.h"
#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
#include "MediaPlaybackTargetMock.h"
#endif

#if ENABLE(POINTER_LOCK)
#include "PointerLockController.h"
#endif

#if USE(QUICK_LOOK)
#include "LegacyPreviewLoader.h"
#include "MockPreviewLoaderClient.h"
#endif

#if ENABLE(APPLE_PAY)
#include "MockPaymentCoordinator.h"
#include "PaymentCoordinator.h"
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

#if ENABLE(WEB_CODECS)
#include "JSWebCodecsVideoFrame.h"
#endif

#if ENABLE(WEBXR)
#include "NavigatorWebXR.h"
#include "WebXRSystem.h"
#include "WebXRTest.h"
#endif

#if PLATFORM(MAC)
#include "GraphicsChecksMac.h"
#include "ScrollbarsControllerMac.h"
#include "ServicesOverlayController.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include "MediaSessionHelperIOS.h"
#endif

#if PLATFORM(COCOA)
#include "FontCacheCoreText.h"
#include "SystemBattery.h"
#include "VP9UtilitiesCocoa.h"
#include <pal/cocoa/SPIConstants.h>
#include <pal/spi/cf/CoreTextSPI.h>
#include <wtf/darwin/DarwinExtras.h>
#endif

#if PLATFORM(WPE)
#include <wtf/glib/GResources.h>
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
#include "MediaSessionCoordinator.h"
#include "MockMediaSessionCoordinator.h"
#include "NavigatorMediaSession.h"
#endif

#if ENABLE(IMAGE_ANALYSIS)
#include "TextRecognitionResult.h"
#endif

#if ENABLE(MODEL_ELEMENT)
#include "HTMLModelElement.h"
#endif

#if ENABLE(SPATIAL_PORTAL)
#include "SpatialPortalController.h"
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#include "ElementVolumetricScene.h"
#endif

#if ENABLE(SERVICE_CONTROLS)
#include "ImageControlsMac.h"
#endif

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
#import "MediaDeviceRouteController.h"
#import "MockMediaDeviceRouteController.h"
#endif

using JSC::CallData;
using JSC::CodeBlock;
using JSC::FunctionExecutable;
using JSC::Identifier;
using JSC::JSFunction;
using JSC::JSGlobalObject;
using JSC::JSObject;
using JSC::JSValue;
using JSC::MarkedArgumentBuffer;
using JSC::PropertySlot;
using JSC::ScriptExecutable;
using JSC::StackVisitor;

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(Internals);

using namespace Inspector;
using namespace HTMLNames;

class InspectorStubFrontend final : public InspectorFrontendClientLocal, public FrontendChannel, public RefCounted<InspectorStubFrontend> {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(InspectorStubFrontend);
public:
    static Ref<InspectorStubFrontend> create(Page& inspectedPage, LocalFrame& mainFrame, RefPtr<LocalDOMWindow>&& frontendWindow)
    {
        return adoptRef(*new InspectorStubFrontend(inspectedPage, mainFrame, WTF::move(frontendWindow)));
    }

    virtual ~InspectorStubFrontend();

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    InspectorStubFrontend(Page& inspectedPage, LocalFrame& mainFrame, RefPtr<LocalDOMWindow>&& frontendWindow);

    bool supportsDockSide(DockSide) final { return false; }
    void attachWindow(DockSide) final { }
    void detachWindow() final { }
    void closeWindow() final;
    void reopen() final { }
    void bringToFront() final { }
    void setForcedAppearance(InspectorFrontendClient::Appearance) final { }
    String localizedStringsURL() const final { return String(); }
    DebuggableType debuggableType() const final { return DebuggableType::WebPage; }
    String targetPlatformName() const { return "Unknown"_s; }
    String targetBuildVersion() const { return "Unknown"_s; }
    String targetProductVersion() const { return "Unknown"_s; }
    bool targetIsSimulator() const { return false; }
    void inspectedURLChanged(const String&) final { }
    void showCertificate(const CertificateInfo&) final { }
    void setAttachedWindowHeight(unsigned) final { }
    void setAttachedWindowWidth(unsigned) final { }
    void setSheetRect(const FloatRect&) final { }

    void sendMessageToFrontend(const String& message) final;
    ConnectionType connectionType() const final { return ConnectionType::Local; }

    RefPtr<LocalDOMWindow> m_frontendWindow;
    WeakPtr<FrameInspectorController> m_mainFrameInspectorController;
};

InspectorStubFrontend::InspectorStubFrontend(Page& inspectedPage, LocalFrame& mainFrame, RefPtr<LocalDOMWindow>&& frontendWindow)
    : InspectorFrontendClientLocal(&inspectedPage.inspectorController(), protect(frontendWindow->document()->page()), makeUnique<InspectorFrontendClientLocal::Settings>(), InspectorFrontendClientLocal::DispatchBackendTarget::MainFrame)
    , m_frontendWindow(frontendWindow.copyRef())
    , m_mainFrameInspectorController(mainFrame.inspectorController())
{
    ASSERT_ARG(frontendWindow, frontendWindow);

    frontendPage()->inspectorController().setInspectorFrontendClient(this);
    protect(inspectedPage.inspectorController())->connectFrontend(*this);
    protect(mainFrame.inspectorController())->connectFrontend(*this);
}

InspectorStubFrontend::~InspectorStubFrontend()
{
    closeWindow();
}

void InspectorStubFrontend::closeWindow()
{
    if (!m_frontendWindow)
        return;

    frontendPage()->inspectorController().setInspectorFrontendClient(nullptr);
    if (RefPtr controller = m_mainFrameInspectorController.get())
        controller->disconnectFrontend(*this);
    if (RefPtr page = inspectedPage())
        protect(page->inspectorController())->disconnectFrontend(*this);

    protect(m_frontendWindow)->close();
    m_frontendWindow = nullptr;
}

void InspectorStubFrontend::sendMessageToFrontend(const String& message)
{
    frontendAPIDispatcher().dispatchMessageAsync(message);
}

static bool markerTypeFrom(const String& markerType, DocumentMarkerType& result)
{
    if (equalLettersIgnoringASCIICase(markerType, "spelling"_s))
        result = DocumentMarkerType::Spelling;
    else if (equalLettersIgnoringASCIICase(markerType, "grammar"_s))
        result = DocumentMarkerType::Grammar;
    else if (equalLettersIgnoringASCIICase(markerType, "textmatch"_s))
        result = DocumentMarkerType::TextMatch;
    else if (equalLettersIgnoringASCIICase(markerType, "replacement"_s))
        result = DocumentMarkerType::Replacement;
    else if (equalLettersIgnoringASCIICase(markerType, "correctionindicator"_s))
        result = DocumentMarkerType::CorrectionIndicator;
    else if (equalLettersIgnoringASCIICase(markerType, "rejectedcorrection"_s))
        result = DocumentMarkerType::RejectedCorrection;
    else if (equalLettersIgnoringASCIICase(markerType, "autocorrected"_s))
        result = DocumentMarkerType::Autocorrected;
    else if (equalLettersIgnoringASCIICase(markerType, "spellcheckingexemption"_s))
        result = DocumentMarkerType::SpellCheckingExemption;
    else if (equalLettersIgnoringASCIICase(markerType, "deletedautocorrection"_s))
        result = DocumentMarkerType::DeletedAutocorrection;
    else if (equalLettersIgnoringASCIICase(markerType, "dictationalternatives"_s))
        result = DocumentMarkerType::DictationAlternatives;
#if ENABLE(TELEPHONE_NUMBER_DETECTION)
    else if (equalLettersIgnoringASCIICase(markerType, "telephonenumber"_s))
        result = DocumentMarkerType::TelephoneNumber;
#endif
#if ENABLE(WRITING_TOOLS)
    else if (equalLettersIgnoringASCIICase(markerType, "writingtoolstextsuggestion"_s))
        result = DocumentMarkerType::WritingToolsTextSuggestion;
#endif
    else if (equalLettersIgnoringASCIICase(markerType, "transparentcontent"_s))
        result = DocumentMarkerType::TransparentContent;
    else if (equalLettersIgnoringASCIICase(markerType, "dictationstreamingopacity"_s))
        result = DocumentMarkerType::DictationStreamingOpacity;
    else
        return false;

    return true;
}

static bool markerTypesFrom(const String& markerType, OptionSet<DocumentMarkerType>& result)
{
    DocumentMarkerType singularResult;

    if (markerType.isEmpty() || equalLettersIgnoringASCIICase(markerType, "all"_s))
        result = DocumentMarker::allMarkers();
    else if (markerTypeFrom(markerType, singularResult))
        result = singularResult;
    else
        return false;

    return true;
}

NODELETE static RefPtr<PrintContext>& printContextForTesting()
{
    static NeverDestroyed<RefPtr<PrintContext>> context;
    return context;
}

static std::optional<bool>& trackingPreventionEnabledBeforeTest()
{
    static std::optional<bool> enabled;
    return enabled;
}

Ref<Internals> Internals::create(Document& document)
{
    return adoptRef(*new Internals(document));
}

Internals::~Internals()
{
#if ENABLE(MEDIA_STREAM)
    stopObservingRealtimeMediaSource();
#endif
#if ENABLE(MEDIA_SESSION) && ENABLE(WEB_CODECS)
    if (m_artworkImagePromise)
        m_artworkImagePromise->reject(Exception { ExceptionCode::InvalidStateError });
#endif
}

void Internals::resetToConsistentState(Page& page)
{
    page.setPageScaleFactor(1, IntPoint(0, 0));
    LayoutIntegration::LineLayout::setCollectsLayoutInfoForTesting(false);
    page.setPagination(Pagination());
    page.setUserInterfaceLayoutDirection(WebCore::UserInterfaceLayoutDirection::LTR);

    CachedMatchFinder::setMaximumRunCountForTesting(std::nullopt);
    UserGestureToken::setMaximumIntervalForUserGestureForwardingForFetchForTesting(std::nullopt);
    Style::GridPosition::setMaxPositionForTesting(std::nullopt);

    if (auto enabled = std::exchange(trackingPreventionEnabledBeforeTest(), std::nullopt))
        DeprecatedGlobalSettings::setTrackingPreventionEnabled(*enabled);

    page.setDefersLoading(false);
    page.setResourceCachingDisabledByWebInspector(false);
    page.setConsoleMessageListenerForTesting(nullptr);
    page.setQuirksSubframeURLForTesting({ });
    page.setQuirksTopDocumentHostForTesting({ });
    QuirkTableOverride::restore();
#if ENABLE(SERVICE_CONTROLS)
    page.servicesOverlayController().setHasRelevantSelectionServicesForTesting(std::nullopt);
#endif
    page.setSystemImageAnimationEnabled(true);
    if (!page.imageAnimationEnabled())
        page.setImageAnimationEnabled(true);
#if ENABLE(MODEL_ELEMENT)
    page.setModelLoadDelaysDisabledForTesting(false);
#endif

    RefPtr localMainFrame = page.localMainFrame();
    if (!localMainFrame)
        return;

    localMainFrame->setTextZoomFactor(1.0f);
    localMainFrame->loader().setDocumentVisualUpdatesAllowed(true);

    page.setCompositingPolicyOverride(WebCore::CompositingPolicy::Normal);

    RefPtr mainFrameView = localMainFrame->view();
    if (mainFrameView) {
        page.setHeaderHeight(0);
        page.setFooterHeight(0);
        page.setObscuredContentInsets({ });
#if HAVE(NSREFRESHCONTROLLER)
        page.setHasRefreshController(false);
#endif
        mainFrameView->setUseFixedLayout(false);
        mainFrameView->setFixedLayoutSize(IntSize());
        mainFrameView->enableFixedWidthAutoSizeMode(false, { });

        if (CheckedPtr backing = mainFrameView->tiledBacking())
            backing->setTileSizeUpdateDelayDisabledForTesting(false);
    }

    if (RefPtr window = localMainFrame->window())
        window->history().setTotalStateObjectPayloadLimitOverride(std::nullopt);

    WTF::clearDefaultPortForProtocolMapForTesting();
    overrideUserPreferredLanguages({ });
    WebCore::DeprecatedGlobalSettings::setUsesOverlayScrollbars(false);
    Ref editor = localMainFrame->editor();
    if (!editor->isContinuousSpellCheckingEnabled())
        editor->toggleContinuousSpellChecking();
    if (editor->isOverwriteModeEnabled())
        editor->toggleOverwriteModeEnabled();
    localMainFrame->loader().clearTestingOverrides();

#if ENABLE(VIDEO)
    Ref captionPreferences = protect(page.group())->ensureCaptionPreferences();
    captionPreferences->setCaptionDisplayMode(CaptionUserPreferences::CaptionDisplayMode::ForcedOnly);
    captionPreferences->setCaptionsStyleSheetOverride(emptyString());
    captionPreferences->setPreferredLanguage(emptyString());

    if (page.mediaPlaybackIsSuspended())
        page.resumeAllMediaPlayback();
#endif
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (RefPtr sessionManager = page.mediaSessionManager())
        sessionManager->resetToConsistentStateForTesting();
#endif
    AXObjectCache::setEnhancedUserInterfaceAccessibility(false);
    AXObjectCache::disableAccessibilityForTesting();
    AXObjectCache::setAnnouncementTranslationTimeoutForTesting(std::nullopt);
#if PLATFORM(COCOA)
    AXFormActivityMonitor::setSettleDelayForTesting(std::nullopt);
    resetPresentationIntentHTMLInterchangeEnabled();
#endif
    WebCore::setShouldMockParentSearchResultsForTesting(false);
    WebCore::setShouldMockChildFrameSearchResultsForTesting(false);
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    WebCoreTestSupport::notifyAccessibilityTestTeardown();
#endif

    MockPageOverlayClient::singleton().uninstallAllOverlays();

#if ENABLE(CONTENT_FILTERING)
    MockContentFilterSettings::reset();
#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    page.setMockMediaPlaybackTargetPickerEnabled(true);
    page.setMockMediaPlaybackTargetPickerState(emptyString(), MediaPlaybackTargetMock::State::Unknown);
#endif

#if ENABLE(VIDEO)
    MediaResourceLoader::recordResponsesForTesting();
#endif

    page.setShowAllPlugins(false);
    page.setLowPowerModeEnabledOverrideForTesting(std::nullopt);
    page.setAggressiveThermalMitigationEnabledForTesting(std::nullopt);
    page.setOutsideViewportThrottlingEnabledForTesting(false);
#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    page.setVideoAutoplayPreviewsEnabled(true);
#endif

#if USE(QUICK_LOOK)
    MockPreviewLoaderClient::singleton().setPassword(emptyString());
    LegacyPreviewLoader::setClientForTesting(nullptr);
#endif

    printContextForTesting() = nullptr;

    MemoryPressureHandler::singleton().endSimulatedMemoryWarning();
    MemoryPressureHandler::singleton().endSimulatedMemoryPressure();

#if ENABLE(WEB_RTC)
    auto& rtcProvider = page.webRTCProvider();
#if USE(LIBWEBRTC)
    auto& webRTCProvider = downcast<LibWebRTCProvider>(rtcProvider);
    WebCore::useRealRTCPeerConnectionFactory(webRTCProvider);
    webRTCProvider.disableNonLocalhostConnections();
    webRTCProvider.setVP9HardwareSupportForTesting({ });
#endif
    page.settings().setWebRTCEncryptionEnabled(true);
    rtcProvider.setH265Support(true);
    rtcProvider.setVP9Support(true, true);
    rtcProvider.clearFactory();
#endif

    page.setFullscreenAutoHideDuration(0_s);
    page.setFullscreenInsets({ });

#if HAVE(SUPPORT_HDR_DISPLAY)
    if (PlatformScreen::singleton()->screenContentsFormatsForTesting())
        PlatformScreen::updateSingletonContentsFormatsForTesting({ });
#endif

    PlatformMediaEngineConfigurationFactory::disableMock();

#if ENABLE(ENCRYPTED_MEDIA)
    MockCDMFactory::unregisterAllMockFactories();
#endif

#if ENABLE(MEDIA_STREAM)
    page.settings().setInterruptAudioOnPageVisibilityChangeEnabled(false);
#endif

#if ENABLE(MEDIA_RECORDER)
    WebCore::MediaRecorder::setCustomPrivateRecorderCreator(nullptr);
#endif

    CanvasBase::setMaxCanvasAreaForTesting(std::nullopt);
    LocalDOMWindow::overrideTransientActivationDurationForTesting(std::nullopt);

#if PLATFORM(IOS) || PLATFORM(VISION)
    if (WebCore::setContentSizeCategory(PAL::kCTFontContentSizeCategoryL))
        Page::invalidateAllFontCaches();
#endif
#if HAVE(TEXT_SCALE_FACTOR)
    WebCore::setTextScaleFactor(std::nullopt);
#endif

#if PLATFORM(COCOA)
    setOverrideEnhanceTextLegibility(false);
#endif

    Paint::TextPainter::setForceUseGlyphDisplayListForTesting(false);

#if ENABLE(DAMAGE_TESTING)
    page.chrome().client().resetDamageHistoryForTesting();
#endif

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    setMockMediaDeviceRouteControllerEnabled(false);
#endif
}

Internals::Internals(Document& document)
    : ContextDestructionObserver(&document)
#if ENABLE(MEDIA_STREAM)
    , m_orientationNotifier(0)
#endif
{
#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    if (RefPtr page = document.page())
        page->setMockMediaPlaybackTargetPickerEnabled(true);
#endif

#if ENABLE(VIDEO)
    if (RefPtr page = document.page())
        lazyInitialize(m_testingModeToken, protect(page->group())->ensureCaptionPreferences().createTestingModeToken().moveToUniquePtr());
#endif

    if (contextDocument() && protect(contextDocument())->frame()) {
        setAutomaticSpellingCorrectionEnabled(true);
        setAutomaticQuoteSubstitutionEnabled(false);
        setAutomaticDashSubstitutionEnabled(false);
        setAutomaticLinkDetectionEnabled(false);
        setAutomaticTextReplacementEnabled(true);
    }

#if ENABLE(APPLE_PAY)
    RefPtr frame = document.frame();
    if (frame && frame->page() && frame->isMainFrame()) {
        auto mockPaymentCoordinator = MockPaymentCoordinator::create(protect(*frame->page()));
        protect(frame->page())->setPaymentCoordinator(PaymentCoordinator::create(WTF::move(mockPaymentCoordinator)));
    }
#endif

#if PLATFORM(COCOA) &&  ENABLE(WEB_AUDIO)
    AudioDestinationCocoa::createOverride = nullptr;
#endif

#if PLATFORM(COCOA)
    SystemBatteryStatusTestingOverrides::singleton().resetOverridesToDefaultValues();
#endif

#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().resetOverridesToDefaultValues();
#endif

    Scrollbar::setShouldUseFixedPixelsPerLineStepForTesting(true);

#if ENABLE(DAMAGE_TESTING)
    document.page()->chrome().client().resetDamageHistoryForTesting();
#endif

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    if (RefPtr mockMediaDeviceRouteController = m_mockMediaDeviceRouteController) {
        mockMediaDeviceRouteController->setEnabled(false);
        m_mockMediaDeviceRouteController = nullptr;
    }
#endif
}

Document* Internals::contextDocument() const
{
    return downcast<Document>(scriptExecutionContext());
}

LocalFrame* Internals::frame() const
{
    if (!contextDocument())
        return nullptr;
    return protect(contextDocument())->frame();
}

InternalSettings* Internals::settings() const
{
    RefPtr document = contextDocument();
    if (!document)
        return nullptr;
    RefPtr page = document->page();
    if (!page)
        return nullptr;
    return InternalSettings::from(page);
}

unsigned Internals::inflightBeaconsCount() const
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;

    RefPtr window = document->window();
    if (!window)
        return 0;

    RefPtr navigator = window->optionalNavigator();
    if (!navigator)
        return 0;

    return NavigatorBeacon::from(*navigator)->inflightBeaconsCount();
}

unsigned Internals::workerThreadCount() const
{
    return WorkerThread::workerThreadCount();
}

ExceptionOr<bool> Internals::areSVGAnimationsPaused() const
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError, "No context document"_s };

    if (!document->svgExtensionsIfExists())
        return Exception { ExceptionCode::NotFoundError, "No SVG animations"_s };

    return document->svgExtensions().areAnimationsPaused();
}

ExceptionOr<double> Internals::svgAnimationsInterval(SVGSVGElement& element) const
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;

    CheckedPtr svgExtensions = document->svgExtensionsIfExists();
    if (!svgExtensions)
        return 0;

    if (svgExtensions->areAnimationsPaused())
        return 0;

    return element.timeContainer().animationFrameDelay().value();
}

Vector<Ref<SVGSVGElement>> Internals::allSVGSVGElements() const
{
    Vector<Ref<SVGSVGElement>> elements;
    for (auto& checkedDocument : Document::allDocuments()) {
        Ref document = checkedDocument.get();
        if (CheckedPtr svgExtensions = document->svgExtensionsIfExists())
            elements.appendVector(svgExtensions->allSVGSVGElements());
    }
    return elements;
}

String Internals::address(Node& node)
{
    return makeString("0x"_s, hex(reinterpret_cast<uintptr_t>(&node)));
}

bool Internals::nodeNeedsStyleRecalc(Node& node)
{
    return node.needsStyleRecalc();
}

static String styleValidityToToString(Style::Validity validity)
{
    switch (validity) {
    case Style::Validity::Valid:
        return "NoStyleChange"_s;
    case Style::Validity::AnimationInvalid:
        return "AnimationInvalid"_s;
    case Style::Validity::InlineOrPresentationalHintStyleInvalid:
        return "InlineOrPresentationalHintStyleInvalid"_s;
    case Style::Validity::ElementInvalid:
        return "InlineStyleChange"_s;
    case Style::Validity::SubtreeInvalid:
        return "FullStyleChange"_s;
    }
    ASSERT_NOT_REACHED();
    return emptyString();
}

String Internals::styleChangeType(Node& node)
{
    protect(node.document().styleScope())->flushPendingUpdate();

    return styleValidityToToString(node.styleValidity());
}

String Internals::description(JSC::JSValue value)
{
    return ::toString(value);
}

void Internals::log(const String& value)
{
    SAFE_WTFLOGALWAYS("%s", value);
}

bool Internals::isPreloaded(const String& url)
{
    RefPtr document = contextDocument();
    return protect(document->cachedResourceLoader())->isPreloaded(url);
}

bool Internals::isLoadingFromMemoryCache(const String& url)
{
    RefPtr resource = resourceFromMemoryCache(url);
    return resource && resource->status() == CachedResource::Cached;
}

ExceptionOr<bool> Internals::frameNetworkingContextIsValid() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr context = document->frame()->loader().networkingContext();
    if (!context)
        return Exception { ExceptionCode::InvalidAccessError };

    return context->isValid();
}

CachedResource* Internals::resourceFromMemoryCache(const String& url)
{   
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->page())
        return nullptr;

    ResourceRequest request(contextDocument->encodingParseURL(url));
    request.setShouldBlockThirdPartyStorage(contextDocument->shouldBlockThirdPartyStorage());

    return MemoryCache::singleton().resourceForRequest(request, contextDocument->page()->sessionID());
}

static String responseSourceToString(const ResourceResponse& response)
{
    if (response.isNull())
        return "Null response"_s;
    switch (response.source()) {
    case ResourceResponse::Source::Unknown:
        return "Unknown"_s;
    case ResourceResponse::Source::Network:
        return "Network"_s;
    case ResourceResponse::Source::ServiceWorker:
        return "Service worker"_s;
    case ResourceResponse::Source::DiskCache:
        return "Disk cache"_s;
    case ResourceResponse::Source::DiskCacheAfterValidation:
        return "Disk cache after validation"_s;
    case ResourceResponse::Source::MemoryCache:
        return "Memory cache"_s;
    case ResourceResponse::Source::MemoryCacheAfterValidation:
        return "Memory cache after validation"_s;
    case ResourceResponse::Source::LegacyApplicationCachePlaceholder:
        return "Application cache"_s;
    case ResourceResponse::Source::DOMCache:
        return "DOM cache"_s;
    case ResourceResponse::Source::InspectorOverride:
        return "Inspector override"_s;
    }
    ASSERT_NOT_REACHED();
    return "Error"_s;
}

String Internals::xhrResponseSource(XMLHttpRequest& request)
{
    return responseSourceToString(request.resourceResponse());
}

String Internals::fetchResponseSource(FetchResponse& response)
{
    return responseSourceToString(response.resourceResponse());
}

String Internals::blobInternalURL(const Blob& blob)
{
    return blob.url().string();
}

void Internals::isBlobInternalURLRegistered(const String& url, DOMPromiseDeferred<IDLBoolean>&& promise)
{
    promise.resolve(!!ThreadableBlobRegistry::blobSize(URL { url.impl() }));
}

bool Internals::isSharingStyleSheetContents(HTMLLinkElement& a, HTMLLinkElement& b)
{
    if (!a.sheet() || !b.sheet())
        return false;
    return &a.sheet()->contents() == &b.sheet()->contents();
}

bool Internals::isStyleSheetLoadingSubresources(HTMLLinkElement& link)
{
    return link.sheet() && protect(link.sheet()->contents())->isLoadingSubresources();
}

NODELETE static ResourceRequestCachePolicy toResourceRequestCachePolicy(Internals::CachePolicy policy)
{
    switch (policy) {
    case Internals::CachePolicy::UseProtocolCachePolicy:
        return ResourceRequestCachePolicy::UseProtocolCachePolicy;
    case Internals::CachePolicy::ReloadIgnoringCacheData:
        return ResourceRequestCachePolicy::ReloadIgnoringCacheData;
    case Internals::CachePolicy::ReturnCacheDataElseLoad:
        return ResourceRequestCachePolicy::ReturnCacheDataElseLoad;
    case Internals::CachePolicy::ReturnCacheDataDontLoad:
        return ResourceRequestCachePolicy::ReturnCacheDataDontLoad;
    }
    ASSERT_NOT_REACHED();
    return ResourceRequestCachePolicy::UseProtocolCachePolicy;
}

void Internals::setOverrideCachePolicy(CachePolicy policy)
{
    frame()->loader().setOverrideCachePolicyForTesting(toResourceRequestCachePolicy(policy));
}

ExceptionOr<void> Internals::setCanShowModalDialogOverride(bool allow)
{
    if (!contextDocument() || !contextDocument()->window())
        return Exception { ExceptionCode::InvalidAccessError };

    contextDocument()->window()->setCanShowModalDialogOverride(allow);
    return { };
}

NODELETE static ResourceLoadPriority toResourceLoadPriority(Internals::ResourceLoadPriority priority)
{
    switch (priority) {
    case Internals::ResourceLoadPriority::ResourceLoadPriorityVeryLow:
        return ResourceLoadPriority::VeryLow;
    case Internals::ResourceLoadPriority::ResourceLoadPriorityLow:
        return ResourceLoadPriority::Low;
    case Internals::ResourceLoadPriority::ResourceLoadPriorityMedium:
        return ResourceLoadPriority::Medium;
    case Internals::ResourceLoadPriority::ResourceLoadPriorityHigh:
        return ResourceLoadPriority::High;
    case Internals::ResourceLoadPriority::ResourceLoadPriorityVeryHigh:
        return ResourceLoadPriority::VeryHigh;
    }
    ASSERT_NOT_REACHED();
    return ResourceLoadPriority::Low;
}

void Internals::setOverrideResourceLoadPriority(ResourceLoadPriority priority)
{
    frame()->loader().setOverrideResourceLoadPriorityForTesting(toResourceLoadPriority(priority));
}

void Internals::setStrictRawResourceValidationPolicyDisabled(bool disabled)
{
    if (RefPtr localFrame = frame())
        localFrame->loader().setStrictRawResourceValidationPolicyDisabledForTesting(disabled);
}

void Internals::setImmediateRendererDestructionEnabled(bool enabled)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;
    document->view()->layoutContext().setImmediateRendererDestructionEnabledForTesting(enabled);
}

NODELETE static Internals::ResourceLoadPriority toInternalsResourceLoadPriority(ResourceLoadPriority priority)
{
    switch (priority) {
    case ResourceLoadPriority::VeryLow:
        return Internals::ResourceLoadPriority::ResourceLoadPriorityVeryLow;
    case ResourceLoadPriority::Low:
        return Internals::ResourceLoadPriority::ResourceLoadPriorityLow;
    case ResourceLoadPriority::Medium:
        return Internals::ResourceLoadPriority::ResourceLoadPriorityMedium;
    case ResourceLoadPriority::High:
        return Internals::ResourceLoadPriority::ResourceLoadPriorityHigh;
    case ResourceLoadPriority::VeryHigh:
        return Internals::ResourceLoadPriority::ResourceLoadPriorityVeryHigh;
    }
    ASSERT_NOT_REACHED();
    return Internals::ResourceLoadPriority::ResourceLoadPriorityLow;
}

std::optional<Internals::ResourceLoadPriority> Internals::getResourcePriority(const String& url)
{
    RefPtr document = contextDocument();
    if (!document)
        return std::nullopt;
    RefPtr resource = protect(document->cachedResourceLoader())->cachedResource(url);
    if (!resource)
        resource = resourceFromMemoryCache(url);
    if (resource)
        return toInternalsResourceLoadPriority(resource->loadPriority());
    return std::nullopt;
}

bool Internals::isFetchObjectContextStopped(const FetchObject& object)
{
    return switchOn(object, [](const auto& item) { return item->isContextStopped(); });
}

void Internals::clearMemoryCache()
{
    MemoryCache::singleton().evictResources();
    CrossOriginPreflightResultCache::singleton().clear();
}

void Internals::pruneMemoryCacheToSize(unsigned size)
{
    MemoryCache::singleton().pruneDeadResourcesToSize(size);
    MemoryCache::singleton().pruneLiveResourcesToSize(size, true);
}
    
void Internals::destroyDecodedDataForAllImages()
{
    MemoryCache::singleton().destroyDecodedDataForAllImages();
}

unsigned Internals::memoryCacheSize() const
{
    return MemoryCache::singleton().size();
}

static Image* imageFromImageElement(HTMLImageElement& element)
{
    RefPtr cachedImage = element.cachedImage();
    return cachedImage ? cachedImage->image() : nullptr;
}

static BitmapImage* bitmapImageFromImageElement(HTMLImageElement& element)
{
    return dynamicDowncast<BitmapImage>(imageFromImageElement(element));
}

#if USE(CG)
static PDFDocumentImage* pdfDocumentImageFromImageElement(HTMLImageElement& element)
{
    return dynamicDowncast<PDFDocumentImage>(imageFromImageElement(element));
}
#endif

unsigned Internals::imageFrameIndex(HTMLImageElement& element)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    return bitmapImage ? bitmapImage->currentFrameIndex() : 0;
}

unsigned Internals::imageFrameCount(HTMLImageElement& element)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    return bitmapImage ? bitmapImage->frameCount() : 0;
}

// Decodes a specific frame synchronously. Drawing an image only decodes what the renderer needs,
// and does nothing at all for an image that has not finished loading.
bool Internals::forceDecodeImageFrameAtIndex(HTMLImageElement& element, unsigned index)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    if (!bitmapImage)
        return false;
    return !!bitmapImage->nativeImageAtIndex(index);
}

float Internals::imageFrameDurationAtIndex(HTMLImageElement& element, unsigned index)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    return bitmapImage ? bitmapImage->frameDurationAtIndex(index).value() : 0;
}
    
void Internals::setImageFrameDecodingDuration(HTMLImageElement& element, float duration)
{
    if (RefPtr bitmapImage = bitmapImageFromImageElement(element))
        bitmapImage->setMinimumDecodingDurationForTesting(Seconds { duration });
}

void Internals::resetImageAnimation(HTMLImageElement& element)
{
    if (RefPtr image = imageFromImageElement(element))
        image->resetAnimation();
}

bool Internals::isImageAnimating(HTMLImageElement& element)
{
    RefPtr image = imageFromImageElement(element);
    return image && (image->isAnimating() || image->animationPending());
}

void Internals::setImageAnimationEnabled(bool enabled)
{
    if (RefPtr page = contextDocument() ? contextDocument()->page() : nullptr) {
        // We need to set this here to mimic the behavior of the AX preference changing
        page->setSystemImageAnimationEnabled(enabled);
        page->setImageAnimationEnabled(enabled);
    }
}

void Internals::resumeImageAnimation(HTMLImageElement& element)
{
    element.setAnimationOverride(ImageAnimationOverride::Play);
}

void Internals::pauseImageAnimation(HTMLImageElement& element)
{
    element.setAnimationOverride(ImageAnimationOverride::Pause);
}

#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
void Internals::setVideoAutoplayPreviewsEnabled(bool enabled)
{
    if (auto* page = contextDocument() ? contextDocument()->page() : nullptr)
        page->setVideoAutoplayPreviewsEnabled(enabled);
}
#endif

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
void Internals::setPrefersNonBlinkingCursor(bool enabled)
{
    RefPtr document = contextDocument();
    if (RefPtr page = document ? document->page() : nullptr) {
        page->setPrefersNonBlinkingCursor(enabled);
        page->forEachDocument([&](auto& document) {
            document.selection().setPrefersNonBlinkingCursor(enabled);
        });
    }
}
#endif

unsigned Internals::imagePendingDecodePromisesCountForTesting(HTMLImageElement& element)
{
    return element.pendingDecodePromisesCountForTesting();
}

void Internals::setClearDecoderAfterAsyncFrameRequestForTesting(HTMLImageElement& element, bool enabled)
{
    if (RefPtr bitmapImage = bitmapImageFromImageElement(element))
        bitmapImage->setClearDecoderAfterAsyncFrameRequestForTesting(enabled);
}

unsigned Internals::imageDecodeCount(HTMLImageElement& element)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    return bitmapImage ? bitmapImage->decodeCountForTesting() : 0;
}

unsigned Internals::imageBlankDrawCount(HTMLImageElement& element)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    return bitmapImage ? bitmapImage->blankDrawCountForTesting() : 0;
}

AtomString Internals::imageLastDecodingOptions(HTMLImageElement& element)
{
    RefPtr bitmapImage = bitmapImageFromImageElement(element);
    if (!bitmapImage)
        return { };

    auto options = bitmapImage->currentFrameDecodingOptions();
    StringBuilder builder;
    builder.append("{ decodingMode : "_s,
        options.decodingMode() == DecodingMode::Asynchronous ? "Asynchronous"_s : "Synchronous"_s);
    if (auto sizeForDrawing = options.sizeForDrawing()) {
        builder.append(", sizeForDrawing : { "_s, sizeForDrawing->width(),
            ", "_s, sizeForDrawing->height(), " }"_s);
    }
    builder.append(" }"_s);
    return builder.toAtomString();
}

unsigned Internals::imageCachedSubimageCreateCount(HTMLImageElement& element)
{
#if USE(CG)
    if (auto* pdfDocumentImage = pdfDocumentImageFromImageElement(element))
        return pdfDocumentImage->cachedSubimageCreateCountForTesting();
#else
    UNUSED_PARAM(element);
#endif
    return 0;
}

static RefPtr<Style::GradientImage> backgroundGradientImage(Element& element)
{
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return nullptr;

    for (auto& layer : renderer->style().backgroundLayers().usedValues()) {
        if (RefPtr gradientImage = dynamicDowncast<Style::GradientImage>(layer.image().tryStyleImage()))
            return gradientImage;
    }
    return nullptr;
}

auto Internals::backgroundGradientCache(Element& element) -> Vector<BackgroundGradientCacheEntry>
{
    RefPtr gradientImage = backgroundGradientImage(element);
    return gradientImage ? gradientImage->cachedGradientsForTesting() : Vector<BackgroundGradientCacheEntry> { };
}

unsigned Internals::remoteImagesCountForTesting() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return 0;

    return document->page()->chrome().client().remoteImagesCountForTesting();
}

void Internals::setAsyncDecodingEnabledForTesting(HTMLImageElement& element, bool enabled)
{
    if (RefPtr bitmapImage = bitmapImageFromImageElement(element))
        bitmapImage->setAsyncDecodingEnabledForTesting(enabled);
}

void Internals::setForceUpdateImageDataEnabledForTesting(HTMLImageElement& element, bool enabled)
{
    if (auto* cachedImage = element.cachedImage())
        cachedImage->setForceUpdateImageDataEnabledForTesting(enabled);
}

// Stands in for the disk cache handing the memory cache a file-backed copy of a resource's body.
void Internals::simulateImageDataReplacedForTesting(HTMLImageElement& element)
{
    if (RefPtr bitmapImage = bitmapImageFromImageElement(element))
        bitmapImage->simulateDataReplacedForTesting();
}

void Internals::setHasHDRContentForTesting(HTMLImageElement& element)
{
    if (RefPtr bitmapImage = bitmapImageFromImageElement(element))
        bitmapImage->setHasHDRContentForTesting();
}

#if ENABLE(WEB_CODECS)
bool Internals::hasPendingActivity(const WebCodecsVideoDecoder& decoder) const
{
    return decoder.hasPendingActivity();
}

bool Internals::is10bitsVideoFrame(const WebCodecsVideoFrame& frame) const
{
    RefPtr videoFrame = frame.internalFrame();
    return videoFrame && videoFrame->is10bits();
}
#endif

void Internals::setGridMaxTracksLimit(unsigned maxTrackLimit)
{
    Style::GridPosition::setMaxPositionForTesting(maxTrackLimit);
}

void Internals::clearBackForwardCache()
{
    BackForwardCache::singleton().pruneToSizeNow(0, PruningReason::None);
}

unsigned Internals::backForwardCacheSize() const
{
    return BackForwardCache::singleton().pageCount();
}

void Internals::preventDocumentFromEnteringBackForwardCache()
{
    if (auto* document = contextDocument())
        document->preventEnteringBackForwardCacheForTesting();
}

void Internals::disableTileSizeUpdateDelay()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return;

    RefPtr view = document->frame()->view();
    if (!view)
        return;

    if (CheckedPtr backing = view->tiledBacking())
        backing->setTileSizeUpdateDelayDisabledForTesting(true);
}

void Internals::setSpeculativeTilingDelayDisabledForTesting(bool disabled)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return;

    if (auto* frameView = document->frame()->view())
        frameView->setSpeculativeTilingDelayDisabledForTesting(disabled);
}

Node& Internals::treeScopeRootNode(Node& node)
{
    return node.treeScope().rootNode();
}

Node* Internals::parentTreeScope(Node& node)
{
    const TreeScope* parentTreeScope = node.treeScope().parentTreeScope();
    return parentTreeScope ? &parentTreeScope->rootNode() : nullptr;
}

ExceptionOr<unsigned> Internals::lastSpatialNavigationCandidateCount() const
{
    if (!contextDocument() || !contextDocument()->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return contextDocument()->page()->lastSpatialNavigationCandidateCount();
}

bool Internals::animationWithIdExists(const String& id) const
{
    for (auto& animation : WebAnimation::instances()) {
        if (animation->id() == id)
            return true;
    }
    return false;
}

unsigned Internals::numberOfActiveAnimations() const
{
    RefPtr localFrame = frame();
    return localFrame ? protect(localFrame->document())->timeline().numberOfActiveAnimationsForTesting() : 0;
}

ExceptionOr<bool> Internals::animationsAreSuspended() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->ensureTimelinesController().animationsAreSuspended();
}

double Internals::animationsInterval() const
{
    RefPtr document = contextDocument();
    if (!document)
        return INFINITY;

    if (CheckedPtr timelinesController = document->timelinesController())
        return timelinesController->animationInterval().seconds();
    return INFINITY;
}

ExceptionOr<void> Internals::suspendAnimations() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->ensureTimelinesController())->suspendAnimations();
    for (RefPtr<Frame> frame = document->frame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document())
            protect(document->ensureTimelinesController())->suspendAnimations();
    }

    return { };
}

ExceptionOr<void> Internals::resumeAnimations() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->ensureTimelinesController())->resumeAnimations();
    for (RefPtr<Frame> frame = document->frame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            continue;
        if (RefPtr document = localFrame->document())
            protect(document->ensureTimelinesController())->resumeAnimations();
    }

    return { };
}

uint64_t Internals::identifierForTimeline(AnimationTimeline& timeline) const
{
#if ENABLE(THREADED_ANIMATIONS)
    return timeline.acceleratedTimelineIdentifier().toUInt64();
#else
    UNUSED_PARAM(timeline);
    return 0;
#endif
}

Internals::ScrollingNodeID Internals::scrollingNodeIDForTimeline(AnimationTimeline& timeline) const
{
#if ENABLE(THREADED_ANIMATIONS)
    if (RefPtr scrollTimeline = dynamicDowncast<ScrollTimeline>(timeline)) {
        if (auto scrollingNodeID = scrollTimeline->scrollingNodeIDForTesting())
            return { scrollingNodeID->object().toUInt64(), scrollingNodeID->processIdentifier().toUInt64() };
    }
#else
    UNUSED_PARAM(timeline);
#endif
    return { 0, 0 };
}

Vector<Internals::AcceleratedAnimation> Internals::acceleratedAnimationsForElement(Element& element)
{
    CheckedPtr timelinesController = element.document().timelinesController();
    if (!timelinesController)
        return { };

    Vector<Internals::AcceleratedAnimation> animations;
    for (const auto& acceleratedAnimation : timelinesController->acceleratedAnimationsForElement(element))
        animations.append({ acceleratedAnimation.property, acceleratedAnimation.speed, acceleratedAnimation.isThreaded });
    return animations;
}

unsigned Internals::numberOfAnimationTimelineInvalidations() const
{
    RefPtr localFrame = frame();
    if (!localFrame)
        return 0;
    CheckedPtr timelinesController = protect(localFrame->document())->timelinesController();
    return timelinesController ? timelinesController->numberOfAnimationTimelineInvalidationsForTesting() : 0;
}

double Internals::timeToNextAnimationTick(WebAnimation& animation) const
{
    return secondsToWebAnimationsAPITime(animation.timeToNextTick());
}

ExceptionOr<RefPtr<Element>> Internals::pseudoElement(Element& element, const String& pseudoId)
{
    if (pseudoId != "before"_s && pseudoId != "after"_s)
        return Exception { ExceptionCode::InvalidAccessError };

    return pseudoId == "before"_s ? element.beforePseudoElement() : element.afterPseudoElement();
}

double Internals::preferredRenderingUpdateInterval()
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;
    RefPtr page = document->page();
    if (!page)
        return 0;
    return page->preferredRenderingUpdateInterval().milliseconds();
}

ExceptionOr<String> Internals::elementRenderTreeAsText(Element& element)
{
    protect(element.document())->updateStyleIfNeeded();

    String representation = externalRepresentation(&element);
    if (representation.isEmpty())
        return Exception { ExceptionCode::InvalidAccessError };

    return representation;
}

bool Internals::hasPausedImageAnimations(Element& element)
{
    return element.renderer() && element.renderer()->hasPausedImageAnimations();
}

bool Internals::effectiveLangKnownToMatchDocumentElement(Element& element)
{
    return element.effectiveLangKnownToMatchDocumentElement();
}

bool Internals::isFullyActive(Document& document)
{
    return document.isFullyActive();
}

    
bool Internals::isPaintingFrequently(Element& element)
{
    return element.renderer() && element.renderer()->enclosingLayer() && element.renderer()->enclosingLayer()->paintingFrequently();
}

void Internals::incrementFrequentPaintCounter(Element& element)
{
    if (element.renderer() && element.renderer()->enclosingLayer())
        protect(element.renderer()->enclosingLayer())->simulateFrequentPaint();
}

void Internals::purgeFrontBuffer(Element& element)
{
    if (element.renderer()) {
        if (CheckedPtr layer = element.renderer()->enclosingLayer())
            layer->purgeFrontBufferForTesting();
    }
}

void Internals::purgeBackBuffer(Element& element)
{
    if (element.renderer()) {
        if (CheckedPtr layer = element.renderer()->enclosingLayer())
            layer->purgeBackBufferForTesting();
    }
}

void Internals::markFrontBufferVolatile(Element& element)
{
    if (element.renderer()) {
        if (CheckedPtr layer = element.renderer()->enclosingLayer())
            layer->markFrontBufferVolatileForTesting();
    }
}

Ref<CSSComputedStyleDeclaration> Internals::computedStyleIncludingVisitedInfo(Element& element) const
{
    return CSSComputedStyleDeclaration::create(element, CSSComputedStyleDeclaration::AllowVisited::Yes);
}

float Internals::usedOutlineOffset(Element& element)
{
    protect(element.document())->updateStyleIfNeeded();
    CheckedPtr style = element.computedStyle();
    if (!style)
        return 0;
    return Style::evaluate<float>(Style::effectiveOutlineOffset(*style), style->usedZoomForLength(), element.document().deviceScaleFactor());
}

String Internals::computedAppleColorFilter(Element& element)
{
    return Style::Extractor::appleColorFilterSerializationForTesting(element);
}

#if ENABLE(ADAPTIVE_DARK_MODE)
void Internals::setAXCustomColorModeElementQuirksForTesting(const String& forceFilterSelector, const String& preserveAuthoredColorsSelector)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    protect(document->page())->settings().setNeedsSiteSpecificQuirks(true);
    AXCustomColorModeController::setElementQuirkSelectorsForTesting(*document, forceFilterSelector, preserveAuthoredColorsSelector);
}
#endif

String Internals::usedBackgroundColor(Element& element)
{
    return serializationForCSS(protect(element.computedStyle())->usedBackgroundColorResolvingCurrentColor());
}

ExceptionOr<void> Internals::setOverrideBackgroundColor(Element& element, const String& colorValue)
{
    std::optional<Color> color;
    if (!colorValue.isNull()) {
        Ref document = element.document();
        color = CSSPropertyParserHelpers::parseColorRaw(colorValue, document->cssParserContext(), document.get());
        if (!color->isValid())
            return Exception { ExceptionCode::SyntaxError };
    }

    Style::Adjuster::setOverrideBackgroundColorForTesting(element, WTF::move(color));
    return { };
}

Node& Internals::ensureUserAgentShadowRoot(Element& host)
{
    return host.ensureUserAgentShadowRoot();
}

Node* Internals::shadowRoot(Element& host)
{
    if (host.document().hasElementWithPendingUserAgentShadowTreeUpdate(host)) {
        host.updateUserAgentShadowTree();
        protect(host.document())->removeElementWithPendingUserAgentShadowTreeUpdate(host);
    }
#if ENABLE(VIDEO)
    if (RefPtr mediaElement = dynamicDowncast<HTMLMediaElement>(host))
        mediaElement->ensureDeferredMediaControls();
#endif
    return host.shadowRoot();
}

void Internals::scheduleDeferredMediaControlsBuild(Element& host)
{
#if ENABLE(VIDEO)
    if (RefPtr mediaElement = dynamicDowncast<HTMLMediaElement>(host))
        mediaElement->scheduleEnsureDeferredMediaControls();
#else
    UNUSED_PARAM(host);
#endif
}

ExceptionOr<String> Internals::shadowRootType(const Node& root) const
{
    auto* shadowRoot = dynamicDowncast<ShadowRoot>(root);
    if (!shadowRoot)
        return Exception { ExceptionCode::InvalidAccessError };

    switch (shadowRoot->mode()) {
    case ShadowRootMode::UserAgent:
        return "UserAgentShadowRoot"_str;
    case ShadowRootMode::Closed:
        return "ClosedShadowRoot"_str;
    case ShadowRootMode::Open:
        return "OpenShadowRoot"_str;
    default:
        ASSERT_NOT_REACHED();
        return "Unknown"_str;
    }
}

const AtomString& Internals::userAgentPart(Element& element)
{
    return element.userAgentPart();
}

void Internals::setUserAgentPart(Element& element, const AtomString& part)
{
    return element.setUserAgentPart(part);
}

int Internals::timerNestingLevel()
{
    RefPtr context = scriptExecutionContext();
    return context->timerNestingLevel();
}

ExceptionOr<bool> Internals::isTimerThrottled(int timeoutId)
{
    RefPtr context = scriptExecutionContext();
    RefPtr timer = context->findTimeout(timeoutId);
    if (!timer)
        return Exception { ExceptionCode::NotFoundError };

    if (timer->intervalClampedToMinimum() > timer->m_originalInterval)
        return true;

    constexpr MonotonicTime unalignedFireTime { };
    constexpr MonotonicTime alignmentForMaximallyNestedTimerToBeConsideredUnthrottled = unalignedFireTime + 2.0 * DOMTimer::minimumAlignmentForMaximallyNestedTimers();
    constexpr MonotonicTime alignmentForLowNestingTimerToBeConsideredUnthrottled = unalignedFireTime + 2.0 * DOMTimer::defaultAlignmentInterval();

    MonotonicTime alignedFireTime = context->alignedFireTime(timer->hasReachedMaxNestingLevel(), unalignedFireTime);
    if (timer->hasReachedMaxNestingLevel())
        return alignedFireTime > alignmentForMaximallyNestedTimerToBeConsideredUnthrottled;
    return alignedFireTime > alignmentForLowNestingTimerToBeConsideredUnthrottled;
}

ExceptionOr<bool> Internals::isTimerAligned(int timeoutId)
{
    RefPtr context = scriptExecutionContext();
    RefPtr timer = context->findTimeout(timeoutId);
    if (!timer)
        return Exception { ExceptionCode::NotFoundError };

    constexpr MonotonicTime unalignedFireTime { };
    MonotonicTime alignedFireTime = context->alignedFireTime(timer->hasReachedMaxNestingLevel(), unalignedFireTime);
    return alignedFireTime != unalignedFireTime;
}

String Internals::requestAnimationFrameThrottlingReasons() const
{
    RefPtr scriptedAnimationController = contextDocument()->scriptedAnimationController();
    if (!scriptedAnimationController)
        return String();
        
    TextStream ts;
    ts << scriptedAnimationController->throttlingReasons();
    return ts.release();
}

double Internals::requestAnimationFrameInterval() const
{
    auto* scriptedAnimationController = contextDocument()->scriptedAnimationController();
    if (!scriptedAnimationController)
        return INFINITY;
    return scriptedAnimationController->interval().value();
}

bool Internals::scriptedAnimationsAreSuspended() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return true;

    return document->page()->scriptedAnimationsSuspended();
}

bool Internals::areTimersThrottled() const
{
    return contextDocument()->isTimerThrottlingEnabled();
}

double Internals::domTimerAlignmentInterval() const
{
    RefPtr document = contextDocument();
    RefPtr page = document ? document->page() : nullptr;
    if (!page)
        return 0;
    return page->domTimerAlignmentInterval().milliseconds();
}

double Internals::domTimerAlignmentIntervalIncreaseLimit() const
{
    RefPtr document = contextDocument();
    RefPtr page = document ? document->page() : nullptr;
    if (!page)
        return 0;
    return page->domTimerAlignmentIntervalIncreaseLimit().milliseconds();
}

void Internals::setEventThrottlingBehaviorOverride(std::optional<EventThrottlingBehavior> value)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    if (!value) {
        document->page()->setEventThrottlingBehaviorOverride(std::nullopt);
        return;
    }

    switch (value.value()) {
    case Internals::EventThrottlingBehavior::Responsive:
        document->page()->setEventThrottlingBehaviorOverride(WebCore::EventThrottlingBehavior::Responsive);
        break;
    case Internals::EventThrottlingBehavior::Unresponsive:
        document->page()->setEventThrottlingBehaviorOverride(WebCore::EventThrottlingBehavior::Unresponsive);
        break;
    }
}

std::optional<Internals::EventThrottlingBehavior> Internals::eventThrottlingBehaviorOverride() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return std::nullopt;

    auto behavior = document->page()->eventThrottlingBehaviorOverride();
    if (!behavior)
        return std::nullopt;

    switch (behavior.value()) {
    case WebCore::EventThrottlingBehavior::Responsive:
        return Internals::EventThrottlingBehavior::Responsive;
    case WebCore::EventThrottlingBehavior::Unresponsive:
        return Internals::EventThrottlingBehavior::Unresponsive;
    }

    return std::nullopt;
}

String Internals::visiblePlaceholder(Element& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (auto* textFormControlElement = dynamicDowncast<HTMLTextFormControlElement>(element)) {
        if (!textFormControlElement->isPlaceholderVisible())
            return String();
        if (RefPtr placeholderElement = textFormControlElement->placeholderElement())
            return placeholderElement->textContent();
    }

    return String();
}

String Internals::anchorPrefetchEagerness(Element& element)
{
    if (auto* anchor = dynamicDowncast<HTMLAnchorElement>(element))
        return anchor->prefetchEagernessForTesting();
    return String();
}

void Internals::setCanShowPlaceholder(Element& element, bool canShowPlaceholder)
{
    if (auto* textFormControlElement = dynamicDowncast<HTMLTextFormControlElement>(element))
        textFormControlElement->setCanShowPlaceholder(canShowPlaceholder);
}

RefPtr<Element> Internals::insertTextPlaceholder(int width, int height)
{
    RefPtr localFrame = frame();
    return localFrame ? protect(localFrame->editor())->insertTextPlaceholder(IntSize { width, height }) : nullptr;
}

void Internals::removeTextPlaceholder(Element& element)
{
    if (auto* placeholderElement = dynamicDowncast<TextPlaceholderElement>(element))
        protect(protect(frame())->editor())->removeTextPlaceholder(*placeholderElement);
}

void Internals::selectColorInColorChooser(HTMLInputElement& element, const String& colorValue)
{
    element.selectColor(colorValue);
}

ExceptionOr<Vector<AtomString>> Internals::formControlStateOfPreviousHistoryItem()
{
    RefPtr mainItem = frame() ? frame()->loader().history().previousItem() : nullptr;
    if (!mainItem)
        return Exception { ExceptionCode::InvalidAccessError };
    auto frameID = frame()->frameID();
    if (mainItem->frameID() != frameID && !mainItem->childItemWithFrameID(frameID))
        return Exception { ExceptionCode::InvalidAccessError };
    return Vector<AtomString> { mainItem->frameID() == frameID ? mainItem->documentState() : mainItem->childItemWithFrameID(frameID)->documentState() };
}

ExceptionOr<void> Internals::setFormControlStateOfPreviousHistoryItem(const Vector<AtomString>& state)
{
    RefPtr mainItem = frame() ? frame()->loader().history().previousItem() : nullptr;
    if (!mainItem)
        return Exception { ExceptionCode::InvalidAccessError };
    auto frameID = frame()->frameID();
    if (mainItem->frameID() == frameID)
        mainItem->setDocumentState(state);
    else if (RefPtr subItem = mainItem->childItemWithFrameID(frameID))
        subItem->setDocumentState(state);
    else
        return Exception { ExceptionCode::InvalidAccessError };
    return { };
}

#if ENABLE(SPEECH_SYNTHESIS)
void Internals::simulateSpeechSynthesizerVoiceListChange()
{
    if (RefPtr synthesizer = m_platformSpeechSynthesizer) {
        synthesizer->setInitialVoiceListToEmpty(false);
        synthesizer->initializeVoiceList();
        if (RefPtr client = synthesizer->client())
            client->voicesDidChange();
        return;
    }

    RefPtr document = contextDocument();
    if (!document || !document->window())
        return;

    if (RefPtr synthesis = LocalDOMWindowSpeechSynthesis::speechSynthesis(protect(*document->window())))
        synthesis->simulateVoicesListChange();
}

void Internals::enableMockSpeechSynthesizer()
{
    RefPtr document = contextDocument();
    if (!document || !document->window())
        return;
    RefPtr synthesis = LocalDOMWindowSpeechSynthesis::speechSynthesis(protect(*document->window()));
    if (!synthesis)
        return;

    Ref mock = PlatformSpeechSynthesizerMock::create(*synthesis);
    m_platformSpeechSynthesizer = mock.copyRef();
    synthesis->setPlatformSynthesizer(WTF::move(mock));
}

void Internals::enableMockSpeechSynthesizerForMediaElement(HTMLMediaElement& element)
{
    Ref synthesis = element.speechSynthesis();
    Ref mock = PlatformSpeechSynthesizerMock::create(synthesis);

    m_platformSpeechSynthesizer = mock.copyRef();
    synthesis->setPlatformSynthesizer(WTF::move(mock));
}

void Internals::setInitialVoiceListToEmpty()
{
    if (m_platformSpeechSynthesizer)
        m_platformSpeechSynthesizer->setInitialVoiceListToEmpty(true);
}

ExceptionOr<void> Internals::setSpeechUtteranceDuration(double duration)
{
    if (!m_platformSpeechSynthesizer)
        return Exception { ExceptionCode::InvalidAccessError };

    m_platformSpeechSynthesizer->setUtteranceDuration(Seconds(duration));
    return { };
}

unsigned Internals::minimumExpectedVoiceCount()
{
    // https://webkit.org/b/250656
#if PLATFORM(MAC)
    return 21;
#elif USE(GLIB)
    return 4;
#else
    return 1;
#endif
}

#endif

#if ENABLE(WEB_RTC)

void Internals::useMockRTCPeerConnectionFactory(const String& testCase)
{
    if (!WebRTCProvider::webRTCAvailable())
        return;

#if USE(LIBWEBRTC)
    RefPtr document = contextDocument();
    auto* provider = (document && document->page()) ? &downcast<LibWebRTCProvider>(document->page()->webRTCProvider()) : nullptr;
    WebCore::useMockRTCPeerConnectionFactory(provider, testCase);
#else
    UNUSED_PARAM(testCase);
#endif
}

void Internals::setICECandidateFiltering(bool enabled)
{
    RefPtr page = contextDocument()->page();
    if (!page)
        return;

    auto& rtcController = page->rtcController();
    if (enabled)
        rtcController.enableICECandidateFiltering();
    else
        rtcController.disableICECandidateFilteringForAllOrigins();
}

void Internals::setEnumeratingAllNetworkInterfacesEnabled(bool enabled)
{
#if USE(LIBWEBRTC)
    RefPtr document = contextDocument();
    RefPtr page = document->page();
    if (!page)
        return;
    auto& rtcProvider = downcast<LibWebRTCProvider>(page->webRTCProvider());
    if (enabled)
        rtcProvider.enableEnumeratingAllNetworkInterfaces();
    else
        rtcProvider.disableEnumeratingAllNetworkInterfaces();
#else
    UNUSED_PARAM(enabled);
#endif
}

void Internals::stopPeerConnection(RTCPeerConnection& connection)
{
    ActiveDOMObject& object = connection;
    object.stop();
}

void Internals::clearPeerConnectionFactory()
{
    if (RefPtr page = contextDocument()->page())
        page->webRTCProvider().clearFactory();
}

void Internals::clearWebRTCCodecsConnection()
{
#if USE(LIBWEBRTC)
    if (RefPtr page = contextDocument()->page()) {
        auto& rtcProvider = downcast<LibWebRTCProvider>(page->webRTCProvider());
        rtcProvider.clearCodecsConnectionForTesting();
    }
#endif
}

void Internals::applyRotationForOutgoingVideoSources(RTCPeerConnection& connection)
{
    connection.applyRotationForOutgoingVideoSources();
}

void Internals::setWebRTCH265Support(bool value)
{
    if (RefPtr page = contextDocument()->page()) {
        page->webRTCProvider().setH265Support(value);
        page->webRTCProvider().clearFactory();
    }
}

void Internals::setWebRTCVP9Support(bool supportVP9Profile0, bool supportVP9Profile2)
{
    if (RefPtr page = contextDocument()->page()) {
        page->webRTCProvider().setVP9Support(supportVP9Profile0, supportVP9Profile2);
        page->webRTCProvider().clearFactory();
    }
}

void Internals::disableWebRTCHardwareVP9()
{
#if USE(LIBWEBRTC)
    if (RefPtr page = contextDocument()->page()) {
        auto& rtcProvider = downcast<LibWebRTCProvider>(page->webRTCProvider());
        rtcProvider.setVP9HardwareSupportForTesting(false);
        rtcProvider.clearFactory();
    }
#endif
}

bool Internals::isSupportingVP9HardwareDecoder() const
{
#if USE(LIBWEBRTC)
    if (RefPtr page = contextDocument()->page()) {
        auto& rtcProvider = downcast<LibWebRTCProvider>(page->webRTCProvider());
        return rtcProvider.isSupportingVP9HardwareDecoder();
    }
#endif
    return false;
}

bool Internals::isSupportingAV1HardwareDecoder() const
{
#if USE(LIBWEBRTC)
    if (RefPtr page = contextDocument()->page()) {
        auto& rtcProvider = downcast<LibWebRTCProvider>(page->webRTCProvider());
        return rtcProvider.isSupportingAV1HardwareDecoder();
    }
#endif
    return false;
}

void Internals::isVP9HardwareDecoderUsed(RTCPeerConnection& connection, DOMPromiseDeferred<IDLBoolean>&& promise)
{
    connection.gatherDecoderImplementationName([promise = WTF::move(promise)](auto&& name) mutable {
        promise.resolve(!name.contains("(software)"_s));
    });
}

void Internals::setEnableWebRTCEncryption(bool value)
{
#if USE(LIBWEBRTC)
    if (auto* page = contextDocument()->page())
        page->settings().setWebRTCEncryptionEnabled(value);
#else
    UNUSED_PARAM(value);
#endif
}

bool Internals::hasPeerConnectionEnabledServiceClass(const RTCPeerConnection& connection)
{
    return protect(connection.backend())->shouldEnableServiceClass();
}

String Internals::dtlsKeyExchangeGroup(const RTCDtlsTransport& transport)
{
    return transport.keyExchangeGroupForTesting();
}
#endif // ENABLE(WEB_RTC)

#if ENABLE(MEDIA_STREAM)
void Internals::setShouldInterruptAudioOnPageVisibilityChange(bool shouldInterrupt)
{
    RefPtr document = contextDocument();
    if (auto* page = document->page())
        page->settings().setInterruptAudioOnPageVisibilityChangeEnabled(shouldInterrupt);
}
#endif // ENABLE(MEDIA_STREAM)

#if ENABLE(MEDIA_RECORDER)
static ExceptionOr<std::unique_ptr<MediaRecorderPrivate>> createRecorderMockSource(MediaStreamPrivate& stream, const MediaRecorderPrivateOptions&)
{
    return std::unique_ptr<MediaRecorderPrivate>(new MediaRecorderPrivateMock(stream));
}

void Internals::setCustomPrivateRecorderCreator()
{
    WebCore::MediaRecorder::setCustomPrivateRecorderCreator(createRecorderMockSource);
}
#endif // ENABLE(MEDIA_RECORDER)

ExceptionOr<Ref<DOMRect>> Internals::absoluteLineRectFromPoint(int x, int y)
{
    if (!contextDocument() || !contextDocument()->page())
        return Exception { ExceptionCode::InvalidAccessError };

    Ref document = *contextDocument();
    if (!document->frame() || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    Ref frame = *document->frame();
    Ref view = *document->view();
    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    auto position = frame->visiblePositionForPoint(view->rootViewToContents(IntPoint { x, y }));
    return DOMRect::create(position.absoluteSelectionBoundsForLine());
}

ExceptionOr<Ref<DOMRect>> Internals::absoluteCaretBounds()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return DOMRect::create(protect(document->frame()->selection())->absoluteCaretBounds());
}

ExceptionOr<bool> Internals::isCaretVisible()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->frame()->selection().isCaretVisible();
}

ExceptionOr<bool> Internals::isCaretBlinkingSuspended()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    
    return isCaretBlinkingSuspended(*document);
}

ExceptionOr<bool> Internals::isCaretBlinkingSuspended(Document& document)
{
    if (!document.frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return document.frame()->selection().isCaretBlinkingSuspended();
}

Ref<DOMRect> Internals::boundingBox(Element& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);
    CheckedPtr renderer = element.renderer();
    if (!renderer)
        return DOMRect::create();
    return DOMRect::create(renderer->absoluteBoundingBoxRectIgnoringTransforms());
}

Ref<DOMRect> Internals::boundingBoxInRootViewCoordinates(Element& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);
    return DOMRect::create(element.boundingBoxInRootViewCoordinates());
}

Ref<DOMRect> Internals::boundingBoxInMainFrameViewCoordinates(Element& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);
    return DOMRect::create(element.boundingBoxInMainFrameViewCoordinates());
}

ExceptionOr<unsigned> Internals::inspectorGridOverlayCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->inspectorController().gridOverlayCount();
}

ExceptionOr<unsigned> Internals::inspectorFlexOverlayCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->inspectorController().flexOverlayCount();
}

ExceptionOr<Ref<DOMRectList>> Internals::inspectorHighlightRects()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    InspectorOverlay::Highlight highlight;
    protect(document->page()->inspectorController())->getHighlight(highlight, InspectorOverlay::CoordinateSystem::View);
    return DOMRectList::create(highlight.quads);
}

ExceptionOr<Ref<DOMRectList>> Internals::inspectorFrameHighlightRects()
{
    RefPtr document { contextDocument() };
    RefPtr frame = document ? document->frame() : nullptr;
    if (!frame)
        return Exception { ExceptionCode::InvalidAccessError };

    InspectorOverlay::Highlight highlight;
    protect(frame->inspectorController())->getHighlight(highlight, InspectorOverlay::CoordinateSystem::Document);
    return DOMRectList::create(highlight.quads);
}

ExceptionOr<Ref<DOMRectList>> Internals::inspectorLocalRootHighlightRects()
{
    RefPtr document { contextDocument() };
    if (!document || !document->frame() || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    Ref rootFrame { document->frame()->rootFrame() };
    return DOMRectList::create(protect(document->page()->inspectorController())->highlightQuadsForLocalRootForTesting(rootFrame));
}

ExceptionOr<unsigned> Internals::inspectorPaintRectCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->page()->inspectorController())->paintRectCount();
}

ExceptionOr<bool> Internals::inspectorDrawsRulerBars()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->page()->inspectorController())->drawsRulerBars();
}

ExceptionOr<void> Internals::paintInspectorOverlay()
{
    RefPtr document = contextDocument();
    RefPtr view = document ? document->view() : nullptr;
    if (!view || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    // WebKitTestRunner does not paint the inspector's page overlay, so draw it here the way the overlay would.
    RefPtr imageBuffer = ImageBuffer::create(view->visibleContentRect().size(), RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, ColorSpace::SRGB(), PixelFormat::BGRA8);
    if (!imageBuffer)
        return Exception { ExceptionCode::InvalidStateError };

    protect(document->page()->inspectorController())->drawHighlight(imageBuffer->context());
    return { };
}

ExceptionOr<unsigned> Internals::markerCountForNode(Node& node, const String& markerType)
{
    OptionSet<DocumentMarkerType> markerTypes;
    if (!markerTypesFrom(markerType, markerTypes))
        return Exception { ExceptionCode::SyntaxError };

    Ref document = node.document();
    protect(document->editor())->updateEditorUINowIfScheduled();
    return protect(document->markers())->markersFor(node, markerTypes).size();
}

ExceptionOr<CheckedPtr<RenderedDocumentMarker>> Internals::markerAt(Node& node, const String& markerType, unsigned index)
{
    Ref document = node.document();
    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    OptionSet<DocumentMarkerType> markerTypes;
    if (!markerTypesFrom(markerType, markerTypes))
        return Exception { ExceptionCode::SyntaxError };

    protect(document->editor())->updateEditorUINowIfScheduled();

    auto markers = protect(document->markers())->markersFor(node, markerTypes);
    if (markers.size() <= index)
        return CheckedPtr<RenderedDocumentMarker> { };
    return CheckedPtr { markers[index].get() };
}

ExceptionOr<RefPtr<Range>> Internals::markerRangeForNode(Node& node, const String& markerType, unsigned index)
{
    auto result = markerAt(node, markerType, index);
    if (result.hasException())
        return result.releaseException();
    auto marker = result.releaseReturnValue();
    if (!marker)
        return nullptr;
    return { createLiveRange(makeSimpleRange(node, *marker)) };
}

ExceptionOr<String> Internals::markerDescriptionForNode(Node& node, const String& markerType, unsigned index)
{
    auto result = markerAt(node, markerType, index);
    if (result.hasException())
        return result.releaseException();
    auto marker = result.releaseReturnValue();
    if (!marker)
        return String();
    return String { marker->description() };
}

ExceptionOr<String> Internals::dumpMarkerRects(const String& markerTypeString)
{
    DocumentMarkerType markerType;
    if (!markerTypeFrom(markerTypeString, markerType))
        return Exception { ExceptionCode::SyntaxError };

    RefPtr contextDocument = this->contextDocument();
    CheckedRef markers = contextDocument->markers();
    markers->updateRectsForInvalidatedMarkersOfType(markerType);
    auto rects = markers->renderedRectsForMarkers(markerType);

    // FIXME: Using fixed precision here for width because of test results that contain numbers with specific precision. Would be nice to update the test results and move to default formatting.
    StringBuilder rectString;
    rectString.append("marker rects: "_s);
    for (const auto& rect : borrow(rects))
        rectString.append('(', rect.x(), ", "_s, rect.y(), ", "_s, FormattedNumber::fixedPrecision(rect.width()), ", "_s, rect.height(), ") "_s);
    return String { rectString.toString() };
}

ExceptionOr<void> Internals::setMarkedTextMatchesAreHighlighted(bool flag)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };
    protect(document->editor())->setMarkedTextMatchesAreHighlighted(flag);
    return { };
}

ExceptionOr<RefPtr<ImageData>> Internals::snapshotNode(Node& node)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayoutIgnorePendingStylesheets();

    SnapshotOptions options { { SnapshotFlags::DraggableElement }, PixelFormat::BGRA8, ColorSpace::SRGB() };

    RefPtr imageBuffer = WebCore::snapshotNode(protect(*document->frame()), node, WTF::move(options));
    if (!imageBuffer)
        return Exception { ExceptionCode::InvalidStateError, "Failed to create snapshot"_s };

    auto size = imageBuffer->logicalSize();
    IntRect sourceRect(IntPoint(), imageBuffer->calculateBackendSize(size,
        protect(document->frame())->page()->deviceScaleFactor()));

    PixelBufferFormat destinationFormat {
        AlphaPremultiplication::Unpremultiplied,
        PixelFormat::RGBA8,
        ColorSpace::SRGB()
    };

    auto pixelBuffer = imageBuffer->getPixelBuffer(destinationFormat, sourceRect);
    if (!pixelBuffer)
        return Exception { ExceptionCode::InvalidStateError, "Failed to get pixel buffer"_s };

    RefPtr byteArrayPixelBuffer = dynamicDowncast<ByteArrayPixelBuffer>(pixelBuffer.get());
    if (!byteArrayPixelBuffer)
        return Exception { ExceptionCode::InvalidStateError, "Pixel buffer is not a ByteArrayPixelBuffer"_s };

    RefPtr imageData = ImageData::create(WTF::move(byteArrayPixelBuffer));
    if (!imageData)
        return Exception { ExceptionCode::InvalidStateError, "Failed to create ImageData"_s };

    return imageData;
}

void Internals::invalidateFontCache()
{
    Page::invalidateAllFontCaches();
}

ExceptionOr<void> Internals::setLowPowerModeEnabled(bool isEnabled)
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    RefPtr page = document->page();
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    page->setLowPowerModeEnabledOverrideForTesting(isEnabled);
    return { };
}

ExceptionOr<void> Internals::setAggressiveThermalMitigationEnabled(bool isEnabled)
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    RefPtr page = document->page();
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    page->setAggressiveThermalMitigationEnabledForTesting(isEnabled);
    return { };
}

ExceptionOr<void> Internals::setOutsideViewportThrottlingEnabled(bool isEnabled)
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    RefPtr page = document->page();
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    page->setOutsideViewportThrottlingEnabledForTesting(isEnabled);
    return { };
}

ExceptionOr<void> Internals::setScrollViewPosition(int x, int y)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    Ref frameView = *document->view();
    auto oldClamping = frameView->scrollClamping();
    bool scrollbarsSuppressedOldValue = frameView->scrollbarsSuppressed();

    frameView->setScrollClamping(ScrollClamping::Unclamped);
    frameView->setScrollbarsSuppressed(false);
    frameView->setScrollOffsetFromInternals({ x, y });
    frameView->setScrollbarsSuppressed(scrollbarsSuppressedOldValue);
    frameView->setScrollClamping(oldClamping);

    return { };
}

ExceptionOr<void> Internals::unconstrainedScrollTo(Element& element, double x, double y)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    element.scrollTo(ScrollToOptions { { ScrollBehavior::Auto }, x, y }, ScrollClamping::Unclamped);

    Ref frameView = *document->view();
    frameView->setViewportConstrainedObjectsNeedLayout();

    return { };
}

ExceptionOr<void> Internals::scrollBySimulatingWheelEvent(Element& element, double deltaX, double deltaY)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!element.renderBox())
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedRef box = *element.renderBox();
    CheckedPtr<ScrollableArea> scrollableArea;

    if (&element == document->scrollingElementForAPI()) {

        RefPtr localFrame = dynamicDowncast<LocalFrame>(protect(box->frame())->mainFrame());
        if (!localFrame)
            return Exception { ExceptionCode::InvalidAccessError };

        RefPtr frameView = localFrame->view();
        if (!frameView || !frameView->isScrollable())
            return Exception { ExceptionCode::InvalidAccessError };

        scrollableArea = frameView;
    } else {
        if (!box->canBeScrolledAndHasScrollableArea())
            return Exception { ExceptionCode::InvalidAccessError };

        ASSERT(box->layer());
        scrollableArea = box->layer()->scrollableArea();
    }
    
    if (!scrollableArea)
        return Exception { ExceptionCode::InvalidAccessError };

    auto scrollingNodeID = scrollableArea->scrollingNodeID();
    if (!scrollingNodeID)
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr page = document->page();
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr scrollingCoordinator = page->scrollingCoordinator();
    if (!scrollingCoordinator)
        return Exception { ExceptionCode::InvalidAccessError };

    scrollingCoordinator->scrollBySimulatingWheelEventForTesting(*scrollingNodeID, FloatSize(deltaX, deltaY));

    return { };
}

ExceptionOr<Ref<DOMRect>> Internals::layoutViewportRect()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    Ref frameView = *document->view();
    return DOMRect::create(frameView->layoutViewportRect());
}

ExceptionOr<Ref<DOMRect>> Internals::visualViewportRect()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    Ref frameView = *document->view();
    return DOMRect::create(frameView->visualViewportRect());
}

ExceptionOr<Ref<DOMRect>> Internals::windowClipRect()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    Ref frameView = *document->view();
    return DOMRect::create(frameView->windowClipRect());
}

ExceptionOr<Ref<DOMRect>> Internals::exposedContentRect()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    Ref frameView = *document->view();
    return DOMRect::create(frameView->exposedContentRect().raw());
}

ExceptionOr<void> Internals::setViewIsTransparent(bool transparent)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setTransparent(transparent);
    return { };
}

ExceptionOr<String> Internals::viewBaseBackgroundColor()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    return serializationForCSS(document->view()->baseBackgroundColor());
}

ExceptionOr<void> Internals::setViewBaseBackgroundColor(const String& colorValue)
{
    RefPtr document = contextDocument();
    RefPtr view = document ? document->view() : nullptr;
    if (!view)
        return Exception { ExceptionCode::InvalidAccessError };

    if (colorValue == "transparent"_s) {
        view->setBaseBackgroundColor(Color::transparentBlack);
        return { };
    }
    if (colorValue == "white"_s) {
        view->setBaseBackgroundColor(Color::white);
        return { };
    }
    return Exception { ExceptionCode::SyntaxError };
}

ExceptionOr<void> Internals::setUnderPageBackgroundColorOverride(const String& colorValue)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    auto cssParserContext = document->cssParserContext();
    auto color = CSSPropertyParserHelpers::parseColorRaw(colorValue, cssParserContext, *document);
    if (!color.isValid())
        return Exception { ExceptionCode::SyntaxError };

    protect(document->page())->setUnderPageBackgroundColorOverride(WTF::move(color));
    return { };
}

ExceptionOr<String> Internals::documentBackgroundColor()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };
    return serializationForCSS(protect(document->view())->documentBackgroundColor());
}

ExceptionOr<String> Internals::textScaleMetaMode() const
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    switch (document->textScaleMeta()) {
    case TextScaleMeta::Legacy:
        return "legacy"_str;
    case TextScaleMeta::Scale:
        return "scale"_str;
    }
    ASSERT_NOT_REACHED();
    return "legacy"_str;
}

ExceptionOr<String> Internals::paintedCaretColor()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayoutIgnorePendingStylesheets();

    RefPtr frame = document->frame();
    if (!frame)
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedRef selection = frame->selection();
    if (!selection->selection().isCaret())
        return Exception { ExceptionCode::InvalidStateError, "There is no caret selection"_s };

    auto caretColor = selection->paintedCaretColor();
    if (!caretColor.isValid())
        return Exception { ExceptionCode::InvalidStateError, "The platform does not resolve a caret color"_s };

    return serializationForCSS(caretColor);
}

ExceptionOr<void> Internals::setPagination(const String& mode, int gap, int pageLength)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    Pagination pagination;
    if (mode == "Unpaginated"_s)
        pagination.mode = Pagination::Mode::Unpaginated;
    else if (mode == "LeftToRightPaginated"_s)
        pagination.mode = Pagination::Mode::LeftToRightPaginated;
    else if (mode == "RightToLeftPaginated"_s)
        pagination.mode = Pagination::Mode::RightToLeftPaginated;
    else if (mode == "TopToBottomPaginated"_s)
        pagination.mode = Pagination::Mode::TopToBottomPaginated;
    else if (mode == "BottomToTopPaginated"_s)
        pagination.mode = Pagination::Mode::BottomToTopPaginated;
    else
        return Exception { ExceptionCode::SyntaxError };

    pagination.gap = gap;
    pagination.pageLength = pageLength;
    protect(document->page())->setPagination(pagination);

    return { };
}

ExceptionOr<uint64_t> Internals::lineIndexAfterPageBreak(Element& element)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer() || !is<RenderBlockFlow>(element.renderer()))
        return Exception { ExceptionCode::NotFoundError };
    CheckedRef blockFlow = downcast<RenderBlockFlow>(*element.renderer());
    if (!blockFlow->childrenInline())
        return Exception { ExceptionCode::NotFoundError };

    size_t lineIndex = 0;
    for (auto lineBox = InlineIterator::firstLineBoxFor(blockFlow); lineBox; lineBox.traverseNext(), ++lineIndex) {
        if (lineBox->isFirstAfterPageBreak())
            return lineIndex;
    }
    return Exception { ExceptionCode::NotFoundError };
}

ExceptionOr<String> Internals::configurationForViewport(float devicePixelRatio, int deviceWidth, int deviceHeight, int availableWidth, int availableHeight)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    const int defaultLayoutWidthForNonMobilePages = 980;

    ViewportArguments arguments = protect(document->page())->viewportArguments();
    ViewportAttributes attributes = computeViewportAttributes(arguments, defaultLayoutWidthForNonMobilePages, deviceWidth, deviceHeight, devicePixelRatio, IntSize(availableWidth, availableHeight));
    restrictMinimumScaleFactorToViewportSize(attributes, IntSize(availableWidth, availableHeight), devicePixelRatio);
    restrictScaleFactorToInitialScaleIfNotUserScalable(attributes);

    // FIXME: Using fixed precision here because of test results that contain numbers with specific precision. Would be nice to update the test results and move to default formatting.
    return makeString("viewport size "_s, FormattedNumber::fixedPrecision(attributes.layoutSize.width()), 'x', FormattedNumber::fixedPrecision(attributes.layoutSize.height()), " scale "_s, FormattedNumber::fixedPrecision(attributes.initialScale), " with limits ["_s, FormattedNumber::fixedPrecision(attributes.minimumScale), ", "_s, FormattedNumber::fixedPrecision(attributes.maximumScale), "] and userScalable "_s, (attributes.userScalable ? "true"_s : "false"_s));
}

ExceptionOr<bool> Internals::wasLastChangeUserEdit(Element& textField)
{
    if (auto* input = dynamicDowncast<HTMLInputElement>(textField))
        return input->lastChangeWasUserEdit();

    if (auto* textArea = dynamicDowncast<HTMLTextAreaElement>(textField))
        return textArea->lastChangeWasUserEdit();

    return Exception { ExceptionCode::InvalidNodeTypeError };
}

bool Internals::elementShouldAutoComplete(HTMLInputElement& element)
{
    return element.shouldAutocomplete();
}

void Internals::setValueForUser(HTMLInputElement& element, const String& value)
{
    element.setValueForUser(value);
}

void Internals::setAutofilled(HTMLInputElement& element, bool enabled)
{
    element.setAutofilled(enabled);
}

void Internals::setAutofilledAndViewable(HTMLInputElement& element, bool enabled)
{
    element.setAutofilledAndViewable(enabled);
}

void Internals::setAutofilledAndObscured(HTMLInputElement& element, bool enabled)
{
    element.setAutofilledAndObscured(enabled);
}

NODELETE static AutoFillButtonType toAutofillButtonType(Internals::AutoFillButtonType type)
{
    switch (type) {
    case Internals::AutoFillButtonType::None:
        return AutoFillButtonType::None;
    case Internals::AutoFillButtonType::Credentials:
        return AutoFillButtonType::Credentials;
    case Internals::AutoFillButtonType::Contacts:
        return AutoFillButtonType::Contacts;
    case Internals::AutoFillButtonType::StrongPassword:
        return AutoFillButtonType::StrongPassword;
    case Internals::AutoFillButtonType::CreditCard:
        return AutoFillButtonType::CreditCard;
    case Internals::AutoFillButtonType::Loading:
        return AutoFillButtonType::Loading;
    }
    ASSERT_NOT_REACHED();
    return AutoFillButtonType::None;
}

NODELETE static Internals::AutoFillButtonType toInternalsAutofillButtonType(AutoFillButtonType type)
{
    switch (type) {
    case AutoFillButtonType::None:
        return Internals::AutoFillButtonType::None;
    case AutoFillButtonType::Credentials:
        return Internals::AutoFillButtonType::Credentials;
    case AutoFillButtonType::Contacts:
        return Internals::AutoFillButtonType::Contacts;
    case AutoFillButtonType::StrongPassword:
        return Internals::AutoFillButtonType::StrongPassword;
    case AutoFillButtonType::CreditCard:
        return Internals::AutoFillButtonType::CreditCard;
    case AutoFillButtonType::Loading:
        return Internals::AutoFillButtonType::Loading;
    }
    ASSERT_NOT_REACHED();
    return Internals::AutoFillButtonType::None;
}

void Internals::setAutofillButtonType(HTMLInputElement& element, AutoFillButtonType type)
{
    element.setAutofillButtonType(toAutofillButtonType(type));
}

auto Internals::autofillButtonType(const HTMLInputElement& element) -> AutoFillButtonType
{
    return toInternalsAutofillButtonType(element.autofillButtonType());
}

auto Internals::lastAutofillButtonType(const HTMLInputElement& element) -> AutoFillButtonType
{
    return toInternalsAutofillButtonType(element.lastAutofillButtonType());
}

Vector<String> Internals::recentSearches(const HTMLInputElement& element)
{
    RefPtr searchInputType = dynamicDowncast<SearchInputType>(*element.inputType());
    if (!searchInputType)
        return { };

    Vector<String> result;
    for (auto search : searchInputType->recentSearches())
        result.append(search.string);

    return result;
}

ExceptionOr<void> Internals::scrollElementToRect(Element& element, int x, int y, int w, int h)
{
    RefPtr frameView = protect(element.document())->view();
    if (!frameView)
        return Exception { ExceptionCode::InvalidAccessError };
    frameView->scrollElementToRect(element, { x, y, w, h });
    return { };
}

ExceptionOr<String> Internals::autofillFieldName(Element& element)
{
    if (auto* formControl = dynamicDowncast<HTMLFormControlElement>(element))
        return String { formControl->autofillData().fieldName };

    return Exception { ExceptionCode::InvalidNodeTypeError };
}

void Internals::allowAutofillForCurrentWorld(JSC::JSGlobalObject& globalObject)
{
    currentWorld(globalObject).setAllowAutofill();
}

ExceptionOr<void> Internals::invalidateControlTints()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->invalidateControlTints();
    return { };
}

RefPtr<Range> Internals::rangeFromLocationAndLength(Element& scope, unsigned rangeLocation, unsigned rangeLength)
{
    return createLiveRange(resolveCharacterRange(makeRangeSelectingNodeContents(scope), { rangeLocation, rangeLength }));
}

unsigned Internals::locationFromRange(Element& scope, const Range& range)
{
    return clampTo<unsigned>(characterRange(makeBoundaryPointBeforeNodeContents(scope), makeSimpleRange(range)).location);
}

unsigned Internals::lengthFromRange(Element& scope, const Range& range)
{
    return clampTo<unsigned>(characterRange(makeBoundaryPointBeforeNodeContents(scope), makeSimpleRange(range)).length);
}

String Internals::rangeAsText(const Range& liveRange)
{
    auto range = makeSimpleRange(liveRange);
    protect(range.start.document())->updateLayout();
    return plainText(range);
}

// FIXME: Move this to StringConcatenate.h.
static String join(Vector<String>&& strings)
{
    StringBuilder result;
    for (auto& string : borrow(strings))
        result.append(WTF::move(string));
    return result.toString();
}

String Internals::rangeAsTextUsingBackwardsTextIterator(const Range& liveRange)
{
    auto range = makeSimpleRange(liveRange);
    protect(range.start.document())->updateLayout();
    Vector<String> strings;
    for (SimplifiedBackwardsTextIterator backwardsIterator(range); !backwardsIterator.atEnd(); backwardsIterator.advance())
        strings.append(backwardsIterator.text().toString());
    strings.reverse();
    return join(WTF::move(strings));
}

Ref<Range> Internals::subrange(Range& liveRange, unsigned rangeLocation, unsigned rangeLength)
{
    auto range = makeSimpleRange(liveRange);
    protect(range.start.document())->updateLayout();
    return createLiveRange(resolveCharacterRange(range, { rangeLocation, rangeLength }));
}

RefPtr<Range> Internals::rangeOfStringNearLocation(const Range& liveRange, const String& text, unsigned targetOffset)
{
    auto range = makeSimpleRange(liveRange);
    protect(range.start.document())->updateLayout();
    return createLiveRange(findClosestPlainText(range, text, { }, targetOffset));
}

unsigned Internals::computeNodeIndexCount() const
{
    return Node::computeNodeIndexCountForTesting();
}

Vector<Internals::TextIteratorState> Internals::statesOfTextIterator(const Range& liveRange)
{
    auto simpleRange = makeSimpleRange(liveRange);
    protect(simpleRange.start.document())->updateLayout();

    Vector<TextIteratorState> states;
    for (TextIterator it(simpleRange); !it.atEnd(); it.advance())
        states.append({ it.text().toString(), createLiveRange(it.range()) });
    return states;
}

String Internals::textFragmentDirectiveForRange(const Range& range)
{
    auto simpleRange = makeSimpleRange(range);
    protect(simpleRange.start.document())->updateLayout();
    return FragmentDirectiveGenerator(simpleRange).urlWithFragment().string();
}

#if !PLATFORM(MAC)
ExceptionOr<RefPtr<Range>> Internals::rangeForDictionaryLookupAtLocation(int, int)
{
    return Exception { ExceptionCode::InvalidAccessError };
}
#endif

ExceptionOr<void> Internals::setDelegatesScrolling(bool enabled)
{
    RefPtr document = contextDocument();
    // Delegate scrolling is valid only on mainframe's view.
    if (!document || !document->view() || !document->page() || &document->page()->mainFrame() != document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setDelegatedScrollingMode(enabled ? DelegatedScrollingMode::DelegatedToNativeScrollView : DelegatedScrollingMode::NotDelegated);
    return { };
}

ExceptionOr<bool> Internals::delegatesScrollingToNativeView()
{
    RefPtr document = contextDocument();
    if (!document || !document->view() || !document->page() || &document->page()->mainFrame() != document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->view()->delegatesScrollingToNativeView();
}

ExceptionOr<uint64_t> Internals::lastSpellCheckRequestSequence()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    auto lastRequestIdentifier = document->editor().spellChecker().lastRequestIdentifier();
    return lastRequestIdentifier ? lastRequestIdentifier->toUInt64() : 0;
}

ExceptionOr<uint64_t> Internals::lastSpellCheckProcessedSequence()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    auto lastProcessedIdentifier = document->editor().spellChecker().lastProcessedIdentifier();
    return lastProcessedIdentifier ? lastProcessedIdentifier->toUInt64() : 0;
}

void Internals::advanceToNextMisspelling()
{
#if !PLATFORM(IOS_FAMILY)
    if (RefPtr document = contextDocument())
        protect(document->editor())->advanceToNextMisspelling();
#endif
}

Vector<String> Internals::userPreferredLanguages() const
{
    const auto languages = WTF::userPreferredLanguages(ShouldMinimizeLanguages::No);
    return WTF::map(languages, [](const RefPtr<StringImpl>& language) -> String {
        return language.get();
    });
}

void Internals::setUserPreferredLanguages(const Vector<String>& languages)
{
    overrideUserPreferredLanguages(WTF::map(languages, [](auto& language) -> RefPtr<StringImpl> {
        return language.impl();
    }));
}

Vector<String> Internals::userPreferredAudioCharacteristics() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Vector<String>();
#if ENABLE(VIDEO)
    return protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->preferredAudioCharacteristics();
#else
    return Vector<String>();
#endif
}

void Internals::setUserPreferredAudioCharacteristic(const String& characteristic)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;
#if ENABLE(VIDEO)
    protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->setPreferredAudioCharacteristic(characteristic);
#else
    UNUSED_PARAM(characteristic);
#endif
}

ExceptionOr<unsigned> Internals::wheelEventHandlerCount()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    return document->wheelEventHandlerCount();
}

ExceptionOr<unsigned> Internals::touchEventHandlerCount()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    return document->touchEventHandlerCount();
}

ExceptionOr<Ref<DOMRectList>> Internals::touchEventRectsForEvent(const String& eventName)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    std::array<EventTrackingRegions::EventType, 4> touchEvents = { {
        EventTrackingRegions::EventType::Touchstart,
        EventTrackingRegions::EventType::Touchmove,
        EventTrackingRegions::EventType::Touchend,
        EventTrackingRegions::EventType::Touchforcechange,
    } };

    std::optional<EventTrackingRegions::EventType> touchEvent;
    for (auto event : touchEvents) {
        if (eventName == EventTrackingRegions::eventName(event)) {
            touchEvent = event;
            break;
        }
    }

    if (!touchEvent)
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->page())->touchEventRectsForEventForTesting(touchEvent.value());
}

ExceptionOr<Ref<DOMRectList>> Internals::passiveTouchEventListenerRects()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->page())->passiveTouchEventListenerRectsForTesting();
}

// FIXME: Remove the document argument. It is almost always the same as
// contextDocument(), with the exception of a few tests that pass a
// different document, and could just make the call through another Internals
// instance instead.
ExceptionOr<RefPtr<NodeList>> Internals::nodesFromRect(Document& document, int centerX, int centerY, unsigned topPadding, unsigned rightPadding, unsigned bottomPadding, unsigned leftPadding, bool ignoreClipping, bool allowUserAgentShadowContent, bool allowChildFrameContent) const
{
    if (!document.frame() || !document.frame()->view())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr frame = document.frame();
    RefPtr frameView = document.view();
    CheckedPtr renderView = document.renderView();
    if (!renderView)
        return nullptr;

    document.updateLayout(LayoutOptions::IgnorePendingStylesheets);

    float zoomFactor = frame->pageZoomFactor();
    LayoutPoint point(centerX * zoomFactor + frameView->scrollX(), centerY * zoomFactor + frameView->scrollY());

    OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::CollectMultipleElements };
    if (ignoreClipping)
        hitType.add(HitTestRequest::Type::IgnoreClipping);
    if (!allowUserAgentShadowContent)
        hitType.add(HitTestRequest::Type::DisallowUserAgentShadowContent);
    if (allowChildFrameContent)
        hitType.add(HitTestRequest::Type::AllowChildFrameContent);

    HitTestRequest request(hitType);

    auto hitTestResult = [&] {
        auto size = LayoutSize { leftPadding + rightPadding + 1, topPadding + bottomPadding + 1 };
        if (size.isEmpty())
            return HitTestResult { point };
        auto adjustedPosition = LayoutPoint { flooredIntPoint(point) } - LayoutSize  { leftPadding, topPadding };
        return HitTestResult { LayoutRect { adjustedPosition, size } };
    }();
    // When ignoreClipping is false, this method returns null for coordinates outside of the viewport.
    if (!request.ignoreClipping() && !hitTestResult.hitTestLocation().intersects(LayoutRect { frameView->visibleContentRect() }))
        return nullptr;

    document.hitTest(request, hitTestResult);
    auto matches = WTF::map(hitTestResult.listBasedTestResult(), [](const auto& node) { return node.copyRef(); });
    return RefPtr<NodeList> { StaticNodeList::create(WTF::move(matches)) };
}

ExceptionOr<RefPtr<Node>> Internals::nodeFromPointIncludingChildFrames(Document& document, int x, int y) const
{
    if (!document.frame() || !document.frame()->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document.updateLayout(LayoutOptions::IgnorePendingStylesheets);

    RefPtr localFrame = document.frame();
    if (!localFrame)
        return RefPtr<Node> { };

    constexpr OptionSet<HitTestRequest::Type> hitType {
        HitTestRequest::Type::ReadOnly,
        HitTestRequest::Type::Active,
        HitTestRequest::Type::DisallowUserAgentShadowContent,
        HitTestRequest::Type::AllowChildFrameContent,
    };
    auto result = localFrame->eventHandler().hitTestResultAtPoint(IntPoint(x, y), hitType);
    return RefPtr<Node> { result.innerNode() };
}

class GetCallerCodeBlockFunctor {
public:
    GetCallerCodeBlockFunctor()
        : m_iterations(0)
        , m_codeBlock(0)
    {
    }

    NODELETE IterationStatus operator()(StackVisitor& visitor) const
    {
        ++m_iterations;
        if (m_iterations < 2)
            return IterationStatus::Continue;

        m_codeBlock = visitor->codeBlock();
        return IterationStatus::Done;
    }

    NODELETE CodeBlock* codeBlock() const { return m_codeBlock; }

private:
    mutable int m_iterations;
    mutable CodeBlock* m_codeBlock;
};

String Internals::parserMetaData(JSC::JSValue code)
{
    auto& vm = protect(contextDocument())->vm();
    auto callFrame = vm.topCallFrame;
    auto* globalObject = callFrame->lexicalGlobalObject(vm);

    ScriptExecutable* executable;
    if (!code || code.isNull() || code.isUndefined()) {
        GetCallerCodeBlockFunctor iter;
        StackVisitor::visit(callFrame, vm, iter);
        executable = iter.codeBlock()->ownerExecutable();
    } else if (code.isCallable())
        executable = downcast<JSFunction>(code.toObject(globalObject))->jsExecutable();
    else
        return String();

    ASCIILiteral prefix;
    String functionName;
    ASCIILiteral suffix = ""_s;

    if (auto* functionExecutable = dynamicDowncast<FunctionExecutable>(executable)) {
        prefix = "function \""_s;
        functionName = functionExecutable->ecmaName().string();
        suffix = "\""_s;
    } else if (executable->isEvalExecutable())
        prefix = "eval"_s;
    else if (executable->isModuleProgramExecutable())
        prefix = "module"_s;
    else if (executable->isProgramExecutable())
        prefix = "program"_s;
    else
        RELEASE_ASSERT_NOT_REACHED();

    return makeString(prefix, functionName, suffix, " { "_s,
        executable->firstLine(), ':', executable->startColumn(), " - "_s,
        executable->lastLine(), ':', executable->endColumn(), " }"_s);
}

void Internals::updateEditorUINowIfScheduled()
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr frame = document->frame())
            protect(frame->editor())->updateEditorUINowIfScheduled();
    }
}

bool Internals::hasMarkerFor(DocumentMarkerType type, int from, int length)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return false;

    updateEditorUINowIfScheduled();

    return protect(document->editor())->selectionStartHasMarkerFor(type, from, length);
}

ExceptionOr<void> Internals::setMarkerFor(const String& markerTypeString, int from, int length, const String& data)
{
    DocumentMarkerType markerType;
    if (!markerTypeFrom(markerTypeString, markerType))
        return Exception { ExceptionCode::SyntaxError };

    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return { };

    updateEditorUINowIfScheduled();

    protect(document->editor())->selectionStartSetMarkerForTesting(markerType, from, length, data);
    return { };
}

bool Internals::hasSpellingMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::Spelling, from, length);
}

bool Internals::hasGrammarMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::Grammar, from, length);
}

unsigned Internals::appliedGrammarTextEffectCount() const
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;
    return protect(document->markers())->appliedGrammarTextEffectCount();
}

bool Internals::isAlternativeTextUIActive() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return false;
    return protect(protect(document->frame())->editor())->isAlternativeTextUIActive();
}

bool Internals::hasAutocorrectedMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::Autocorrected, from, length);
}

bool Internals::hasDictationAlternativesMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::DictationAlternatives, from, length);
}

bool Internals::hasCorrectionIndicatorMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::CorrectionIndicator, from, length);
}

#if ENABLE(WRITING_TOOLS)
bool Internals::hasWritingToolsTextSuggestionMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::WritingToolsTextSuggestion, from, length);
}

bool Internals::writingToolsAvailable() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return false;

    return document->page()->chrome().client().writingToolsAvailable();
}
#endif

bool Internals::hasTransparentContentMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::TransparentContent, from, length);
}

bool Internals::hasDictationStreamingOpacityMarker(int from, int length)
{
    return hasMarkerFor(DocumentMarkerType::DictationStreamingOpacity, from, length);
}

void Internals::setContinuousSpellCheckingEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

    RefPtr editor = contextDocument->editor();
    if (enabled != editor->isContinuousSpellCheckingEnabled())
        editor->toggleContinuousSpellChecking();
}

void Internals::setAutomaticQuoteSubstitutionEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    RefPtr editor = contextDocument->editor();
    if (enabled != editor->isAutomaticQuoteSubstitutionEnabled())
        editor->toggleAutomaticQuoteSubstitution();
#else
    UNUSED_PARAM(enabled);
#endif
}

void Internals::setAutomaticLinkDetectionEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    RefPtr editor = contextDocument->editor();
    if (enabled != editor->isAutomaticLinkDetectionEnabled())
        editor->toggleAutomaticLinkDetection();
#else
    UNUSED_PARAM(enabled);
#endif
}

ExceptionOr<bool> Internals::testProcessIncomingSyncMessagesWhenWaitingForSyncReply()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidStateError };
    return document->page()->chrome().client().testProcessIncomingSyncMessagesWhenWaitingForSyncReply();
}

void Internals::setAutomaticDashSubstitutionEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    Ref editor = contextDocument->editor();
    if (enabled != editor->isAutomaticDashSubstitutionEnabled())
        editor->toggleAutomaticDashSubstitution();
#else
    UNUSED_PARAM(enabled);
#endif
}

void Internals::setAutomaticTextReplacementEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    Ref editor = contextDocument->editor();
    if (enabled != editor->isAutomaticTextReplacementEnabled())
        editor->toggleAutomaticTextReplacement();
#else
    UNUSED_PARAM(enabled);
#endif
}

void Internals::setAutomaticSpellingCorrectionEnabled(bool enabled)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    Ref editor = contextDocument->editor();
    if (enabled != editor->isAutomaticSpellingCorrectionEnabled())
        editor->toggleAutomaticSpellingCorrection();
#else
    UNUSED_PARAM(enabled);
#endif
}

bool Internals::isSpellcheckDisabledExceptTextReplacement(const HTMLInputElement& element) const
{
    return element.isSpellcheckDisabledExceptTextReplacement();
}

void Internals::handleAcceptedCandidate(const String& candidate, unsigned location, unsigned length)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument || !contextDocument->frame())
        return;

    TextCheckingResult result;
    result.type = TextCheckingType::None;
    result.range = { location, length };
    result.replacement = candidate;
    protect(contextDocument->editor())->handleAcceptedCandidate(result);
}

void Internals::changeSelectionListType()
{
    if (RefPtr frame = this->frame())
        protect(frame->editor())->changeSelectionListType();
}

void Internals::changeBackToReplacedString(const String& replacedString)
{
    if (RefPtr frame = this->frame())
        protect(frame->editor())->changeBackToReplacedString(replacedString);
}

bool Internals::isOverwriteModeEnabled()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return false;

    return document->editor().isOverwriteModeEnabled();
}

void Internals::toggleOverwriteModeEnabled()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return;

    protect(document->editor())->toggleOverwriteModeEnabled();
}

static ExceptionOr<FindOptions> parseFindOptions(const Vector<String>& optionList)
{
    struct FlagListEntry {
        ASCIILiteral name;
        FindOption value;
    };
    static constexpr auto flagList = WTF::toArray<FlagListEntry>({
        { "CaseInsensitive"_s, FindOption::CaseInsensitive },
        { "AtWordStarts"_s, FindOption::AtWordStarts },
        { "TreatMedialCapitalAsWordStart"_s, FindOption::TreatMedialCapitalAsWordStart },
        { "Backwards"_s, FindOption::Backwards },
        { "WrapAround"_s, FindOption::WrapAround },
        { "StartInSelection"_s, FindOption::StartInSelection },
        { "DoNotRevealSelection"_s, FindOption::DoNotRevealSelection },
        { "AtWordEnds"_s, FindOption::AtWordEnds },
        { "DoNotTraverseFlatTree"_s, FindOption::DoNotTraverseFlatTree },
    });
    FindOptions result;
    for (auto& option : borrow(optionList)) {
        bool found = false;
        for (auto& flag : flagList) {
            if (flag.name == option) {
                result.add(flag.value);
                found = true;
                break;
            }
        }
        if (!found)
            return Exception { ExceptionCode::SyntaxError };
    }
    return result;
}

ExceptionOr<RefPtr<Range>> Internals::rangeOfString(const String& text, RefPtr<Range>&& referenceRange, const Vector<String>& findOptions)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedOptions = parseFindOptions(findOptions);
    if (parsedOptions.hasException())
        return parsedOptions.releaseException();

    return createLiveRange(protect(document->editor())->rangeOfString(text, makeSimpleRange(referenceRange), parsedOptions.releaseReturnValue()));
}

ExceptionOr<unsigned> Internals::countMatchesForText(const String& text, const Vector<String>& findOptions, const String& markMatches)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedOptions = parseFindOptions(findOptions);
    if (parsedOptions.hasException())
        return parsedOptions.releaseException();

    bool mark = markMatches == "mark"_s;
    return protect(document->editor())->countMatchesForText(text, std::nullopt, parsedOptions.releaseReturnValue(), 1000, mark, nullptr);
}

void Internals::setCachedFindMatchBufferLimitForTesting(unsigned maximumRunCount)
{
    CachedMatchFinder::setMaximumRunCountForTesting(maximumRunCount);
}

ExceptionOr<unsigned> Internals::countFindMatches(const String& text, const Vector<String>& findOptions)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedOptions = parseFindOptions(findOptions);
    if (parsedOptions.hasException())
        return parsedOptions.releaseException();

    return protect(document->page())->countFindMatches(text, parsedOptions.releaseReturnValue(), 1000);
}

#if ENABLE(VIDEO)
ExceptionOr<Vector<double>> Internals::findCueMatches(const String& text, const Vector<String>& findOptions)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedOptions = parseFindOptions(findOptions);
    if (parsedOptions.hasException())
        return parsedOptions.releaseException();

    auto matches = protect(document->page())->findCueMatches(text, parsedOptions.releaseReturnValue());
    return WTF::map(matches, [](const auto& match) -> double {
        return match.seekTime.toDouble();
    });
}

void Internals::clearFindCaptionTracks()
{
    if (RefPtr document = contextDocument(); document && document->page())
        protect(document->page())->clearFindCaptionTracks();
}
#endif

unsigned Internals::numberOfIDBTransactions() const
{
    return IDBTransaction::numberOfIDBTransactions;
}

unsigned Internals::numberOfLiveNodes() const
{
    unsigned nodeCount = 0;
    for (auto& document : Document::allDocuments())
        nodeCount += document->referencingNodeCount();
    return nodeCount;
}

unsigned Internals::numberOfLiveDocuments() const
{
    return Document::allDocuments().size();
}

unsigned Internals::referencingNodeCount(const Document& document) const
{
    return document.referencingNodeCount();
}

ExceptionOr<void> Internals::executeOpportunisticallyScheduledTasks() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };
    protect(document->page())->performOpportunisticallyScheduledTasks(MonotonicTime::now());
    return { };
}

ExceptionOr<void> Internals::releaseMemoryNow() const
{
    WebCore::releaseMemory(Critical::Yes, Synchronous::Yes);
    return { };
}

#if ENABLE(WEB_AUDIO)
uint64_t Internals::baseAudioContextIdentifier(const BaseAudioContext& context)
{
    return context.contextID();
}

bool Internals::isBaseAudioContextAlive(uint64_t contextID)
{
    ASSERT(contextID);
    return BaseAudioContext::isContextAlive(contextID);
}

bool Internals::hasAudioWorkletGlobalScope(const Document& document)
{
    return AudioWorkletGlobalScope::hasScopeForDocument(document.identifier());
}
#endif // ENABLE(WEB_AUDIO)

unsigned Internals::numberOfIntersectionObservers(const Document& document) const
{
    return document.numberOfIntersectionObservers();
}

unsigned Internals::numberOfResizeObservers(const Document& document) const
{
    return document.numberOfResizeObservers();
}

String Internals::documentIdentifier(const Document& document) const
{
    return document.identifier().object().toString();
}

static String describeDocumentRecord(const SecurityOriginData& origin, const PolicyContainer& policyContainer)
{
    return makeString(
        "origin: "_s, origin.isOpaque() ? "opaque"_s : origin.toString(), '\n',
        interleave(policyContainer.contentSecurityPolicyResponseHeaders.headers(), [](auto& builder, auto& header) {
            builder.append("csp: "_s, header.first, " ("_s, static_cast<unsigned>(header.second), ")\n"_s);
        }, ""_s),
        "coep: "_s, static_cast<unsigned>(policyContainer.crossOriginEmbedderPolicy.value), '/', static_cast<unsigned>(policyContainer.crossOriginEmbedderPolicy.reportOnlyValue), '\n',
        "coop: "_s, static_cast<unsigned>(policyContainer.crossOriginOpenerPolicy.value), '/', static_cast<unsigned>(policyContainer.crossOriginOpenerPolicy.reportOnlyValue), '\n',
        "document isolation policy: "_s, static_cast<unsigned>(policyContainer.documentIsolationPolicy.value), '\n',
        "referrer policy: "_s, static_cast<unsigned>(policyContainer.referrerPolicy), '\n',
        "ip address space: "_s, static_cast<unsigned>(policyContainer.ipAddressSpace), '\n');
}

String Internals::documentPolicyRecord(const Document& document) const
{
    return describeDocumentRecord(document.securityOrigin().data(), document.policyContainer());
}

void Internals::networkDocumentRecord(const Document& document, DOMPromiseDeferred<IDLNullable<IDLDOMString>>&& promise)
{
    RefPtr frame = this->frame();
    if (!frame)
        return promise.resolve(String { });
    frame->loader().client().networkClientSettingsForTesting(document.identifier(), [promise = WTF::move(promise)](std::optional<SecurityOriginData>&& origin, PolicyContainer&& policyContainer) mutable {
        if (!origin)
            return promise.resolve(String { });
        promise.resolve(describeDocumentRecord(*origin, policyContainer));
    });
}

ExceptionOr<bool> Internals::isDocumentAlive(const String& documentIdentifier) const
{
    auto uuid = WTF::UUID::parseVersion4(documentIdentifier);
    if (!uuid)
        return Exception { ExceptionCode::InvalidAccessError };
    return Document::allDocumentsMap().contains({ *uuid, Process::identifier() });
}

uint64_t Internals::messagePortIdentifier(const MessagePort& port) const
{
    return port.identifier().portIdentifier.toUInt64();
}

bool Internals::isMessagePortAlive(uint64_t messagePortIdentifier) const
{
    MessagePortIdentifier portIdentifier { Process::identifier(), AtomicObjectIdentifier<PortIdentifierType>(messagePortIdentifier) };
    return MessagePort::isMessagePortAliveForTesting(portIdentifier);
}

uint64_t Internals::storageAreaMapCount() const
{
    RefPtr page = contextDocument() ? contextDocument()->page() : nullptr;
    if (!page)
        return 0;

    return protect(page->storageNamespaceProvider().localStorageNamespace(page->sessionID()))->storageAreaMapCountForTesting();
}

uint64_t Internals::elementIdentifier(Element& element) const
{
    return element.nodeIdentifier().toUInt64();
}

bool Internals::isElementAlive(uint64_t elementIdentifier) const
{
    return Node::fromIdentifier(ObjectIdentifier<NodeIdentifierType>(elementIdentifier));
}

uint64_t Internals::pageIdentifier(const Document& document) const
{
    return document.pageID() ? document.pageID()->toUInt64() : 0;
}

bool Internals::isAnyWorkletGlobalScopeAlive() const
{
    return WorkletGlobalScope::numberOfWorkletGlobalScopes();
}

String Internals::serviceWorkerClientInternalIdentifier(const Document& document) const
{
    return document.identifier().toString();
}

RefPtr<WindowProxy> Internals::openDummyInspectorFrontend(const String& url)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return nullptr;

    RefPtr inspectedPage = document->page();
    RefPtr localMainFrame = dynamicDowncast<LocalFrame>(inspectedPage->mainFrame());
    if (!localMainFrame)
        return nullptr;

    RefPtr window = localMainFrame->document()->window();
    if (!window)
        return nullptr;

#if PLATFORM(WPE)
    WTF::registerInspectorResourceIfNeeded();
#endif

    auto frontendWindowProxy = window->open(*window, *window, url, emptyAtom(), emptyString()).releaseReturnValue();
    m_inspectorFrontend = InspectorStubFrontend::create(*inspectedPage, *localMainFrame, downcast<LocalDOMWindow>(frontendWindowProxy->window()));
    return frontendWindowProxy;
}

void Internals::closeDummyInspectorFrontend()
{
    m_inspectorFrontend = nullptr;
}

ExceptionOr<void> Internals::setInspectorIsUnderTest(bool isUnderTest)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    document->page()->inspectorController().setIsUnderTest(isUnderTest);
    return { };
}

unsigned Internals::numberOfScrollableAreas()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return 0;

    unsigned count = 0;
    RefPtr frame = document->frame();
    if (frame->view()->scrollableAreas())
        count += frame->view()->scrollableAreas()->computeSize();

    for (RefPtr child = frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        RefPtr localChild = dynamicDowncast<LocalFrame>(child);
        if (!localChild)
            continue;
        RefPtr frameView = localChild->view();
        if (!frameView)
            continue;
        if (frameView->scrollableAreas())
            count += frameView->scrollableAreas()->computeSize();
    }

    return count;
}

ExceptionOr<bool> Internals::isPageBoxVisible(int pageNumber)
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    return document->isPageBoxVisible(pageNumber);
}

NODELETE static OptionSet<LayerTreeAsTextOptions> toLayerTreeAsTextOptions(unsigned short flags)
{
    OptionSet<LayerTreeAsTextOptions> layerTreeFlags;
    if (flags & Internals::LAYER_TREE_INCLUDES_VISIBLE_RECTS)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeVisibleRects);
    if (flags & Internals::LAYER_TREE_INCLUDES_TILE_CACHES)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeTileCaches);
    if (flags & Internals::LAYER_TREE_INCLUDES_REPAINT_RECTS)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeRepaintRects);
    if (flags & Internals::LAYER_TREE_INCLUDES_PAINTING_PHASES)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludePaintingPhases);
    if (flags & Internals::LAYER_TREE_INCLUDES_CONTENT_LAYERS)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeContentLayers);
    if (flags & Internals::LAYER_TREE_INCLUDES_ACCELERATES_DRAWING)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeAcceleratesDrawing);
    if (flags & Internals::LAYER_TREE_INCLUDES_CLIPPING)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeClipping);
    if (flags & Internals::LAYER_TREE_INCLUDES_BACKING_STORE_ATTACHED)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeBackingStoreAttached);
    if (flags & Internals::LAYER_TREE_INCLUDES_ROOT_LAYER_PROPERTIES)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeRootLayerProperties);
    if (flags & Internals::LAYER_TREE_INCLUDES_EVENT_REGION)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeEventRegion);
    if (flags & Internals::LAYER_TREE_INCLUDES_EXTENDED_COLOR)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeExtendedColor);
    if (flags & Internals::LAYER_TREE_INCLUDES_DEVICE_SCALE)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeDeviceScale);
    if (flags & Internals::LAYER_TREE_INCLUDES_ROOT_LAYERS)
        layerTreeFlags.add(LayerTreeAsTextOptions::IncludeRootLayers);

    return layerTreeFlags;
}

// FIXME: Remove the document argument. It is almost always the same as
// contextDocument(), with the exception of a few tests that pass a
// different document, and could just make the call through another Internals
// instance instead.
ExceptionOr<String> Internals::layerTreeAsText(Document& document, unsigned short flags) const
{
    if (!document.frame() || !document.frame()->contentRenderer())
        return Exception { ExceptionCode::InvalidAccessError };
    return protect(protect(document.frame()->contentRenderer())->compositor())->layerTreeAsText(toLayerTreeAsTextOptions(flags));
}

String Internals::viewTransitionOldCaptureState(Document& document, const AtomString& name) const
{
    RefPtr viewTransition = document.activeViewTransition();
    if (!viewTransition)
        return "none"_s;
    auto* capturedElement = viewTransition->namedElements().get(name);
    if (!capturedElement)
        return "none"_s;
    if (capturedElement->oldDisplayOnlyImage)
        return "remote"_s;
    if (capturedElement->oldImage && *capturedElement->oldImage)
        return "local"_s;
    return "none"_s;
}

unsigned Internals::viewTransitionCapturedElementCount(ViewTransition& viewTransition) const
{
    return viewTransition.namedElements().size();
}

ExceptionOr<uint64_t> Internals::layerIDForElement(Element& element, LayerType layerType)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer() || !element.renderer()->hasLayer())
        return Exception { ExceptionCode::NotFoundError };

    CheckedRef layerModelObject = downcast<RenderLayerModelObject>(*element.renderer());
    if (!layerModelObject->layer()->isComposited())
        return Exception { ExceptionCode::NotFoundError };

    auto* backing = layerModelObject->layer()->backing();
    RefPtr graphicsLayer = backing->graphicsLayer();
    switch (layerType) {
    case LayerType::Primary:
        return graphicsLayer->primaryLayerID() ? graphicsLayer->primaryLayerID()->object().toUInt64() : 0;
    case LayerType::Backdrop:
        return graphicsLayer->backdropLayerID() ? graphicsLayer->backdropLayerID()->object().toUInt64() : 0;
    case LayerType::CanvasContents: {
        auto layerID = graphicsLayer->contentsLayerIDForCanvas();
        return layerID ? layerID->object().toUInt64() : 0;
    }
    default:
        ASSERT_NOT_REACHED();
        return 0;
    }
}

static ExceptionOr<uint64_t> getLayerID(GraphicsLayer* layer)
{
    if (!layer)
        return Exception { ExceptionCode::NotFoundError };

    auto primaryLayerID = layer->primaryLayerID();
    if (!primaryLayerID)
        return Exception { ExceptionCode::NotFoundError };

    return primaryLayerID ? primaryLayerID->object().toUInt64() : 0;
}

ExceptionOr<uint64_t> Internals::horizontalScrollbarLayerID(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    return getLayerID(protect(protect(areaOrException.returnValue())->layerForHorizontalScrollbar()));
}

ExceptionOr<uint64_t> Internals::verticalScrollbarLayerID(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    return getLayerID(protect(protect(areaOrException.returnValue())->layerForVerticalScrollbar()));
}

ExceptionOr<Ref<DOMRect>> Internals::horizontalScrollbarFrameRect(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    if (RefPtr scrollbar = protect(areaOrException.returnValue())->horizontalScrollbar())
        return DOMRect::create(scrollbar->frameRect());

    return DOMRect::create();
}

ExceptionOr<Ref<DOMRect>> Internals::verticalScrollbarFrameRect(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    if (RefPtr scrollbar = protect(areaOrException.returnValue())->verticalScrollbar())
        return DOMRect::create(scrollbar->frameRect());

    return DOMRect::create();
}

ExceptionOr<Ref<DOMRect>> Internals::scrollCornerRect(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    return DOMRect::create(protect(areaOrException.returnValue())->scrollCornerRect());
}

ExceptionOr<Internals::ScrollingNodeID> Internals::scrollingNodeIDForNode(Node* node)
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    auto scrollingNodeID = protect(areaOrException.returnValue())->scrollingNodeID();
    if (!scrollingNodeID)
        return { { 0, 0 } };
    return { { scrollingNodeID->object().toUInt64(), scrollingNodeID->processIdentifier().toUInt64() } };
}

ExceptionOr<unsigned> Internals::scrollableAreaWidth(Node& node)
{
    auto areaOrException = scrollableAreaForNode(&node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();
    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    return scrollableArea->contentsSize().width();
}

NODELETE static OptionSet<PlatformLayerTreeAsTextFlags> toPlatformLayerTreeFlags(unsigned short flags)
{
    OptionSet<PlatformLayerTreeAsTextFlags> platformLayerTreeFlags = { };
    if (flags & Internals::PLATFORM_LAYER_TREE_DEBUG)
        platformLayerTreeFlags.add(PlatformLayerTreeAsTextFlags::Debug);
    if (flags & Internals::PLATFORM_LAYER_TREE_IGNORES_CHILDREN)
        platformLayerTreeFlags.add(PlatformLayerTreeAsTextFlags::IgnoreChildren);
    if (flags & Internals::PLATFORM_LAYER_TREE_INCLUDE_MODELS)
        platformLayerTreeFlags.add(PlatformLayerTreeAsTextFlags::IncludeModels);
    return platformLayerTreeFlags;
}

ExceptionOr<String> Internals::platformLayerTreeAsText(Element& element, unsigned short flags) const
{
    Ref document = element.document();
    if (!document->frame() || !document->frame()->contentRenderer())
        return Exception { ExceptionCode::InvalidAccessError };

    auto text = protect(protect(document->frame()->contentRenderer())->compositor())->platformLayerTreeAsText(element, toPlatformLayerTreeFlags(flags));
    if (!text)
        return Exception { ExceptionCode::NotFoundError };

    return String { text.value() };
}

ExceptionOr<String> Internals::repaintRectsAsText() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->frame())->trackedRepaintRectsAsText();
}

ExceptionOr<ScrollableArea*> Internals::scrollableAreaForNode(Node* node) const
{
    if (!node)
        node = contextDocument();

    if (!node)
        return Exception { ExceptionCode::InvalidAccessError };

    Ref nodeRef { *node };
    Ref document = nodeRef->document();
    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    CheckedPtr<ScrollableArea> scrollableArea;
    if (is<Document>(nodeRef)) {
        RefPtr frameView = downcast<Document>(nodeRef.get()).view();
        if (!frameView)
            return Exception { ExceptionCode::InvalidAccessError };

        scrollableArea = frameView;
    } else if (node == document->scrollingElement()) {
        RefPtr frameView = protect(nodeRef->document())->view();
        if (!frameView)
            return Exception { ExceptionCode::InvalidAccessError };

        scrollableArea = frameView;
    } else if (RefPtr element = dynamicDowncast<Element>(nodeRef)) {
        if (!element->renderBox())
            return Exception { ExceptionCode::InvalidAccessError };

        CheckedRef renderBox = *element->renderBox();
        if (CheckedPtr renderListBox = dynamicDowncast<RenderListBox>(renderBox.get()))
            scrollableArea = renderListBox.get();
        else {
            ASSERT(renderBox->layer());
            scrollableArea = renderBox->layer()->scrollableArea();
        }
    } else
        return Exception { ExceptionCode::InvalidNodeTypeError };

    if (!scrollableArea)
        return Exception { ExceptionCode::InvalidNodeTypeError };

    return scrollableArea.get();
}

ExceptionOr<String> Internals::scrollbarOverlayStyle(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    switch (scrollableArea->scrollbarOverlayStyle()) {
    case ScrollbarOverlayStyle::Default:
        return "default"_str;
    case ScrollbarOverlayStyle::Dark:
        return "dark"_str;
    case ScrollbarOverlayStyle::Light:
        return "light"_str;
    }

    ASSERT_NOT_REACHED();
    return "unknown"_str;
}

ExceptionOr<bool> Internals::scrollbarUsingDarkAppearance(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    return scrollableArea->useDarkAppearance();
}

ExceptionOr<String> Internals::horizontalScrollbarState(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    return scrollableArea->horizontalScrollbarStateForTesting();
}

ExceptionOr<String> Internals::verticalScrollbarState(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    return scrollableArea->verticalScrollbarStateForTesting();
}

static String scrollbarsControllerTypeString(ScrollbarsController& controller)
{
#if PLATFORM(MAC)
    if (is<ScrollbarsControllerMac>(controller))
        return "ScrollbarsControllerMac"_s;
#endif
    if (is<ScrollbarsControllerMock>(controller))
        return "ScrollbarsControllerMock"_s;
    return "RemoteScrollbarsController"_s;
}

ExceptionOr<String> Internals::scrollbarsControllerTypeForNode(Node* node) const
{
    auto areaOrException = scrollableAreaForNode(node);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    return scrollbarsControllerTypeString(scrollableArea->scrollbarsController());
}

ExceptionOr<String> Internals::scrollingStateTreeAsText() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    RefPtr page = document->page();
    if (!page)
        return String();

    return page->scrollingStateTreeAsText();
}

ExceptionOr<String> Internals::scrollingTreeAsText() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    RefPtr page = document->page();
    if (!page)
        return String();

    RefPtr scrollingCoordinator = page->scrollingCoordinator();
    if (!scrollingCoordinator)
        return String();

    scrollingCoordinator->commitTreeStateIfNeeded();
    return scrollingCoordinator->scrollingTreeAsText();
}

ExceptionOr<bool> Internals::haveScrollingTree() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    RefPtr page = document->page();
    if (!page)
        return false;

    RefPtr scrollingCoordinator = page->scrollingCoordinator();
    if (!scrollingCoordinator)
        return false;

    return scrollingCoordinator->haveScrollingTree();
}

ExceptionOr<String> Internals::synchronousScrollingReasons() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr page = document->page();
    if (!page)
        return String();

    return page->synchronousScrollingReasonsAsText();
}

ExceptionOr<Ref<DOMRectList>> Internals::nonFastScrollableRects() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr page = document->page();
    if (!page)
        return DOMRectList::create();

    return page->nonFastScrollableRectsForTesting();
}

double Internals::minimumShrinkToFitWidthWhenPreferringHorizontalScrolling() const
{
    return ViewportConfiguration::minimumShrinkToFitWidthWhenPreferringHorizontalScrolling;
}

ExceptionOr<void> Internals::setElementUsesDisplayListDrawing(Element& element, bool usesDisplayListDrawing)
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!element.renderer()->hasLayer())
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedPtr layer = downcast<RenderLayerModelObject>(element.renderer())->layer();
    if (!layer->isComposited())
        return Exception { ExceptionCode::InvalidAccessError };

    layer->backing()->setUsesDisplayListDrawing(usesDisplayListDrawing);
    return { };
}

ExceptionOr<void> Internals::setElementTracksDisplayListReplay(Element& element, bool isTrackingReplay)
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!element.renderer()->hasLayer())
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedPtr layer = downcast<RenderLayerModelObject>(element.renderer())->layer();
    if (!layer->isComposited())
        return Exception { ExceptionCode::InvalidAccessError };

    layer->backing()->setIsTrackingDisplayListReplay(isTrackingReplay);
    return { };
}

NODELETE static OptionSet<DisplayList::AsTextFlag> toDisplayListFlags(unsigned short flags)
{
    OptionSet<DisplayList::AsTextFlag> displayListFlags;
    if (flags & Internals::DISPLAY_LIST_INCLUDE_PLATFORM_OPERATIONS)
        displayListFlags.add(DisplayList::AsTextFlag::IncludePlatformOperations);
    if (flags & Internals::DISPLAY_LIST_INCLUDE_RESOURCE_IDENTIFIERS)
        displayListFlags.add(DisplayList::AsTextFlag::IncludeResourceIdentifiers);
    return displayListFlags;
}

ExceptionOr<String> Internals::displayListForElement(Element& element, unsigned short flags)
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!element.renderer()->hasLayer())
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedPtr layer = downcast<RenderLayerModelObject>(element.renderer())->layer();
    if (!layer->isComposited())
        return Exception { ExceptionCode::InvalidAccessError };

    return layer->backing()->displayListAsText(toDisplayListFlags(flags));
}

ExceptionOr<String> Internals::replayDisplayListForElement(Element& element, unsigned short flags)
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!element.renderer())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!element.renderer()->hasLayer())
        return Exception { ExceptionCode::InvalidAccessError };

    CheckedPtr layer = downcast<RenderLayerModelObject>(element.renderer())->layer();
    if (!layer->isComposited())
        return Exception { ExceptionCode::InvalidAccessError };

    return layer->backing()->replayDisplayListAsText(toDisplayListFlags(flags));
}

void Internals::setForceUseGlyphDisplayListForTesting(bool enabled)
{
    Paint::TextPainter::setForceUseGlyphDisplayListForTesting(enabled);
}

void Internals::clearGlyphDisplayListCacheForTesting()
{
    Paint::TextPainter::clearGlyphDisplayListCacheForTesting();
}

ExceptionOr<String> Internals::cachedGlyphDisplayListsForTextNode(Node& node, unsigned short flags)
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr textNode = dynamicDowncast<Text>(node);
    if (!textNode)
        return Exception { ExceptionCode::InvalidAccessError };

    protect(textNode->document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    if (!node.renderer())
        return Exception { ExceptionCode::InvalidAccessError };

    return Paint::TextPainter::cachedGlyphDisplayListsForTextNodeAsText(*textNode, toDisplayListFlags(flags));
}

ExceptionOr<void> Internals::garbageCollectDocumentResources() const
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    protect(document->cachedResourceLoader())->garbageCollectDocumentResources();
    return { };
}

bool Internals::isUnderMemoryWarning()
{
    return MemoryPressureHandler::singleton().isUnderMemoryWarning();
}

bool Internals::isUnderMemoryPressure()
{
    return MemoryPressureHandler::singleton().isUnderMemoryPressure();
}

void Internals::beginSimulatedMemoryWarning()
{
    MemoryPressureHandler::singleton().beginSimulatedMemoryWarning();
}

void Internals::endSimulatedMemoryWarning()
{
    MemoryPressureHandler::singleton().endSimulatedMemoryWarning();
}

void Internals::beginSimulatedMemoryPressure()
{
    MemoryPressureHandler::singleton().beginSimulatedMemoryPressure();
}

void Internals::endSimulatedMemoryPressure()
{
    MemoryPressureHandler::singleton().endSimulatedMemoryPressure();
}

ExceptionOr<void> Internals::insertAuthorCSS(const String& css) const
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedSheet = StyleSheetContents::create(*document);
    parsedSheet.get().setIsUserStyleSheet(false);
    parsedSheet.get().parseString(css);
    protect(document->extensionStyleSheets())->addAuthorStyleSheetForTesting(WTF::move(parsedSheet));
    return { };
}

ExceptionOr<void> Internals::insertUserCSS(const String& css) const
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    auto parsedSheet = StyleSheetContents::create(*document);
    parsedSheet.get().setIsUserStyleSheet(true);
    parsedSheet.get().parseString(css);
    protect(document->extensionStyleSheets())->addUserStyleSheet(WTF::move(parsedSheet));
    return { };
}

String Internals::counterValue(Element& element)
{
    return counterValueForElement(&element);
}

int Internals::pageNumber(Element& element, float pageWidth, float pageHeight)
{
    return PrintContext::pageNumberForElement(&element, { pageWidth, pageHeight });
}

Vector<String> Internals::shortcutIconURLs() const
{
    if (!frame())
        return { };
    
    RefPtr documentLoader = frame()->loader().documentLoader();
    if (!documentLoader)
        return { };

    Vector<String> result;
    for (auto& linkIcon : documentLoader->linkIcons())
        result.append(linkIcon.url.string());
    
    return result;
}

int Internals::numberOfPages(float pageWidth, float pageHeight)
{
    if (!frame())
        return -1;

    return PrintContext::numberOfPages(protect(*frame()), FloatSize(pageWidth, pageHeight));
}

ExceptionOr<String> Internals::pageProperty(const String& propertyName, int pageNumber) const
{
    if (!frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return PrintContext::pageProperty(protect(frame()), propertyName, pageNumber);
}

ExceptionOr<String> Internals::pageSizeAndMarginsInPixels(int pageNumber, int width, int height, int marginTop, int marginRight, int marginBottom, int marginLeft) const
{
    if (!frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return PrintContext::pageSizeAndMarginsInPixels(protect(frame()), pageNumber, width, height, marginTop, marginRight, marginBottom, marginLeft);
}

ExceptionOr<float> Internals::pageScaleFactor() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->pageScaleFactor();
}

ExceptionOr<void> Internals::setPageZoomFactor(float zoomFactor)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->frame())->setPageZoomFactor(zoomFactor);
    return { };
}

ExceptionOr<void> Internals::setTextZoomFactor(float zoomFactor)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->frame())->setTextZoomFactor(zoomFactor);
    return { };
}

ExceptionOr<void> Internals::setUseFixedLayout(bool useFixedLayout)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setUseFixedLayout(useFixedLayout);
    return { };
}

ExceptionOr<void> Internals::setFixedLayoutSize(int width, int height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setFixedLayoutSize(IntSize(width, height));
    return { };
}

ExceptionOr<void> Internals::setVisualUpdatesAllowed(bool allowed)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->frame())->loader().setDocumentVisualUpdatesAllowed(allowed);
    return { };
}

ExceptionOr<void> Internals::setViewExposedRect(float x, float y, float width, float height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setViewExposedRect(inViewSpace(FloatRect(x, y, width, height)));
    return { };
}

void Internals::setPrinting(int width, int height)
{
    printContextForTesting() = PrintContext::create(protect(frame()));
    protect(printContextForTesting())->begin(width, height);
}

void Internals::setHeaderHeight(float height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;

    protect(document->page())->setHeaderHeight(height);
}

void Internals::setFooterHeight(float height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;

    protect(document->page())->setFooterHeight(height);
}

float Internals::obscuredContentInsetTop()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return 0;

    return protect(document->page())->obscuredContentInsets().top();
}

ExceptionOr<void> Internals::setSoftwareKeyboardHeight(float height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setSoftwareKeyboardHeightForTesting(height > 0 ? std::optional { LayoutUnit { height } } : std::nullopt);
    return { };
}

void Internals::setFullscreenInsets(FullscreenInsets insets)
{
    RefPtr contextDocument = this->contextDocument();
    RefPtr page = protect(contextDocument->frame())->page();
    ASSERT(page);

    page->setFullscreenInsets(FloatBoxExtent(insets.top, insets.right, insets.bottom, insets.left));
}

ExceptionOr<void> Internals::setFullscreenAutoHideDuration(double duration)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidStateError };
    protect(document->page())->setFullscreenAutoHideDuration(Seconds(duration));
    return { };
}

void Internals::setScreenContentsFormatsForTesting(const Vector<Internals::ContentsFormat>& formats)
{
    OptionSet<WebCore::ContentsFormat> contentsFormats;

    for (auto format : formats) {
        switch (format) {
        case Internals::ContentsFormat::RGBA8:
            contentsFormats.add(WebCore::ContentsFormat::RGBA8);
            break;
#if ENABLE(PIXEL_FORMAT_RGB10)
        case Internals::ContentsFormat::RGBA10:
            contentsFormats.add(WebCore::ContentsFormat::RGBA10);
            break;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        case Internals::ContentsFormat::RGBA16F:
            contentsFormats.add(WebCore::ContentsFormat::RGBA16F);
            break;
#endif
        }
    }

#if HAVE(SUPPORT_HDR_DISPLAY)
    PlatformScreen::singleton()->updateSingletonContentsFormatsForTesting(contentsFormats);
#else
    UNUSED_PARAM(contentsFormats);
#endif
}

#if ENABLE(VIDEO)
bool Internals::isChangingPresentationMode(HTMLVideoElement& element) const
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    return element.isChangingPresentationMode();
#else
    UNUSED_PARAM(element);
    return false;
#endif
}
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
void Internals::setMockVideoPresentationModeEnabled(bool enabled)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    document->page()->chrome().client().setMockVideoPresentationModeEnabled(enabled);
}
#endif

void Internals::setCanvasNoiseInjectionSalt(HTMLCanvasElement& element, unsigned long long salt)
{
    element.setNoiseInjectionSalt(salt);
}

bool Internals::doesCanvasHavePendingCanvasNoiseInjection(HTMLCanvasElement& element) const
{
    return element.havePendingCanvasNoiseInjection();
}

void Internals::registerURLSchemeAsBypassingContentSecurityPolicy(const String& scheme)
{
    LegacySchemeRegistry::registerURLSchemeAsBypassingContentSecurityPolicy(scheme);
}

void Internals::removeURLSchemeRegisteredAsBypassingContentSecurityPolicy(const String& scheme)
{
    LegacySchemeRegistry::removeURLSchemeRegisteredAsBypassingContentSecurityPolicy(scheme);
}

void Internals::registerDefaultPortForProtocol(unsigned short port, const String& protocol)
{
    registerDefaultPortForProtocolForTesting(port, protocol.impl());
}

Ref<MallocStatistics> Internals::mallocStatistics() const
{
    return MallocStatistics::create();
}

Ref<TypeConversions> Internals::typeConversions() const
{
    return TypeConversions::create();
}

Ref<MemoryInfo> Internals::memoryInfo() const
{
    return MemoryInfo::create();
}

Vector<String> Internals::getReferencedFilePaths() const
{
    RefPtr localFrame = frame();
    if (!localFrame)
        return { };
    localFrame->loader().history().saveDocumentAndScrollState();
    RefPtr currentItem = localFrame->loader().history().currentItem();
    if (!currentItem)
        return { };
    return FormController::referencedFilePaths(currentItem->documentState());
}

ExceptionOr<void> Internals::startTrackingRepaints()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setTracksRepaints(true);
    return { };
}

ExceptionOr<void> Internals::stopTrackingRepaints()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->view())->setTracksRepaints(false);
    return { };
}

ExceptionOr<void> Internals::startTrackingLayerFlushes()
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->renderView())->compositor().startTrackingLayerFlushes();
    return { };
}

ExceptionOr<unsigned> Internals::layerFlushCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->renderView())->compositor().layerFlushCount();
}

ExceptionOr<void> Internals::startTrackingStyleRecalcs()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    document->startTrackingStyleRecalcs();
    return { };
}

ExceptionOr<unsigned> Internals::styleRecalcCount()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };

    return document->styleRecalcCount();
}

unsigned Internals::lastStyleUpdateSize() const
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;
    return document->lastStyleUpdateSizeForTesting();
}

unsigned Internals::styleInvalidationTraversalCount() const
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;
    return document->styleInvalidationTraversalCountForTesting();
}

void Internals::resetStyleInvalidationTraversalCount()
{
    if (Document* document = contextDocument())
        document->resetStyleInvalidationTraversalCountForTesting();
}

ExceptionOr<void> Internals::startTrackingLayoutUpdates()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document->view()->startTrackingLayoutUpdates();
    return { };
}

ExceptionOr<unsigned> Internals::layoutUpdateCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->view()->layoutUpdateCount();
}

void Internals::setInlineLayoutInfoCollectionEnabled(bool enabled)
{
    LayoutIntegration::LineLayout::setCollectsLayoutInfoForTesting(enabled);
}

ExceptionOr<Internals::InlineLayoutInfo> Internals::lastInlineLayoutInfo(Element& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(element.renderer());
    CheckedPtr inlineLayout = blockFlow ? blockFlow->inlineLayout() : nullptr;
    auto* layoutInfo = inlineLayout ? inlineLayout->layoutInfoForTesting() : nullptr;
    if (!layoutInfo)
        return Exception { ExceptionCode::InvalidAccessError };

    auto range = [&] {
        switch (layoutInfo->range) {
        case Layout::InlineLayoutResult::Range::Full:
            return "Full"_s;
        case Layout::InlineLayoutResult::Range::FullFromDamage:
            return "FullFromDamage"_s;
        case Layout::InlineLayoutResult::Range::PartialFromDamage:
            return "PartialFromDamage"_s;
        }
        ASSERT_NOT_REACHED();
        return ""_s;
    };
    return InlineLayoutInfo {
        layoutInfo->sequenceNumber,
        range(),
        layoutInfo->isFromMaximumIntrinsicWidthLine,
        static_cast<unsigned>(layoutInfo->laidOutLineCount),
        static_cast<unsigned>(layoutInfo->reusedLineCount)
    };
}

ExceptionOr<void> Internals::startTrackingRenderLayerPositionUpdates()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    document->view()->startTrackingRenderLayerPositionUpdates();
    return { };
}

ExceptionOr<unsigned> Internals::renderLayerPositionUpdateCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->view()->renderLayerPositionUpdateCount();
}

ExceptionOr<void> Internals::startTrackingCompositingUpdates()
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->renderView())->compositor().startTrackingCompositingUpdates();
    return { };
}

ExceptionOr<unsigned> Internals::compositingUpdateCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->renderView())
        return Exception { ExceptionCode::InvalidAccessError };

    return protect(document->renderView())->compositor().compositingUpdateCount();
}

ExceptionOr<void> Internals::startTrackingRenderingUpdates()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    document->page()->startTrackingRenderingUpdates();
    return { };
}

ExceptionOr<unsigned> Internals::renderingUpdateCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->renderingUpdateCount();
}

ExceptionOr<unsigned> Internals::sentFrameViewportInfoCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->sentFrameViewportInfoCountForTesting();
}

ExceptionOr<unsigned> Internals::sentFrameGeometryCount()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->sentFrameGeometryCountForTesting();
}

ExceptionOr<std::optional<double>> Internals::timeToNextRenderingUpdate()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    if (auto timeToNextUpdate = protect(document->page())->timeToNextRenderingUpdateForTesting())
        return timeToNextUpdate->milliseconds();

    return { std::nullopt };
}

ExceptionOr<void> Internals::setCompositingPolicyOverride(std::optional<CompositingPolicy> policyOverride)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!policyOverride) {
        document->page()->setCompositingPolicyOverride(std::nullopt);
        return { };
    }

    switch (policyOverride.value()) {
    case Internals::CompositingPolicy::Normal:
        document->page()->setCompositingPolicyOverride(WebCore::CompositingPolicy::Normal);
        break;
    case Internals::CompositingPolicy::Conservative:
        document->page()->setCompositingPolicyOverride(WebCore::CompositingPolicy::Conservative);
        break;
    }
    
    return { };
}

ExceptionOr<std::optional<Internals::CompositingPolicy>> Internals::compositingPolicyOverride() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    auto policyOverride = document->page()->compositingPolicyOverride();
    if (!policyOverride)
        return { std::nullopt };

    switch (policyOverride.value()) {
    case WebCore::CompositingPolicy::Normal:
        return { Internals::CompositingPolicy::Normal };
    case WebCore::CompositingPolicy::Conservative:
        return { Internals::CompositingPolicy::Conservative };
    }

    return { Internals::CompositingPolicy::Normal };
}

void Internals::updateLayoutAndStyleForAllFrames() const
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;
    protect(document->view())->updateLayoutAndStyleIfNeededRecursive();
}

ExceptionOr<void> Internals::updateLayoutIgnorePendingStylesheetsAndRunPostLayoutTasks(Node* node)
{
    RefPtr<Document> document;
    if (!node)
        document = contextDocument();
    else if (auto* documentNode = dynamicDowncast<Document>(*node))
        document = documentNode;
    else if (auto* iframe = dynamicDowncast<HTMLIFrameElement>(*node))
        document = iframe->contentDocument();
    else
        return Exception { ExceptionCode::TypeError };

    document->updateLayout({ LayoutOptions::IgnorePendingStylesheets, LayoutOptions::RunPostLayoutTasksSynchronously });
    document->flushDeferredAXObjectCacheUpdate();

    return { };
}

#if !PLATFORM(IOS_FAMILY)
static ASCIILiteral cursorTypeToString(Cursor::Type cursorType)
{
    switch (cursorType) {
    case Cursor::Type::Pointer: return "Pointer"_s;
    case Cursor::Type::Cross: return "Cross"_s;
    case Cursor::Type::Hand: return "Hand"_s;
    case Cursor::Type::IBeam: return "IBeam"_s;
    case Cursor::Type::Wait: return "Wait"_s;
    case Cursor::Type::Help: return "Help"_s;
    case Cursor::Type::EastResize: return "EastResize"_s;
    case Cursor::Type::NorthResize: return "NorthResize"_s;
    case Cursor::Type::NorthEastResize: return "NorthEastResize"_s;
    case Cursor::Type::NorthWestResize: return "NorthWestResize"_s;
    case Cursor::Type::SouthResize: return "SouthResize"_s;
    case Cursor::Type::SouthEastResize: return "SouthEastResize"_s;
    case Cursor::Type::SouthWestResize: return "SouthWestResize"_s;
    case Cursor::Type::WestResize: return "WestResize"_s;
    case Cursor::Type::NorthSouthResize: return "NorthSouthResize"_s;
    case Cursor::Type::EastWestResize: return "EastWestResize"_s;
    case Cursor::Type::NorthEastSouthWestResize: return "NorthEastSouthWestResize"_s;
    case Cursor::Type::NorthWestSouthEastResize: return "NorthWestSouthEastResize"_s;
    case Cursor::Type::ColumnResize: return "ColumnResize"_s;
    case Cursor::Type::RowResize: return "RowResize"_s;
    case Cursor::Type::MiddlePanning: return "MiddlePanning"_s;
    case Cursor::Type::EastPanning: return "EastPanning"_s;
    case Cursor::Type::NorthPanning: return "NorthPanning"_s;
    case Cursor::Type::NorthEastPanning: return "NorthEastPanning"_s;
    case Cursor::Type::NorthWestPanning: return "NorthWestPanning"_s;
    case Cursor::Type::SouthPanning: return "SouthPanning"_s;
    case Cursor::Type::SouthEastPanning: return "SouthEastPanning"_s;
    case Cursor::Type::SouthWestPanning: return "SouthWestPanning"_s;
    case Cursor::Type::WestPanning: return "WestPanning"_s;
    case Cursor::Type::Move: return "Move"_s;
    case Cursor::Type::VerticalText: return "VerticalText"_s;
    case Cursor::Type::Cell: return "Cell"_s;
    case Cursor::Type::ContextMenu: return "ContextMenu"_s;
    case Cursor::Type::Alias: return "Alias"_s;
    case Cursor::Type::Progress: return "Progress"_s;
    case Cursor::Type::NoDrop: return "NoDrop"_s;
    case Cursor::Type::Copy: return "Copy"_s;
    case Cursor::Type::None: return "None"_s;
    case Cursor::Type::NotAllowed: return "NotAllowed"_s;
    case Cursor::Type::ZoomIn: return "ZoomIn"_s;
    case Cursor::Type::ZoomOut: return "ZoomOut"_s;
    case Cursor::Type::Grab: return "Grab"_s;
    case Cursor::Type::Grabbing: return "Grabbing"_s;
    case Cursor::Type::Custom: return "Custom"_s;
    case Cursor::Type::Invalid: break;
    }

    ASSERT_NOT_REACHED();
    return "UNKNOWN"_s;
}
#endif

ExceptionOr<String> Internals::getCurrentCursorInfo()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

#if !PLATFORM(IOS_FAMILY)
    Cursor cursor = protect(document->frame()->eventHandler())->currentMouseCursor();

    StringBuilder result;
    result.append("type="_s, cursorTypeToString(cursor.type()), " hotSpot="_s, cursor.hotSpot().x(), ',', cursor.hotSpot().y());
    if (cursor.image()) {
        FloatSize size = cursor.image()->size();
        result.append(" image="_s, size.width(), 'x', size.height());
#if ENABLE(MOUSE_CURSOR_SCALE)
        if (cursor.size() != size)
            result.append(" size="_s, cursor.size().width(), 'x', cursor.size().height());
#endif
    }
    return String { result.toString() };
#else
    return "FAIL: Cursor details not available on this platform."_str;
#endif
}

Ref<ArrayBuffer> Internals::serializeObject(const RefPtr<SerializedScriptValue>& value) const
{
    return ArrayBuffer::create(value->wireBytes());
}

Ref<SerializedScriptValue> Internals::deserializeBuffer(ArrayBuffer& buffer) const
{
    return SerializedScriptValue::createFromWireBytes(buffer.toVector());
}

bool Internals::isFromCurrentWorld(JSC::JSValue value) const
{
    if (!value.isObject())
        return true;

    auto* realm = value.getObject()->realmMayBeNull();
    if (!realm)
        return false;

    RefPtr contextDocument = this->contextDocument();
    auto& vm = contextDocument->vm();
    return &worldForDOMObject(*value.getObject()) == &currentWorld(*vm.topCallFrame->lexicalGlobalObject(vm));
}

JSC::JSValue Internals::evaluateInWorldIgnoringException(const String& name, const String& source)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return JSC::jsNull();

    CheckedRef scriptController = document->frame()->script();
    auto world = ScriptController::createWorld(name);
    return scriptController->executeScriptInWorldIgnoringException(world, source, JSC::SourceTaintedOrigin::Untainted);
}

void Internals::clearWorldWrappers(const String& name)
{
    RefPtr document = contextDocument();
    RefPtr frame = document ? document->frame() : nullptr;
    if (!frame)
        return;

    Vector<Ref<DOMWrapperWorld>> worldsToClear;
    for (auto& windowProxy : protect(frame->windowProxy())->jsWindowProxiesAsVector()) {
        Ref world = windowProxy->world();
        if (world->isNonNormal() && world->name() == name)
            worldsToClear.append(WTF::move(world));
    }

    for (auto& world : borrow(worldsToClear))
        world->clearWrappers();
}

#if !PLATFORM(MAC)
void Internals::setUsesOverlayScrollbars(bool enabled)
{
    WebCore::DeprecatedGlobalSettings::setUsesOverlayScrollbars(enabled);
}
#endif

void Internals::forceAXObjectCacheUpdate() const
{
    if (RefPtr document = contextDocument()) {
        if (CheckedPtr cache = document->axObjectCache())
            cache->performDeferredCacheUpdate(ForceLayout::Yes);
    }
}

void Internals::setAccessibilityAnnouncementTranslationTimeout(double seconds)
{
    AXObjectCache::setAnnouncementTranslationTimeoutForTesting(Seconds { seconds });
}

void Internals::setAccessibilityFormErrorSettleDelay(double seconds)
{
#if PLATFORM(COCOA)
    AXFormActivityMonitor::setSettleDelayForTesting(Seconds { seconds });
#else
    UNUSED_PARAM(seconds);
#endif
}

bool Internals::isWatchingForAccessibilityFormErrors() const
{
#if PLATFORM(COCOA)
    if (RefPtr document = contextDocument()) {
        if (CheckedPtr cache = document->axObjectCache())
            return cache->isWatchingForFormErrors();
    }
#endif
    return false;
}

unsigned Internals::liveRegionSnapshotBuildCount() const
{
    if (RefPtr document = contextDocument()) {
        if (CheckedPtr cache = document->axObjectCache())
            return cache->liveRegionSnapshotBuildCount();
    }
    return 0;
}

void Internals::resetLiveRegionSnapshotBuildCount() const
{
    if (RefPtr document = contextDocument()) {
        if (CheckedPtr cache = document->axObjectCache())
            cache->resetLiveRegionSnapshotBuildCount();
    }
}

void Internals::setShouldMockParentSearchResultsForTesting(bool enabled)
{
    WebCore::setShouldMockParentSearchResultsForTesting(enabled);
}

void Internals::setShouldMockChildFrameSearchResultsForTesting(bool enabled)
{
    WebCore::setShouldMockChildFrameSearchResultsForTesting(enabled);
}

void Internals::forceReload(bool endToEnd)
{
    OptionSet<ReloadOption> reloadOptions;
    if (endToEnd)
        reloadOptions.add(ReloadOption::FromOrigin);

    if (RefPtr localFrame = frame())
        localFrame->loader().reload(reloadOptions);
}

void Internals::reloadExpiredOnly()
{
    if (RefPtr localFrame = frame())
        localFrame->loader().reload(ReloadOption::ExpiredOnly);
}

void Internals::enableFixedWidthAutoSizeMode(bool enabled, int width, int height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;
    protect(document->view())->enableFixedWidthAutoSizeMode(enabled, { width, height });
}

void Internals::enableSizeToContentAutoSizeMode(bool enabled, int width, int height)
{
    RefPtr document = contextDocument();
    if (!document || !document->view())
        return;
    protect(document->view())->enableSizeToContentAutoSizeMode(enabled, { width, height });
}

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)

void Internals::initializeMockCDM()
{
    LegacyCDM::registerCDMFactory([] (LegacyCDM& cdm) { return makeUniqueWithoutRefCountedCheck<LegacyMockCDM>(cdm); },
        LegacyMockCDM::supportsKeySystem, LegacyMockCDM::supportsKeySystemAndMimeType);
}

#endif

#if ENABLE(ENCRYPTED_MEDIA)

Ref<MockCDMFactory> Internals::registerMockCDM()
{
    return MockCDMFactory::create();
}

#endif

String Internals::markerTextForListItem(Element& element)
{
    return WebCore::markerTextForListItem(&element);
}

String Internals::toolTipFromElement(Element& element) const
{
    HitTestResult result;
    result.setInnerNode(&element);
    TextDirection direction;
    auto title = result.title(direction);
    return !title.isEmpty() ? title : result.innerTextIfTruncated(direction);
}

String Internals::getImageSourceURL(Element& element)
{
    return element.imageSourceURL();
}

#if ENABLE(VIDEO)

unsigned Internals::mediaElementCount()
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;

    unsigned number = 0;
    for (auto& mediaElement : HTMLMediaElement::allMediaElements()) {
        if (&mediaElement->document() == document)
            ++number;
    }

    return number;
}

Vector<String> Internals::mediaResponseSources(HTMLMediaElement& media)
{
    RefPtr resourceLoader = media.lastMediaResourceLoaderForTesting();
    if (!resourceLoader)
        return { };
    Vector<String> result;
    auto responses = resourceLoader->responsesForTesting();
    for (auto& response : borrow(responses))
        result.append(responseSourceToString(response));
    return result;
}

Vector<String> Internals::mediaResponseContentRanges(HTMLMediaElement& media)
{
    RefPtr resourceLoader = media.lastMediaResourceLoaderForTesting();
    if (!resourceLoader)
        return { };
    Vector<String> result;
    auto responses = resourceLoader->responsesForTesting();
    for (auto& response : borrow(responses))
        result.append(response.httpHeaderField(HTTPHeaderName::ContentRange));
    return result;
}

void Internals::simulateAudioInterruption(HTMLMediaElement& element)
{
#if USE(GSTREAMER)
    protect(element.player())->simulateAudioInterruption();
#else
    UNUSED_PARAM(element);
#endif
}

ExceptionOr<bool> Internals::mediaElementHasCharacteristic(HTMLMediaElement& element, const String& characteristic)
{
    if (equalLettersIgnoringASCIICase(characteristic, "audible"_s))
        return element.hasAudio();
    if (equalLettersIgnoringASCIICase(characteristic, "visual"_s))
        return element.hasVideo();
    if (equalLettersIgnoringASCIICase(characteristic, "legible"_s))
        return element.hasClosedCaptions();

    return Exception { ExceptionCode::SyntaxError };
}

void Internals::enterViewerMode(HTMLVideoElement& element)
{
    element.enterFullscreen(HTMLMediaElementEnums::VideoFullscreenModeInWindow);
}

void Internals::setVideoInExternalPlayback(HTMLVideoElement& element, bool inExternalPlayback)
{
#if ENABLE(LINEAR_MEDIA_PLAYER)
    if (inExternalPlayback)
        element.didEnterExternalPlayback();
    else
        element.didExitExternalPlayback();
#else
    UNUSED_PARAM(element);
    UNUSED_PARAM(inExternalPlayback);
#endif
}

ExceptionOr<bool> Internals::mediaPlayerRenderingCanBeAccelerated(HTMLMediaElement& element)
{
    return element.mediaPlayerRenderingCanBeAccelerated();
}

bool Internals::elementShouldBufferData(HTMLMediaElement& element)
{
    return element.bufferingPolicy() < MediaPlayer::BufferingPolicy::LimitReadAhead;
}

static String bufferingPolicyToString(MediaPlayer::BufferingPolicy policy)
{
    switch (policy) {
    case MediaPlayer::BufferingPolicy::Default:
        return "Default"_s;
    case MediaPlayer::BufferingPolicy::LimitReadAhead:
        return "LimitReadAhead"_s;
    case MediaPlayer::BufferingPolicy::MakeResourcesPurgeable:
        return "MakeResourcesPurgeable"_s;
    case MediaPlayer::BufferingPolicy::PurgeResources:
        return "PurgeResources"_s;
    }

    ASSERT_NOT_REACHED();
    return "UNKNOWN"_s;
}

String Internals::elementBufferingPolicy(HTMLMediaElement& element)
{
    return bufferingPolicyToString(element.bufferingPolicy());
}

// The live-computed preferred policy, in contrast to the cached applied policy
// returned by elementBufferingPolicy(). Comparing the two, together with
// mediaSessionState(), disambiguates "session state stuck at Playing" from
// "applied policy stale (update never re-triggered)". rdar://181274857.
String Internals::elementPreferredBufferingPolicy(HTMLMediaElement& element)
{
    return bufferingPolicyToString(protect(element.mediaSession())->preferredBufferingPolicy());
}

void Internals::setMediaElementBufferingPolicy(HTMLMediaElement& element, const String& policy)
{
    if (policy == "Default"_s) {
        element.setBufferingPolicy(MediaPlayer::BufferingPolicy::Default);
        return;
    }
    if (policy == "LimitReadAhead"_s) {
        element.setBufferingPolicy(MediaPlayer::BufferingPolicy::LimitReadAhead);
        return;
    }
    if (policy == "MakeResourcesPurgeable"_s) {
        element.setBufferingPolicy(MediaPlayer::BufferingPolicy::MakeResourcesPurgeable);
        return;
    }
    if (policy == "PurgeResources"_s) {
        element.setBufferingPolicy(MediaPlayer::BufferingPolicy::PurgeResources);
        return;
    }
    ASSERT_NOT_REACHED();
}

ExceptionOr<void> Internals::setOverridePreferredDynamicRangeMode(HTMLMediaElement& element, const String& modeString)
{
    DynamicRangeMode mode;
    if (modeString == "None"_s)
        mode = DynamicRangeMode::None;
    else if (modeString == "Standard"_s)
        mode = DynamicRangeMode::Standard;
    else if (modeString == "HLG"_s)
        mode = DynamicRangeMode::HLG;
    else if (modeString == "HDR10"_s)
        mode = DynamicRangeMode::HDR10;
    else if (modeString == "DolbyVisionPQ"_s)
        mode = DynamicRangeMode::DolbyVisionPQ;
    else
        return Exception { ExceptionCode::SyntaxError };

    element.setOverridePreferredDynamicRangeMode(mode);
    return { };
}

void Internals::enableGStreamerHolePunching(HTMLVideoElement& element)
{
#if USE(GSTREAMER)
    element.enableGStreamerHolePunching();
#else
    UNUSED_PARAM(element);
#endif
}

double Internals::effectiveDynamicRangeLimitValue(const HTMLMediaElement& media)
{
    return media.computePlayerDynamicRangeLimit().value();
}

#if ENABLE(FULLSCREEN_API)
bool Internals::isChildOfElementFullscreen(const HTMLMediaElement& media) const
{
    return media.isChildOfElementFullscreen();
}
#endif

#endif

ExceptionOr<double> Internals::getContextEffectiveDynamicRangeLimitValue(const HTMLCanvasElement& canvas)
{
    auto value = canvas.getContextEffectiveDynamicRangeLimitValue();
    if (value.has_value())
        return *value;
    return Exception { ExceptionCode::InvalidStateError };
}

ExceptionOr<bool> Internals::isCanvasContextHDR(const HTMLCanvasElement& canvas)
{
    RefPtr context = canvas.renderingContext();
    if (!context)
        return Exception { ExceptionCode::InvalidStateError };
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    return context->isHDR();
#else
    return false;
#endif
}

ExceptionOr<void> Internals::setPageShouldSuppressHDR(bool shouldSuppressHDR)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    protect(document->page())->setShouldSuppressHDR(shouldSuppressHDR);
    return { };
}

bool Internals::pageIsTakingSnapshotsForApplicationSuspension()
{
    RefPtr document = contextDocument();
    RefPtr page = document ? document->page() : nullptr;
    return page && page->isTakingSnapshotsForApplicationSuspension();
}

bool Internals::isSelectPopupVisible(HTMLSelectElement& element)
{
    protect(element.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);

#if !PLATFORM(IOS_FAMILY)
    return element.isOpen();
#else
    return false;
#endif
}

RefPtr<DOMPointReadOnly> Internals::lastSelectPopupLocation(const HTMLSelectElement& element)
{
#if !PLATFORM(IOS_FAMILY)
    auto location = element.lastPopupLocationForTesting();
    if (!location)
        return nullptr;

    return DOMPointReadOnly::create(location->x(), location->y(), 0, 0);
#else
    UNUSED_PARAM(element);
    return nullptr;
#endif
}

ExceptionOr<String> Internals::captionsStyleSheetOverride()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

#if ENABLE(VIDEO)
    return protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->captionsStyleSheetOverride();
#else
    return String { emptyString() };
#endif
}

ExceptionOr<void> Internals::setCaptionsStyleSheetOverride(const String& override)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

#if ENABLE(VIDEO)
    protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->setCaptionsStyleSheetOverride(override);
#else
    UNUSED_PARAM(override);
#endif
    return { };
}

ExceptionOr<void> Internals::setPrimaryAudioTrackLanguageOverride(const String& language)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

#if ENABLE(VIDEO)
    protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->setPrimaryAudioTrackLanguageOverride(language);
#else
    UNUSED_PARAM(language);
#endif
    return { };
}

ExceptionOr<void> Internals::setPreferredAudioCharacteristicsForTesting(const Vector<String>& characteristics)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

#if ENABLE(VIDEO)
    protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->setPreferredAudioCharacteristicsForTesting(characteristics);
#else
    UNUSED_PARAM(characteristics);
#endif
    return { };
}

ExceptionOr<void> Internals::setCaptionDisplayMode(const String& mode)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

#if ENABLE(VIDEO)
    Ref captionPreferences = protect(protect(document->page())->group())->ensureCaptionPreferences();

    if (equalLettersIgnoringASCIICase(mode, "automatic"_s))
        captionPreferences->setCaptionDisplayMode(CaptionUserPreferences::CaptionDisplayMode::Automatic);
    else if (equalLettersIgnoringASCIICase(mode, "forcedonly"_s))
        captionPreferences->setCaptionDisplayMode(CaptionUserPreferences::CaptionDisplayMode::ForcedOnly);
    else if (equalLettersIgnoringASCIICase(mode, "alwayson"_s))
        captionPreferences->setCaptionDisplayMode(CaptionUserPreferences::CaptionDisplayMode::AlwaysOn);
    else if (equalLettersIgnoringASCIICase(mode, "manual"_s))
        captionPreferences->setCaptionDisplayMode(CaptionUserPreferences::CaptionDisplayMode::Manual);
    else
        return Exception { ExceptionCode::SyntaxError };
#else
    UNUSED_PARAM(mode);
#endif
    return { };
}

String Internals::captionDisplayMode() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return emptyString();

#if ENABLE(VIDEO)
    switch (protect(protect(protect(document->page())->group())->ensureCaptionPreferences())->captionDisplayMode()) {
    case CaptionUserPreferences::CaptionDisplayMode::Automatic:
        return "automatic"_s;
    case CaptionUserPreferences::CaptionDisplayMode::ForcedOnly:
        return "forcedonly"_s;
    case CaptionUserPreferences::CaptionDisplayMode::AlwaysOn:
        return "alwayson"_s;
    case CaptionUserPreferences::CaptionDisplayMode::Manual:
        return "manual"_s;
    }
#endif
    return emptyString();
}

#if ENABLE(VIDEO)
RefPtr<TextTrackCueGeneric> Internals::createGenericCue(double startTime, double endTime, const String& text)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return nullptr;
    return TextTrackCueGeneric::create(*document, MediaTime::createWithDouble(startTime), MediaTime::createWithDouble(endTime), text);
}

ExceptionOr<String> Internals::textTrackBCP47Language(TextTrack& track)
{
    return String { track.validBCP47Language() };
}

Ref<TimeRanges> Internals::createTimeRanges(Float32Array& startTimes, Float32Array& endTimes)
{
    ASSERT(startTimes.length() == endTimes.length());
    Ref<TimeRanges> ranges = TimeRanges::create();

    unsigned count = std::min(startTimes.length(), endTimes.length());
    for (unsigned i = 0; i < count; ++i)
        ranges->add(startTimes.item(i), endTimes.item(i));
    return ranges;
}

double Internals::closestTimeToTimeRanges(double time, TimeRanges& ranges)
{
    return ranges.nearest(time);
}

void Internals::showCaptionDisplaySettingsPreviewForMediaElement(HTMLMediaElement& element)
{
    element.showCaptionDisplaySettingsPreview();
}

void Internals::hideCaptionDisplaySettingsPreviewForMediaElement(HTMLMediaElement& element)
{
    element.hideCaptionDisplaySettingsPreview();
}

void Internals::setMockCaptionDisplaySettingsClientCallback(RefPtr<MockCaptionDisplaySettingsClientCallback>&& callback)
{
    if (m_mockCaptionDisplaySettingsClientCallback == callback)
        return;

    m_mockCaptionDisplaySettingsClientCallback = WTF::move(callback);

    RefPtr frame = this->frame();
    if (!frame)
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    page->clearCaptionDisplaySettingsClientForTesting();
    if (m_mockCaptionDisplaySettingsClientCallback)
        page->setCaptionDisplaySettingsClientForTesting(*m_mockCaptionDisplaySettingsClientCallback);
}

MockCaptionDisplaySettingsClientCallback* Internals::mockCaptionDisplaySettingsClientCallback() const
{
    return m_mockCaptionDisplaySettingsClientCallback.get();
}

RefPtr<MediaControlsHost> Internals::controlsHostForMediaElement(HTMLMediaElement& mediaElement)
{
    return mediaElement.mediaControlsHost();
}

void Internals::setProjectionViewportSizeForVideoElement(HTMLVideoElement& videoElement, double width, double height)
{
    videoElement.setProjectionViewportSize({ static_cast<float>(width), static_cast<float>(height) });
}
#endif

ExceptionOr<Ref<DOMRect>> Internals::selectionBounds()
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    return DOMRect::create(protect(document->frame()->selection())->selectionBounds());
}

ExceptionOr<RefPtr<StaticRange>> Internals::selectedRange()
{
    RefPtr document = contextDocument();
    if (!document)
        return Exception { ExceptionCode::InvalidAccessError };
    auto range = contextDocument()->selection().selection().range();
    if (!range)
        return nullptr;
    return RefPtr { StaticRange::create(*range) };
}

void Internals::setSelectionWithoutValidation(Ref<Node> baseNode, unsigned baseOffset, RefPtr<Node> extentNode, unsigned extentOffset)
{
    protect(protect(contextDocument())->frame()->selection())->moveTo(
        VisiblePosition { makeDeprecatedLegacyPosition(baseNode.ptr(), baseOffset) },
        VisiblePosition { makeDeprecatedLegacyPosition(extentNode.get(), extentOffset) });
}

void Internals::setSelectionFromNone()
{
    if (RefPtr localFrame = frame())
        protect(localFrame->selection())->setSelectionFromNone();
}

#if ENABLE(MEDIA_SOURCE)

void Internals::initializeMockMediaSource()
{
    RefPtr document = contextDocument();
    if (!document || (!document->settings().mediaSourceEnabled() && !document->settings().managedMediaSourceEnabled()))
        return;

    platformStrategies()->mediaStrategy()->enableMockMediaSource();
}

void Internals::setMaximumSourceBufferSize(SourceBuffer& buffer, uint64_t maximumSize, DOMPromiseDeferred<void>&& promise)
{
    buffer.setMaximumSourceBufferSize(maximumSize)->whenSettled(RunLoop::currentSingleton(), [promise = WTF::move(promise)]() mutable {
        promise.resolve();
    });
}

void Internals::bufferedSamplesForTrackId(SourceBuffer& buffer, const AtomString& trackId, BufferedSamplesPromise&& promise)
{
    buffer.bufferedSamplesForTrackId(parseInteger<uint64_t>(trackId).value_or(0))->whenSettled(RunLoop::currentSingleton(), [promise = WTF::move(promise)](auto&& samples) mutable {
        if (!samples) {
            promise.reject(Exception { ExceptionCode::OperationError, makeString("Error "_s, samples.error()) });
            return;
        }
        promise.resolve(WTF::move(*samples));
    });
}

void Internals::enqueuedSamplesForTrackID(SourceBuffer& buffer, const AtomString& trackID, BufferedSamplesPromise&& promise)
{
    buffer.enqueuedSamplesForTrackID(parseInteger<uint64_t>(trackID).value_or(0))->whenSettled(RunLoop::currentSingleton(), [promise = WTF::move(promise)](auto&& samples) mutable {
        if (!samples) {
            promise.reject(Exception { ExceptionCode::OperationError, makeString("Error "_s, samples.error()) });
            return;
        }
        promise.resolve(WTF::move(*samples));
    });
}

double Internals::minimumUpcomingPresentationTimeForTrackID(SourceBuffer& buffer, const AtomString& trackID)
{
    return buffer.minimumUpcomingPresentationTimeForTrackID(parseInteger<TrackID>(trackID).value_or(0)).toDouble();
}

void Internals::setShouldGenerateTimestamps(SourceBuffer& buffer, bool flag)
{
    buffer.setShouldGenerateTimestamps(flag);
}

void Internals::setMaximumQueueDepthForTrackID(SourceBuffer& buffer, const AtomString& trackID, size_t maxQueueDepth)
{
    buffer.setMaximumQueueDepthForTrackID(parseInteger<TrackID>(trackID).value_or(0), maxQueueDepth);
}

size_t Internals::evictableSize(SourceBuffer& buffer)
{
    return buffer.evictableSize();
}

#endif

void Internals::enableMockMediaCapabilities()
{
    PlatformMediaEngineConfigurationFactory::enableMock();
}

#if ENABLE(VIDEO)

ExceptionOr<void> Internals::beginMediaSessionInterruption(const String& interruptionString)
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    PlatformMediaSession::InterruptionType interruption = PlatformMediaSession::InterruptionType::SystemInterruption;

    if (equalLettersIgnoringASCIICase(interruptionString, "system"_s))
        interruption = PlatformMediaSession::InterruptionType::SystemInterruption;
    else if (equalLettersIgnoringASCIICase(interruptionString, "systemsleep"_s))
        interruption = PlatformMediaSession::InterruptionType::SystemSleep;
    else if (equalLettersIgnoringASCIICase(interruptionString, "enteringbackground"_s))
        interruption = PlatformMediaSession::InterruptionType::EnteringBackground;
    else if (equalLettersIgnoringASCIICase(interruptionString, "suspendedunderlock"_s))
        interruption = PlatformMediaSession::InterruptionType::SuspendedUnderLock;
    else
        return Exception { ExceptionCode::InvalidAccessError };

    manager->beginInterruption(interruption);
    return { };
}

void Internals::endMediaSessionInterruption(const String& flagsString)
{
    PlatformMediaSession::EndInterruptionFlags flags = PlatformMediaSession::EndInterruptionFlags::NoFlags;

    if (equalLettersIgnoringASCIICase(flagsString, "mayresumeplaying"_s))
        flags = PlatformMediaSession::EndInterruptionFlags::MayResumePlaying;

    if (RefPtr manager = sessionManager())
        manager->endInterruption(flags);
}

void Internals::applicationWillBecomeInactive()
{
    if (RefPtr manager = sessionManager())
        manager->applicationWillBecomeInactive();
}

void Internals::applicationDidBecomeActive()
{
    if (RefPtr manager = sessionManager())
        manager->applicationDidBecomeActive();
}

void Internals::applicationWillEnterForeground(bool suspendedUnderLock) const
{
    if (RefPtr manager = sessionManager())
        manager->applicationWillEnterForeground(suspendedUnderLock);
}

void Internals::applicationDidEnterBackground(bool suspendedUnderLock) const
{
    if (RefPtr manager = sessionManager())
        manager->applicationDidEnterBackground(suspendedUnderLock);
}

static PlatformMediaSession::MediaType mediaTypeFromString(const String& mediaTypeString)
{
    if (equalLettersIgnoringASCIICase(mediaTypeString, "video"_s))
        return PlatformMediaSession::MediaType::Video;
    if (equalLettersIgnoringASCIICase(mediaTypeString, "audio"_s))
        return PlatformMediaSession::MediaType::Audio;
    if (equalLettersIgnoringASCIICase(mediaTypeString, "videoaudio"_s))
        return PlatformMediaSession::MediaType::VideoAudio;
    if (equalLettersIgnoringASCIICase(mediaTypeString, "webaudio"_s))
        return PlatformMediaSession::MediaType::WebAudio;

    return PlatformMediaSession::MediaType::None;
}

ExceptionOr<void> Internals::setMediaSessionRestrictions(const String& mediaTypeString, StringView restrictionsString)
{
    auto mediaType = mediaTypeFromString(mediaTypeString);
    if (mediaType == PlatformMediaSession::MediaType::None)
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    auto restrictions = manager->restrictions(mediaType);
    manager->removeRestriction(mediaType, restrictions);

    restrictions = MediaSessionRestriction::NoRestrictions;

    for (StringView restrictionString : restrictionsString.split(',')) {
        if (equalLettersIgnoringASCIICase(restrictionString, "concurrentplaybacknotpermitted"_s))
            restrictions |= MediaSessionRestriction::ConcurrentPlaybackNotPermitted;
        if (equalLettersIgnoringASCIICase(restrictionString, "backgroundprocessplaybackrestricted"_s))
            restrictions |= MediaSessionRestriction::BackgroundProcessPlaybackRestricted;
        if (equalLettersIgnoringASCIICase(restrictionString, "backgroundtabplaybackrestricted"_s))
            restrictions |= MediaSessionRestriction::BackgroundTabPlaybackRestricted;
        if (equalLettersIgnoringASCIICase(restrictionString, "interruptedplaybacknotpermitted"_s))
            restrictions |= MediaSessionRestriction::InterruptedPlaybackNotPermitted;
        if (equalLettersIgnoringASCIICase(restrictionString, "inactiveprocessplaybackrestricted"_s))
            restrictions |= MediaSessionRestriction::InactiveProcessPlaybackRestricted;
        if (equalLettersIgnoringASCIICase(restrictionString, "suspendedunderlockplaybackrestricted"_s))
            restrictions |= MediaSessionRestriction::SuspendedUnderLockPlaybackRestricted;
    }
    manager->addRestriction(mediaType, restrictions);
    return { };
}

ExceptionOr<String> Internals::mediaSessionRestrictions(const String& mediaTypeString) const
{
    PlatformMediaSession::MediaType mediaType = mediaTypeFromString(mediaTypeString);
    if (mediaType == PlatformMediaSession::MediaType::None)
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    auto restrictions = manager->restrictions(mediaType);
    if (restrictions == MediaSessionRestriction::NoRestrictions)
        return String();

    StringBuilder builder;
    if (restrictions & MediaSessionRestriction::ConcurrentPlaybackNotPermitted)
        builder.append("concurrentplaybacknotpermitted"_s);
    if (restrictions & MediaSessionRestriction::BackgroundProcessPlaybackRestricted) {
        if (!builder.isEmpty())
            builder.append(',');
        builder.append("backgroundprocessplaybackrestricted"_s);
    }
    if (restrictions & MediaSessionRestriction::BackgroundTabPlaybackRestricted) {
        if (!builder.isEmpty())
            builder.append(',');
        builder.append("backgroundtabplaybackrestricted"_s);
    }
    if (restrictions & MediaSessionRestriction::InterruptedPlaybackNotPermitted) {
        if (!builder.isEmpty())
            builder.append(',');
        builder.append("interruptedplaybacknotpermitted"_s);
    }
    return String { builder.toString() };
}

void Internals::setMediaElementRestrictions(HTMLMediaElement& element, StringView restrictionsString)
{
    Ref mediaSession = element.mediaSession();
    MediaElementSession::BehaviorRestrictions restrictions = mediaSession->behaviorRestrictions();
    mediaSession->removeBehaviorRestriction(restrictions);

    restrictions = MediaElementSession::NoRestrictions;

    for (StringView restrictionString : restrictionsString.split(',')) {
        if (equalLettersIgnoringASCIICase(restrictionString, "norestrictions"_s))
            restrictions |= MediaElementSession::NoRestrictions;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforload"_s))
            restrictions |= MediaElementSession::RequireUserGestureForLoad;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforvideoratechange"_s))
            restrictions |= MediaElementSession::RequireUserGestureForVideoRateChange;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforfullscreen"_s))
            restrictions |= MediaElementSession::RequireUserGestureForFullscreen;
        if (equalLettersIgnoringASCIICase(restrictionString, "requirepageconsenttoloadmedia"_s))
            restrictions |= MediaElementSession::RequirePageConsentToLoadMedia;
        if (equalLettersIgnoringASCIICase(restrictionString, "requirepageconsenttoresumemedia"_s))
            restrictions |= MediaElementSession::RequirePageConsentToResumeMedia;
#if ENABLE(WIRELESS_PLAYBACK_TARGET)
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergesturetoshowplaybacktargetpicker"_s))
            restrictions |= MediaElementSession::RequireUserGestureToShowPlaybackTargetPicker;
        if (equalLettersIgnoringASCIICase(restrictionString, "wirelessvideoplaybackdisabled"_s))
            restrictions |= MediaElementSession::WirelessVideoPlaybackDisabled;
#endif
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforaudioratechange"_s))
            restrictions |= MediaElementSession::RequireUserGestureForAudioRateChange;
        if (equalLettersIgnoringASCIICase(restrictionString, "autopreloadingnotpermitted"_s))
            restrictions |= MediaElementSession::AutoPreloadingNotPermitted;
        if (equalLettersIgnoringASCIICase(restrictionString, "invisibleautoplaynotpermitted"_s))
            restrictions |= MediaElementSession::InvisibleAutoplayNotPermitted;
        if (equalLettersIgnoringASCIICase(restrictionString, "overrideusergesturerequirementformaincontent"_s))
            restrictions |= MediaElementSession::OverrideUserGestureRequirementForMainContent;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergesturetocontrolcontrolsmanager"_s))
            restrictions |= MediaElementSession::RequireUserGestureToControlControlsManager;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireplaybackTocontrolcontrolsmanager"_s))
            restrictions |= MediaElementSession::RequirePlaybackToControlControlsManager;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforvideoduetolowpowermode"_s))
            restrictions |= MediaElementSession::RequireUserGestureForVideoDueToLowPowerMode;
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforvideoduetoaggressivethermalmitigation"_s))
            restrictions |= MediaElementSession::RequireUserGestureForVideoDueToAggressiveThermalMitigation;
        if (equalLettersIgnoringASCIICase(restrictionString, "requirepagevisibilitytoplayaudio"_s))
            restrictions |= MediaElementSession::RequirePageVisibilityToPlayAudio;
#if PLATFORM(APPLETV)
        if (equalLettersIgnoringASCIICase(restrictionString, "requirepagevisibilityforvideotobenowplaying"_s))
            restrictions |= MediaElementSession::RequirePageVisibilityForVideoToBeNowPlaying;
#endif
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergesturetostartaudibleplaybackwhenhidden"_s))
            restrictions |= MediaElementSession::RequireUserGestureToStartAudiblePlaybackWhenHidden;
    }
    mediaSession->addBehaviorRestriction(restrictions);
}

static std::optional<PlatformMediaSession::RemoteControlCommandType> remoteControlCommandForString(const String& commandString)
{
    if (equalLettersIgnoringASCIICase(commandString, "play"_s))
        return PlatformMediaSession::RemoteControlCommandType::PlayCommand;
    if (equalLettersIgnoringASCIICase(commandString, "pause"_s))
        return PlatformMediaSession::RemoteControlCommandType::PauseCommand;
    if (equalLettersIgnoringASCIICase(commandString, "stop"_s))
        return PlatformMediaSession::RemoteControlCommandType::StopCommand;
    if (equalLettersIgnoringASCIICase(commandString, "toggleplaypause"_s))
        return PlatformMediaSession::RemoteControlCommandType::TogglePlayPauseCommand;
    if (equalLettersIgnoringASCIICase(commandString, "beginseekingbackward"_s))
        return PlatformMediaSession::RemoteControlCommandType::BeginSeekingBackwardCommand;
    if (equalLettersIgnoringASCIICase(commandString, "endseekingbackward"_s))
        return PlatformMediaSession::RemoteControlCommandType::EndSeekingBackwardCommand;
    if (equalLettersIgnoringASCIICase(commandString, "beginseekingforward"_s))
        return PlatformMediaSession::RemoteControlCommandType::BeginSeekingForwardCommand;
    if (equalLettersIgnoringASCIICase(commandString, "endseekingforward"_s))
        return PlatformMediaSession::RemoteControlCommandType::EndSeekingForwardCommand;
    if (equalLettersIgnoringASCIICase(commandString, "seektoplaybackposition"_s))
        return PlatformMediaSession::RemoteControlCommandType::SeekToPlaybackPositionCommand;
    if (equalLettersIgnoringASCIICase(commandString, "beginscrubbing"_s))
        return PlatformMediaSession::RemoteControlCommandType::BeginScrubbingCommand;
    if (equalLettersIgnoringASCIICase(commandString, "endscrubbing"_s))
        return PlatformMediaSession::RemoteControlCommandType::EndScrubbingCommand;
    return std::nullopt;
}

ExceptionOr<void> Internals::postRemoteControlCommand(const String& commandString, float argument)
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    auto command = remoteControlCommandForString(commandString);
    if (!command)
        return Exception { ExceptionCode::InvalidAccessError };

    manager->processDidReceiveRemoteControlCommand(*command, { argument, { } });
    return { };
}

ExceptionOr<void> Internals::postSystemRemoteControlCommand(const String& commandString, float argument)
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    auto command = remoteControlCommandForString(commandString);
    if (!command)
        return Exception { ExceptionCode::InvalidAccessError };

    // The GPU process delivers the command the way a real system command arrives. Without one (WebKitLegacy, or
    // WebKit not using a GPU process) fall back to injecting into the local manager.
    if (!platformStrategies()->mediaStrategy()->postNowPlayingRemoteControlCommandToGPUProcessForTesting(*command, { argument, { } }))
        manager->processDidReceiveRemoteControlCommand(*command, { argument, { } });
    return { };
}

void Internals::activeAudioRouteDidChange(bool shouldPause)
{
#if PLATFORM(IOS) || PLATFORM(VISION)
    protect(MediaSessionHelper::sharedHelper())->activeAudioRouteDidChange(shouldPause ? MediaSessionHelperClient::ShouldPause::Yes : MediaSessionHelperClient::ShouldPause::No);
#else
    UNUSED_PARAM(shouldPause);
#endif
}

void Internals::simulateActiveOutputDeviceChange()
{
#if PLATFORM(IOS) || PLATFORM(VISION)
    protect(MediaSessionHelper::sharedHelper())->simulateActiveOutputDeviceChangeForTesting();
#endif
}

bool Internals::activeVideoRouteSupportsAirPlayVideo() const
{
#if PLATFORM(IOS) || PLATFORM(VISION)
    return MediaSessionHelper::sharedHelper().activeVideoRouteSupportsAirPlayVideo();
#else
    return false;
#endif
}

bool Internals::elementIsBlockingDisplaySleep(const HTMLMediaElement& element) const
{
    return element.isDisablingSleep();
}

bool Internals::isPlayerVisibleInViewport(const HTMLMediaElement& element) const
{
    auto* player = element.player();
    return player && player->viewportVisibility() == HTMLMediaElement::ViewportVisibility::VisibleInViewport;
}

bool Internals::isMediaElementIntersectingViewport(const HTMLMediaElement& element) const
{
    return element.isIntersectingViewport();
}

bool Internals::isPlayerMuted(const HTMLMediaElement& element) const
{
    RefPtr player = element.player();
    return player && player->muted();
}

bool Internals::isPlayerPaused(const HTMLMediaElement& element) const
{
    RefPtr player = element.player();
    return player && player->paused();
}

double Internals::effectiveRate(const HTMLMediaElement& element) const
{
    RefPtr player = element.player();
    return player ? player->effectiveRate() : 0.0;
}

void Internals::forceStereoDecoding(HTMLMediaElement& element)
{
    element.forceStereoDecoding();
}

void Internals::beginAudioSessionInterruption()
{
#if USE(AUDIO_SESSION)
    AudioSession::singleton().beginInterruptionForTesting();
#endif
}


void Internals::endAudioSessionInterruption()
{
#if USE(AUDIO_SESSION)
    AudioSession::singleton().endInterruptionForTesting();
#endif
}

void Internals::clearAudioSessionInterruptionFlag()
{
#if USE(AUDIO_SESSION)
    AudioSession::singleton().clearInterruptionFlagForTesting();
#endif
}

void Internals::suspendAllMediaBuffering()
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    page->suspendAllMediaBuffering();
}

void Internals::suspendAllMediaPlayback()
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    page->suspendAllMediaPlayback();
}

void Internals::resumeAllMediaPlayback()
{
    RefPtr frame = this->frame();
    if (!frame)
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    page->resumeAllMediaPlayback();
}

void Internals::setMediaElementGracePeriodForResumingPlaybackInBackground(const HTMLMediaElement& element, double gracePeriodInSeconds)
{
    element.mediaSession().setGracePeriodForResumingPlaybackInBackgroundForTesting(Seconds(gracePeriodInSeconds));
}
#endif // ENABLE(VIDEO)

#if ENABLE(WEB_AUDIO)
void Internals::setAudioContextRestrictions(AudioContext& context, StringView restrictionsString)
{
    auto restrictions = context.behaviorRestrictions();
    context.removeBehaviorRestriction(restrictions);

    restrictions = { };

    for (StringView restrictionString : restrictionsString.split(',')) {
        if (equalLettersIgnoringASCIICase(restrictionString, "requireusergestureforaudiostart"_s))
            restrictions.add(AudioContext::BehaviorRestrictionFlags::RequireUserGestureForAudioStartRestriction);
        if (equalLettersIgnoringASCIICase(restrictionString, "requirepageconsentforaudiostart"_s))
            restrictions.add(AudioContext::BehaviorRestrictionFlags::RequirePageConsentForAudioStartRestriction);
    }
    context.addBehaviorRestriction(restrictions);
}

Vector<float> Internals::waveShaperProcessCurveWithData(Vector<float> source, Vector<float> curve)
{
    Vector<float> destination(FillWith { }, source.size(), 0.0f);
    WaveShaperDSPKernel::processCurveWithData(std::span { source }, std::span { destination }, std::span { curve });
    return destination;
}

void Internals::useMockAudioDestinationCocoa()
{
#if PLATFORM(COCOA)
    AudioDestinationCocoa::createOverride = MockAudioDestinationCocoa::create;
#endif
}
#endif

void Internals::simulateSystemSleep() const
{
#if ENABLE(VIDEO)
    if (RefPtr manager = sessionManager())
        manager->processSystemWillSleep();
#endif
}

void Internals::simulateSystemWake() const
{
#if ENABLE(VIDEO)
    if (RefPtr manager = sessionManager())
        manager->processSystemDidWake();
#endif
}

std::optional<Internals::NowPlayingMetadata> Internals::nowPlayingMetadata() const
{
    RefPtr manager = sessionManager();
    if (!manager)
        return std::nullopt;

    if (auto nowPlayingInfo = manager->nowPlayingInfo()) {
        return { {
            nowPlayingInfo->metadata.title,
            nowPlayingInfo->metadata.artist,
            nowPlayingInfo->metadata.album,
            nowPlayingInfo->metadata.sourceApplicationIdentifier,
            nowPlayingInfo->metadata.artwork ? std::optional { NowPlayingInfoArtwork {
                nowPlayingInfo->metadata.artwork->src,
                nowPlayingInfo->metadata.artwork->mimeType
            } } : std::nullopt,
        } };
    }

    return std::nullopt;
}

ExceptionOr<Internals::NowPlayingState> Internals::nowPlayingState() const
{
#if ENABLE(VIDEO)
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    auto lastUpdatedNowPlayingInfoUniqueIdentifier = manager->lastUpdatedNowPlayingInfoUniqueIdentifier();
    return { { manager->lastUpdatedNowPlayingTitle(),
        manager->lastUpdatedNowPlayingDuration(),
        manager->lastUpdatedNowPlayingElapsedTime(),
        lastUpdatedNowPlayingInfoUniqueIdentifier ? lastUpdatedNowPlayingInfoUniqueIdentifier->toUInt64() : 0,
        manager->hasActiveNowPlayingSession(),
        manager->registeredAsNowPlayingApplication(),
        manager->haveEverRegisteredAsNowPlayingApplication()
    } };
#else
    return Exception { ExceptionCode::InvalidAccessError };
#endif
}

void Internals::setNowPlayingUpdateInterval(double interval)
{
    if (RefPtr manager = sessionManager())
        manager->setNowPlayingUpdateInterval(interval);
}

ExceptionOr<double> Internals::nowPlayingUpdateInterval() const
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    return manager->nowPlayingUpdateInterval();
}

ExceptionOr<unsigned> Internals::mediaSessionStatusUpdateCount() const
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    return manager->sessionStatusUpdateCountForTesting();
}

ExceptionOr<unsigned> Internals::activeMediaElementPageSearchCount() const
{
    RefPtr manager = sessionManager();
    if (!manager)
        return Exception { ExceptionCode::InvalidAccessError };

    return manager->pageSearchCountForTesting();
}


#if ENABLE(VIDEO)
RefPtr<HTMLMediaElement> Internals::bestMediaElementForRemoteControls(Internals::PlaybackControlsPurpose purpose)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return nullptr;

    return protect(document->page())->bestMediaElementForRemoteControls(purpose, document.get());
}

Internals::MediaSessionState Internals::mediaSessionState(HTMLMediaElement& element)
{
    return static_cast<Internals::MediaSessionState>(protect(element.mediaSession())->state());
}
#endif

ExceptionOr<Internals::MediaUsageState> Internals::mediaUsageState(HTMLMediaElement& element) const
{
#if ENABLE(VIDEO)
    protect(element.mediaSession())->updateMediaUsageIfChanged();
    auto info = element.mediaSession().mediaUsageInfo();
    if (!info)
        return Exception { ExceptionCode::NotSupportedError };

    return { { info.value().mediaURL.string(),
        info.value().isPlaying,
        info.value().canShowControlsManager,
        info.value().canShowNowPlayingControls,
        info.value().isSuspended,
        info.value().isInActiveDocument,
        info.value().isFullscreen,
        info.value().isMuted,
        info.value().isMediaDocumentInMainFrame,
        info.value().isVideo,
        info.value().isAudio,
        info.value().hasVideo,
        info.value().hasAudio,
        info.value().hasRenderer,
        info.value().audioElementWithUserGesture,
        info.value().userHasPlayedAudioBefore,
        info.value().isElementRectMostlyInMainFrame,
        info.value().playbackPermitted,
        info.value().pageMediaPlaybackSuspended,
        info.value().isMediaDocumentAndNotOwnerElement,
        info.value().pageExplicitlyAllowsElementToAutoplayInline,
        info.value().requiresFullscreenForVideoPlaybackAndFullscreenNotPermitted,
        info.value().isVideoAndRequiresUserGestureForVideoRateChange,
        info.value().isAudioAndRequiresUserGestureForAudioRateChange,
        info.value().isVideoAndRequiresUserGestureForVideoDueToLowPowerMode,
        info.value().isVideoAndRequiresUserGestureForVideoDueToAggressiveThermalMitigation,
        info.value().noUserGestureRequired,
        info.value().requiresPlaybackAndIsNotPlaying,
        info.value().hasEverNotifiedAboutPlaying,
        info.value().outsideOfFullscreen,
        info.value().isLargeEnoughForMainContent,
    } };

#else
    UNUSED_PARAM(element);
    return Exception { ExceptionCode::InvalidAccessError };
#endif
}

ExceptionOr<bool> Internals::elementShouldDisplayPosterImage(HTMLVideoElement& element) const
{
#if ENABLE(VIDEO)
    return element.shouldDisplayPosterImage();
#else
    UNUSED_PARAM(element);
    return Exception { ExceptionCode::InvalidAccessError };
#endif
}

#if ENABLE(VIDEO)
size_t Internals::mediaElementCount() const
{
    return HTMLMediaElement::allMediaElements().size();
}

void Internals::setMediaElementVolumeLocked(HTMLMediaElement& element, bool volumeLocked)
{
    element.setVolumeLocked(volumeLocked);
}

String Internals::mediaElementViewportVisibility(HTMLMediaElement& element)
{
    return convertEnumerationToString(element.viewportVisibility());
}

#if ENABLE(SPEECH_SYNTHESIS)
SpeechSynthesisUtterance* Internals::speechSynthesisUtteranceForCue(const VTTCue& cue)
{
    return cue.speechUtterance();
}

ExceptionOr<RefPtr<VTTCue>> Internals::mediaElementCurrentlySpokenCue(HTMLMediaElement& element)
{
    RefPtr cue = dynamicDowncast<VTTCue>(element.cueBeingSpoken());
    ASSERT(cue);
    if (!cue)
        return Exception { ExceptionCode::InvalidAccessError };

    return cue;
}
#endif

bool Internals::elementIsActiveNowPlayingSession(HTMLMediaElement& element) const
{
    return element.isActiveNowPlayingSession();
}

void Internals::elementIsActiveNowPlayingSessionInGPUProcess(HTMLMediaElement& element, DOMPromiseDeferred<IDLBoolean>&& promise)
{
    platformStrategies()->mediaStrategy()->isActiveNowPlayingSessionInGPUProcessForTesting(protect(element.mediaSession())->mediaSessionIdentifier(), [promise = WTF::move(promise)](bool result) mutable {
        promise.resolve(result);
    });
}

void Internals::hostedVideoLayerBoundsInGPUProcess(HTMLMediaElement& element, DOMPromiseDeferred<IDLInterface<DOMRect>>&& promise)
{
    platformStrategies()->mediaStrategy()->hostedVideoLayerBoundsInGPUProcessForTesting(element.identifier(), [promise = WTF::move(promise)](std::optional<FloatRect> bounds) mutable {
        if (!bounds) {
            promise.reject(ExceptionCode::NotFoundError);
            return;
        }
        promise.resolve(DOMRect::create(*bounds));
    });
}

void Internals::elementIsRemoteCommandTargetInGPUProcess(HTMLMediaElement& element, DOMPromiseDeferred<IDLBoolean>&& promise)
{
    platformStrategies()->mediaStrategy()->isRemoteCommandTargetSessionInGPUProcessForTesting(protect(element.mediaSession())->mediaSessionIdentifier(), [promise = WTF::move(promise)](bool result) mutable {
        promise.resolve(result);
    });
}

#endif // ENABLE(VIDEO)

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
void Internals::setMockMediaPlaybackTargetPickerEnabled(bool enabled)
{
    RefPtr frame = this->frame();
    if (!frame || !frame->page())
        return;

    protect(frame->page())->setMockMediaPlaybackTargetPickerEnabled(enabled);
}

ExceptionOr<void> Internals::setMockMediaPlaybackTargetPickerState(const String& deviceName, const String& deviceState)
{
    RefPtr frame = this->frame();
    if (!frame || !frame->page())
        return Exception { ExceptionCode::InvalidAccessError };

    MediaPlaybackTargetMock::State state = MediaPlaybackTargetMock::State::Unknown;

    if (equalLettersIgnoringASCIICase(deviceState, "deviceavailable"_s))
        state = MediaPlaybackTargetMock::State::OutputDeviceAvailable;
    else if (equalLettersIgnoringASCIICase(deviceState, "deviceunavailable"_s))
        state = MediaPlaybackTargetMock::State::OutputDeviceUnavailable;
    else if (equalLettersIgnoringASCIICase(deviceState, "unknown"_s))
        state = MediaPlaybackTargetMock::State::Unknown;
    else
        return Exception { ExceptionCode::InvalidAccessError };

    protect(frame->page())->setMockMediaPlaybackTargetPickerState(deviceName, state);
    return { };
}

void Internals::mockMediaPlaybackTargetPickerDismissPopup()
{
    RefPtr frame = this->frame();
    if (!frame || !frame->page())
        return;

    protect(frame->page())->mockMediaPlaybackTargetPickerDismissPopup();
}

void Internals::mockMediaPlaybackTargetPickerRect(DOMPromiseDeferred<IDLInterface<DOMRect>>&& promise)
{
    RefPtr frame = this->frame();
    if (!frame || !frame->page()) {
        promise.reject(Exception { ExceptionCode::InvalidAccessError });
        return;
    }

    protect(frame->page())->mockMediaPlaybackTargetPickerRect([promise = WTF::move(promise)](FloatRect rect) mutable {
        promise.resolve(DOMRect::create(rect));
    });
}
#endif

bool Internals::isMonitoringWirelessRoutes() const
{
#if ENABLE(VIDEO)
    if (RefPtr manager = sessionManager())
        return manager->isMonitoringWirelessTargets();
#endif

    return false;
}

ExceptionOr<Ref<MockPageOverlay>> Internals::installMockPageOverlay(PageOverlayType type, const MockPageOverlayOptions& options)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr<LocalFrame> rootFrame;
    if (options.associateWithLocalRoot) {
        if (type != PageOverlayType::Document)
            return Exception { ExceptionCode::NotSupportedError };
        RefPtr frame { document->frame() };
        if (!frame)
            return Exception { ExceptionCode::InvalidAccessError };
        rootFrame = &frame->rootFrame();
    }

    return MockPageOverlayClient::singleton().installOverlay(protect(*document->page()), type == PageOverlayType::View ? PageOverlay::OverlayType::View : PageOverlay::OverlayType::Document, rootFrame);
}

ExceptionOr<String> Internals::pageOverlayLayerTreeAsText(unsigned short flags) const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    RefPtr frame { document->frame() };
    if (!frame)
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    return MockPageOverlayClient::singleton().layerTreeAsText(protect(*document->page()), protect(frame->rootFrame()), toLayerTreeAsTextOptions(flags));
}

ExceptionOr<unsigned> Internals::pageOverlayCount() const
{
    RefPtr document { contextDocument() };
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    return document->page()->pageOverlayController().pageOverlays().size();
}

void Internals::setPageMuted(StringView statesString)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    WebCore::MediaProducerMutedStateFlags state;
    for (StringView stateString : statesString.split(',')) {
        if (equalLettersIgnoringASCIICase(stateString, "audio"_s))
            state.add(MediaProducerMutedState::AudioIsMuted);
        if (equalLettersIgnoringASCIICase(stateString, "capturedevices"_s))
            state.add(MediaProducer::AudioAndVideoCaptureIsMuted);
        if (equalLettersIgnoringASCIICase(stateString, "screencapture"_s))
            state.add(MediaProducerMutedState::ScreenCaptureIsMuted);
    }

    if (RefPtr page = document->page())
        page->setMuted(state);
}

String Internals::pageMediaState()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return emptyString();

    auto state = document->page()->mediaState();
    StringBuilder string;
    if (state.containsAny(MediaProducerMediaState::IsPlayingAudio))
        string.append("IsPlayingAudio,"_s);
    if (state.containsAny(MediaProducerMediaState::IsPlayingVideo))
        string.append("IsPlayingVideo,"_s);
    if (state.containsAny(MediaProducerMediaState::IsPlayingToExternalDevice))
        string.append("IsPlayingToExternalDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::RequiresPlaybackTargetMonitoring))
        string.append("RequiresPlaybackTargetMonitoring,"_s);
    if (state.containsAny(MediaProducerMediaState::ExternalDeviceAutoPlayCandidate))
        string.append("ExternalDeviceAutoPlayCandidate,"_s);
    if (state.containsAny(MediaProducerMediaState::DidPlayToEnd))
        string.append("DidPlayToEnd,"_s);
    if (state.containsAny(MediaProducerMediaState::IsSourceElementPlaying))
        string.append("IsSourceElementPlaying,"_s);

    if (state.containsAny(MediaProducerMediaState::IsNextTrackControlEnabled))
        string.append("IsNextTrackControlEnabled,"_s);
    if (state.containsAny(MediaProducerMediaState::IsPreviousTrackControlEnabled))
        string.append("IsPreviousTrackControlEnabled,"_s);

    if (state.containsAny(MediaProducerMediaState::HasPlaybackTargetAvailabilityListener))
        string.append("HasPlaybackTargetAvailabilityListener,"_s);
    if (state.containsAny(MediaProducerMediaState::HasAudioOrVideo))
        string.append("HasAudioOrVideo,"_s);

    if (state.containsAny(MediaProducerMediaState::HasActiveAudioCaptureDevice))
        string.append("HasActiveAudioCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasMutedAudioCaptureDevice))
        string.append("HasMutedAudioCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasInterruptedAudioCaptureDevice))
        string.append("HasInterruptedAudioCaptureDevice,"_s);

    if (state.containsAny(MediaProducerMediaState::HasActiveVideoCaptureDevice))
        string.append("HasActiveVideoCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasMutedVideoCaptureDevice))
        string.append("HasMutedVideoCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasInterruptedVideoCaptureDevice))
        string.append("HasInterruptedVideoCaptureDevice,"_s);

    if (state.containsAny(MediaProducerMediaState::HasUserInteractedWithMediaElement))
        string.append("HasUserInteractedWithMediaElement,"_s);

    if (state.containsAny(MediaProducerMediaState::HasActiveScreenCaptureDevice))
        string.append("HasActiveScreenCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasMutedScreenCaptureDevice))
        string.append("HasMutedScreenCaptureDevice,"_s);

    if (state.containsAny(MediaProducerMediaState::HasActiveWindowCaptureDevice))
        string.append("HasActiveWindowCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasMutedWindowCaptureDevice))
        string.append("HasMutedWindowCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasInterruptedWindowCaptureDevice))
        string.append("HasInterruptedWindowCaptureDevice,"_s);

    if (state.containsAny(MediaProducerMediaState::HasActiveSystemAudioCaptureDevice))
        string.append("HasActiveSystemAudioCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasMutedSystemAudioCaptureDevice))
        string.append("HasMutedSystemAudioCaptureDevice,"_s);
    if (state.containsAny(MediaProducerMediaState::HasInterruptedSystemAudioCaptureDevice))
        string.append("HasInterruptedSystemAudioCaptureDevice,"_s);

    if (string.isEmpty())
        string.append("IsNotPlaying"_s);
    else
        string.shrink(string.length() - 1);

    return string.toString();
}

void Internals::setPageDefersLoading(bool defersLoading)
{
    RefPtr document = contextDocument();
    if (!document)
        return;
    if (RefPtr page = document->page())
        page->setDefersLoading(defersLoading);
}

ExceptionOr<bool> Internals::pageDefersLoading()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };
    return document->page()->defersLoading();
}

void Internals::grantUniversalAccess()
{
    if (RefPtr document = contextDocument())
        document->securityOrigin().grantUniversalAccess();
}

void Internals::disableCORSForURL(const String& url)
{
    if (RefPtr page = contextDocument() ? contextDocument()->page() : nullptr)
        page->addCORSDisablingPatternForTesting(UserContentURLPattern { url });
}

RefPtr<File> Internals::createFile(const String& path)
{
    RefPtr document = contextDocument();
    if (!document)
        return nullptr;

    URL url = document->encodingParseURL(path);
    if (!url.protocolIsFile())
        return nullptr;

    if (RefPtr page = document->page())
        page->chrome().client().registerBlobPathForTesting(url.fileSystemPath(), [] () { });

    return File::create(document, url.fileSystemPath());
}
void Internals::asyncCreateFile(const String& path, DOMPromiseDeferred<IDLInterface<File>>&& promise)
{
    RefPtr document = contextDocument();
    if (!document) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    URL url = document->encodingParseURL(path);
    if (!url.protocolIsFile()) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    if (RefPtr page = document->page()) {
        String fileSystemPath = url.fileSystemPath();
        page->chrome().client().registerBlobPathForTesting(fileSystemPath, [promise = WTF::move(promise), weakDocument = WeakPtr { *document }, url = WTF::move(url)] () mutable {
            RefPtr document = weakDocument;
            if (!document) {
                promise.reject(ExceptionCode::InvalidStateError);
                return;
            }
            promise.resolve(File::create(document, url.fileSystemPath()));
        });
    } else
        promise.reject(ExceptionCode::InvalidStateError);
}


String Internals::createTemporaryFile(const String& name, const String& contents)
{
    if (name.isEmpty())
        return nullString();

    auto [path, file] = FileSystem::openTemporaryFile(makeString("WebCoreTesting-"_s, name));
    if (!file)
        return nullString();

    file.write(utf8Bytes(contents));
    return path.get();
}

String Internals::documentIPAddressSpace() const
{
    RefPtr document = contextDocument();
    if (!document)
        return "unknown"_s;

    switch (document->ipAddressSpace()) {
    case IPAddressSpace::Public:
        return "public"_s;
    case IPAddressSpace::Local:
        return "local"_s;
    case IPAddressSpace::Loopback:
        return "loopback"_s;
    case IPAddressSpace::Unknown:
        return "unknown"_s;
    }
    ASSERT_NOT_REACHED();
    return "unknown"_s;
}

void Internals::setDocumentIPAddressSpace(const String& addressSpace)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    if (addressSpace == "public"_s)
        document->setIPAddressSpace(IPAddressSpace::Public);
    else if (addressSpace == "local"_s)
        document->setIPAddressSpace(IPAddressSpace::Local);
    else if (addressSpace == "loopback"_s)
        document->setIPAddressSpace(IPAddressSpace::Loopback);
}

void Internals::setLoadSourceOriginOverride(const String& origin)
{
    if (RefPtr document = contextDocument())
        document->setLoadSourceOriginOverrideForTesting(SecurityOrigin::createFromString(origin));
}

void Internals::queueMicroTask(int testNumber)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    document->queueMicrotask([document, testNumber] {
        document->addConsoleMessage(MessageSource::JS, MessageLevel::Debug, makeString("MicroTask #"_s, testNumber, " has run."_s));
    });
}

#if ENABLE(CONTENT_FILTERING)

MockContentFilterSettings& Internals::mockContentFilterSettings()
{
    return MockContentFilterSettings::singleton();
}

#endif

static void serializeOffset(StringBuilder& builder, const SnapOffset<LayoutUnit>& snapOffset)
{
    builder.append(snapOffset.offset.toUnsigned());
    if (snapOffset.stop == ScrollSnapStop::Always)
        builder.append(" (always)"_s);
}

static void serializeOffsets(StringBuilder& builder, const Vector<SnapOffset<LayoutUnit>>& snapOffsets)
{
    builder.append("{ "_s, interleave(borrow(snapOffsets), serializeOffset, ", "_s), " }"_s);
}

void Internals::setPlatformMomentumScrollingPredictionEnabled(bool enabled)
{
    ScrollingMomentumCalculator::setPlatformMomentumScrollingPredictionEnabled(enabled);
}

ExceptionOr<String> Internals::scrollSnapOffsets(Element& element)
{
    auto areaOrException = scrollableAreaForNode(&element);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    if (!scrollableArea)
        return Exception { ExceptionCode::InvalidAccessError };

    auto* offsetInfo = scrollableArea->snapOffsetsInfo();
    StringBuilder result;
    if (offsetInfo && !offsetInfo->horizontalSnapOffsets.isEmpty()) {
        result.append("horizontal = "_s);
        serializeOffsets(result, offsetInfo->horizontalSnapOffsets);
    }

    if (offsetInfo && !offsetInfo->verticalSnapOffsets.isEmpty()) {
        if (result.length())
            result.append(", "_s);
        result.append("vertical = "_s);
        serializeOffsets(result, offsetInfo->verticalSnapOffsets);
    }

    return String { result.toString() };
}

ExceptionOr<bool> Internals::isScrollSnapInProgress(Element& element)
{
    auto areaOrException = scrollableAreaForNode(&element);
    if (areaOrException.hasException())
        return areaOrException.releaseException();

    CheckedPtr scrollableArea = areaOrException.releaseReturnValue();
    if (!scrollableArea)
        return Exception { ExceptionCode::InvalidAccessError };

    return scrollableArea->isScrollSnapInProgress();
}

bool Internals::testPreloaderSettingViewport()
{
    return testPreloadScannerViewportSupport(protect(contextDocument()));
}

ExceptionOr<String> Internals::pathStringWithShrinkWrappedRects(const Vector<double>& rectComponents, double radius)
{
    if (rectComponents.size() % 4)
        return Exception { ExceptionCode::InvalidAccessError };

    Vector<FloatRect> rects;
    for (unsigned i = 0; i < rectComponents.size(); i += 4)
        rects.append(FloatRect(rectComponents[i], rectComponents[i + 1], rectComponents[i + 2], rectComponents[i + 3]));

    auto builder = makeUniqueRef<SVGPathStringBuilder>();
    PathUtilities::pathWithShrinkWrappedRects(rects, radius).applyElements([&builder](const PathElement& element) {
        switch (element.type) {
        case PathElement::Type::MoveToPoint:
            builder->moveTo(element.points[0], false, AbsoluteCoordinates);
            return;
        case PathElement::Type::AddLineToPoint:
            builder->lineTo(element.points[0], AbsoluteCoordinates);
            return;
        case PathElement::Type::AddQuadCurveToPoint:
            builder->curveToQuadratic(element.points[0], element.points[1], AbsoluteCoordinates);
            return;
        case PathElement::Type::AddCurveToPoint:
            builder->curveToCubic(element.points[0], element.points[1], element.points[2], AbsoluteCoordinates);
            return;
        case PathElement::Type::CloseSubpath:
            builder->closePath();
            return;
        }
        ASSERT_NOT_REACHED();
    });
    return builder->result();
}

void Internals::systemBeep()
{
    SystemSoundManager::singleton().systemBeep();
}

#if ENABLE(VIDEO)

void Internals::setMediaControlsMaximumRightContainerButtonCountOverride(HTMLMediaElement& mediaElement, size_t count)
{
    mediaElement.setMediaControlsMaximumRightContainerButtonCountOverride(count);
}

void Internals::setMediaControlsHidePlaybackRates(HTMLMediaElement& mediaElement, bool hidePlaybackRates)
{
    mediaElement.setMediaControlsHidePlaybackRates(hidePlaybackRates);
}

#endif // ENABLE(VIDEO)

void Internals::setPageMediaVolume(float volume)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->setMediaVolume(volume);
}

float Internals::pageMediaVolume()
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;

    RefPtr page = document->page();
    if (!page)
        return 0;

    return page->mediaVolume();
}

#if ENABLE(NSREFRESHCONTROLLER_TESTING)
void Internals::setPageHasRefreshControllerForTesting(bool hasRefreshController)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->setHasRefreshController(hasRefreshController);
}
#endif

#if !PLATFORM(COCOA)

String Internals::userVisibleString(const DOMURL& url)
{
    return WTF::URLHelpers::userVisibleURL(makeUTF8CString(url.href().string()).span());
}

#endif

void Internals::setShowAllPlugins(bool show)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->setShowAllPlugins(show);
}

bool Internals::isReadableStreamDisturbed(ReadableStream& stream)
{
    return stream.isDisturbed();
}

void Internals::observeReadableStreamLifetime(ReadableStream& stream)
{
    m_observedLiveReadableStreams.add(stream);
}

unsigned Internals::observedLiveReadableStreamCount()
{
    return m_observedLiveReadableStreams.computeSize();
}

JSValue Internals::cloneArrayBuffer(JSC::JSGlobalObject& lexicalGlobalObject, JSValue buffer, JSValue srcByteOffset, JSValue srcLength)
{
    auto& vm = lexicalGlobalObject.vm();
    const Identifier& privateName = builtinNames(vm).cloneArrayBufferPrivateName();
    JSValue value;
    PropertySlot propertySlot(value, PropertySlot::InternalMethodType::Get);
    lexicalGlobalObject.methodTable()->getOwnPropertySlot(&lexicalGlobalObject, &lexicalGlobalObject, privateName, propertySlot);
    value = propertySlot.getValue(&lexicalGlobalObject, privateName);
    ASSERT(value.isCallable());

    JSObject* function = value.getObject();
    auto callData = JSC::getCallData(function);
    ASSERT(callData.type != JSC::CallData::Type::None);
    MarkedArgumentBuffer arguments;
    arguments.append(buffer);
    arguments.append(srcByteOffset);
    arguments.append(srcLength);
    ASSERT(!arguments.hasOverflowed());

    return JSC::call(&lexicalGlobalObject, function, callData, JSC::jsUndefined(), arguments);
}

String Internals::resourceLoadStatisticsForURL(const DOMURL& url)
{
    return ResourceLoadObserver::singleton().statisticsForURL(url.href());
}

void Internals::setTrackingPreventionEnabled(bool enable)
{
    auto& enabledBeforeTest = trackingPreventionEnabledBeforeTest();
    if (!enabledBeforeTest)
        enabledBeforeTest = DeprecatedGlobalSettings::trackingPreventionEnabled();
    DeprecatedGlobalSettings::setTrackingPreventionEnabled(enable);
}

bool Internals::isThirdPartyScriptOnStack() const
{
    RefPtr document = contextDocument();
    if (!document)
        return false;
    Ref vm = document->vm();
    return JSC::isThirdPartyTaintedCodeOnStack(vm, vm->topCallFrame);
}

String Internals::composedTreeAsText(Node& node)
{
    if (!is<ContainerNode>(node))
        return emptyString();
    return WebCore::composedTreeAsText(downcast<ContainerNode>(node));
}

String Internals::composedTreeAsTextFromNode(Node& root, Node& startNode)
{
    if (!is<ContainerNode>(root))
        return emptyString();
    return WebCore::composedTreeAsTextFromNode(downcast<ContainerNode>(root), startNode);
}

bool Internals::isProcessingUserGesture()
{
    return UserGestureIndicator::processingUserGesture();
}

void Internals::withUserGesture(Ref<VoidCallback>&& callback)
{
    UserGestureIndicator gestureIndicator(IsProcessingUserGesture::Yes, protect(contextDocument()));
    callback->invoke();
}

void Internals::withoutUserGesture(Ref<VoidCallback>&& callback)
{
    UserGestureIndicator gestureIndicator(IsProcessingUserGesture::No, protect(contextDocument()));
    callback->invoke();
}

bool Internals::userIsInteracting()
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr page = document->page())
            return page->chrome().client().userIsInteracting();
    }
    return false;
}

bool Internals::hasTransientActivation()
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr window = document->window())
            return window->hasTransientActivation();
    }
    return false;
}

bool Internals::consumeTransientActivation()
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr window = document->window())
            return window->consumeTransientActivation();
    }
    return false;
}

double Internals::lastHandledUserGestureTimestamp()
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;

    return document->lastHandledUserGestureTimestamp().secondsSinceEpoch().value();
}

bool Internals::hasHistoryActionActivation()
{
    if (auto* document = contextDocument()) {
        if (auto* window = document->window())
            return window->hasHistoryActionActivation();
    }
    return false;
}

bool Internals::consumeHistoryActionUserActivation()
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr window = document->window())
            return window->consumeHistoryActionUserActivation();
    }
    return false;
}

void Internals::setUserInterfaceLayoutDirection(UserInterfaceLayoutDirection userInterfaceLayoutDirection)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->setUserInterfaceLayoutDirection(userInterfaceLayoutDirection == UserInterfaceLayoutDirection::LTR ? WebCore::UserInterfaceLayoutDirection::LTR : WebCore::UserInterfaceLayoutDirection::RTL);
}

#if !PLATFORM(COCOA)

bool Internals::userPrefersReducedMotion() const
{
    return false;
}

bool Internals::userPrefersContrast() const
{
    return false;
}

#if ENABLE(VIDEO)
double Internals::privatePlayerVolume(const HTMLMediaElement&)
{
    return 0;
}

bool Internals::privatePlayerMuted(const HTMLMediaElement&)
{
    return false;
}
#endif

RefPtr<SharedBuffer> Internals::pngDataForTesting()
{
    return nullptr;
}

#endif // !PLATFORM(COCOA)

#if ENABLE(VIDEO)
bool Internals::isMediaElementHidden(const HTMLMediaElement& media)
{
    return media.elementIsHidden();
}

double Internals::elementEffectivePlaybackRate(const HTMLMediaElement& media)
{
    return media.effectivePlaybackRate();
}

double Internals::privatePlayerCurrentTime(HTMLMediaElement& media)
{
    return media.mediaPlayerCurrentTime();
}

#endif

ExceptionOr<void> Internals::setIsPlayingToBluetoothOverride(std::optional<bool> isPlaying)
{
#if ENABLE(ROUTING_ARBITRATION)
    AudioSession::singleton().setIsPlayingToBluetoothOverride(isPlaying);
    return { };
#else
    UNUSED_PARAM(isPlaying);
    return Exception { ExceptionCode::NotSupportedError };
#endif
}

void Internals::reportBacktrace()
{
    WTFReportBacktrace();
}

void Internals::setBaseWritingDirection(BaseWritingDirection direction)
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr frame = document->frame()) {
            Ref editor = frame->editor();
            switch (direction) {
            case BaseWritingDirection::Ltr:
                editor->setBaseWritingDirection(WritingDirection::LeftToRight);
                break;
            case BaseWritingDirection::Rtl:
                editor->setBaseWritingDirection(WritingDirection::RightToLeft);
                break;
            case BaseWritingDirection::Natural:
                editor->setBaseWritingDirection(WritingDirection::Natural);
                break;
            }
        }
    }
}

#if ENABLE(POINTER_LOCK)
bool Internals::pageHasPendingPointerLock() const
{
    RefPtr document = contextDocument();
    if (!document)
        return false;

    RefPtr page = document->page();
    if (!page)
        return false;

    return page->pointerLockController().lockPending();
}

bool Internals::pageHasPointerLock() const
{
    RefPtr document = contextDocument();
    if (!document)
        return false;

    RefPtr page = document->page();
    if (!page)
        return false;

    auto& controller = page->pointerLockController();
    return controller.element() && !controller.lockPending();
}
#endif

void Internals::postTask(Ref<VoidCallback>&& callback)
{
    RefPtr document = contextDocument();
    if (!document) {
        callback->invoke();
        return;
    }

    document->postTask([callback = WTF::move(callback)](ScriptExecutionContext&) {
        callback->invoke();
    });
}

static std::optional<TaskSource> taskSourceFromString(const String& taskSourceName)
{
    if (taskSourceName == "DOMManipulation"_s)
        return TaskSource::DOMManipulation;
    return std::nullopt;
}

ExceptionOr<void> Internals::queueTask(ScriptExecutionContext& context, const String& taskSourceName, Ref<VoidCallback>&& callback)
{
    auto source = taskSourceFromString(taskSourceName);
    if (!source)
        return Exception { ExceptionCode::NotSupportedError };

    context.queueTask(*source, [callback = WTF::move(callback)] {
        callback->invoke();
    });

    return { };
}

ExceptionOr<void> Internals::queueTaskToQueueMicrotask(Document& document, const String& taskSourceName, Ref<VoidCallback>&& callback)
{
    auto source = taskSourceFromString(taskSourceName);
    if (!source)
        return Exception { ExceptionCode::NotSupportedError };

    ScriptExecutionContext& context = document; // This avoids unnecessarily exporting Document::eventLoop.
    context.queueTask(*source, [movedCallback = WTF::move(callback), protectedDocument = Ref { document }] mutable {
        protectedDocument->queueMicrotask([callback = WTF::move(movedCallback)] {
            callback->invoke();
        });
    });

    return { };
}

ExceptionOr<bool> Internals::hasSameEventLoopAs(WindowProxy& proxy)
{
    RefPtr<ScriptExecutionContext> context = contextDocument();
    if (!context || !proxy.frame())
        return Exception { ExceptionCode::InvalidStateError };

    RefPtr proxyFrame = dynamicDowncast<LocalFrame>(*proxy.frame());
    if (!proxyFrame)
        return false;
    RefPtr<ScriptExecutionContext> proxyContext = proxyFrame->document();
    if (!proxyContext)
        return Exception { ExceptionCode::InvalidStateError };

    return protect(context->eventLoop())->hasSameEventLoopAs(protect(proxyContext->eventLoop()));
}

Vector<String> Internals::accessKeyModifiers() const
{
    Vector<String> accessKeyModifierStrings;

    for (auto modifier : EventHandler::accessKeyModifiers()) {
        switch (modifier) {
        case PlatformEvent::Modifier::AltKey:
            accessKeyModifierStrings.append("altKey"_s);
            break;
        case PlatformEvent::Modifier::ControlKey:
            accessKeyModifierStrings.append("ctrlKey"_s);
            break;
        case PlatformEvent::Modifier::MetaKey:
            accessKeyModifierStrings.append("metaKey"_s);
            break;
        case PlatformEvent::Modifier::ShiftKey:
            accessKeyModifierStrings.append("shiftKey"_s);
            break;
        case PlatformEvent::Modifier::CapsLockKey:
            accessKeyModifierStrings.append("capsLockKey"_s);
            break;
        case PlatformEvent::Modifier::AltGraphKey:
            ASSERT_NOT_REACHED(); // AltGraph is only for DOM API.
            break;
        }
    }

    return accessKeyModifierStrings;
}

void Internals::setQuickLookPassword(const String& password)
{
#if PLATFORM(IOS_FAMILY) && USE(QUICK_LOOK)
    auto& quickLookHandleClient = MockPreviewLoaderClient::singleton();
    LegacyPreviewLoader::setClientForTesting(&quickLookHandleClient);
    quickLookHandleClient.setPassword(password);
#else
    UNUSED_PARAM(password);
#endif
}

void Internals::setAsRunningUserScripts(Document& document)
{
    if (RefPtr page = document.page())
        page->setHasInjectedUserScript();
}

#if ENABLE(WEBGL)
void Internals::simulateEventForWebGLContext(SimulatedWebGLContextEvent event, WebGLRenderingContextBase& context)
{
    WebGLRenderingContext::SimulatedEventForTesting contextEvent;
    switch (event) {
    case SimulatedWebGLContextEvent::GPUStatusFailure:
        contextEvent = WebGLRenderingContext::SimulatedEventForTesting::GPUStatusFailure;
        break;
    case SimulatedWebGLContextEvent::Timeout:
        contextEvent = WebGLRenderingContext::SimulatedEventForTesting::Timeout;
        break;
    case SimulatedWebGLContextEvent::DisplayBufferAllocationFailure:
        contextEvent = WebGLRenderingContext::SimulatedEventForTesting::DisplayBufferAllocationFailure;
        break;
    case SimulatedWebGLContextEvent::RenderbufferAllocationFailure:
        contextEvent = WebGLRenderingContext::SimulatedEventForTesting::RenderbufferAllocationFailure;
        break;
    default:
        ASSERT_NOT_REACHED();
        return;
    }
    context.simulateEventForTesting(contextEvent);
}

RequestedGPU Internals::requestedGPU(WebGLRenderingContextBase& context)
{
    switch (context.creationAttributes().powerPreference) {
    case WebGLPowerPreference::Default:
        return RequestedGPU::Default;
    case WebGLPowerPreference::LowPower:
        return RequestedGPU::LowPower;
    case WebGLPowerPreference::HighPerformance:
        return RequestedGPU::HighPerformance;
    }
    ASSERT_NOT_REACHED();
    return RequestedGPU::Default;

}

Vector<int> Internals::webglMaxDrawingBufferSize(WebGLRenderingContextBase& context)
{
    RefPtr gl = context.graphicsContextGL();
    if (!gl)
        return { };
    auto size = gl->maxDrawingBufferSize();
    return { size[0], size[1] };
}

Vector<int> Internals::webglDefaultFramebufferAllocatedSize(WebGLRenderingContextBase& context)
{
    auto size = context.defaultFramebufferAllocatedSize();
    return { size.width(), size.height() };
}

#if ENABLE(VIDEO)
void Internals::setWebGLVideoUploadPath(WebGLRenderingContextBase& context, WebGLVideoUploadPath path)
{
    using Path = WebGLRenderingContextBase::VideoUploadPathForTesting;
    switch (path) {
    case WebGLVideoUploadPath::Default:
        context.setVideoUploadPathForTesting(Path::Default);
        return;
    case WebGLVideoUploadPath::Software:
        context.setVideoUploadPathForTesting(Path::Software);
        return;
    case WebGLVideoUploadPath::Hardware:
        context.setVideoUploadPathForTesting(Path::Hardware);
        return;
    }
    ASSERT_NOT_REACHED();
}

static String webglVideoUploadFourCCString(uint32_t value)
{
    if (!value)
        return emptyString();
    auto characters = FourCC(value).string();
    if (std::ranges::all_of(std::span { characters }.first(4), [](char c) { return c >= 0x20 && c < 0x7f; }))
        return String::fromLatin1(characters.data());
    return makeString("0x"_s, hex(value, 8));
}

static ASCIILiteral webglVideoUploadOutcomeName(GraphicsContextGL::VideoUploadOutcome outcome)
{
    switch (outcome) {
    case GraphicsContextGL::VideoUploadOutcome::Direct: return "direct"_s;
    case GraphicsContextGL::VideoUploadOutcome::Converted: return "converted"_s;
    case GraphicsContextGL::VideoUploadOutcome::Cached: return "cached"_s;
    case GraphicsContextGL::VideoUploadOutcome::NotTransferable: return "not-transferable"_s;
    case GraphicsContextGL::VideoUploadOutcome::ContextLost: return "context-lost"_s;
    case GraphicsContextGL::VideoUploadOutcome::NoFrame: return "gpu-no-frame"_s;
    case GraphicsContextGL::VideoUploadOutcome::Unsupported: return "unsupported"_s;
    case GraphicsContextGL::VideoUploadOutcome::ConversionFailed: return "conversion-failed"_s;
    case GraphicsContextGL::VideoUploadOutcome::NoIOSurface: return "no-iosurface"_s;
    case GraphicsContextGL::VideoUploadOutcome::CopyFailed: return "copy-failed"_s;
    case GraphicsContextGL::VideoUploadOutcome::PbufferFailed: return "pbuffer-failed"_s;
    }
    ASSERT_NOT_REACHED();
    return "unknown"_s;
}

static ASCIILiteral webglVideoUploadDecisionName(WebGLRenderingContextBase::VideoUploadDecision decision)
{
    using Decision = WebGLRenderingContextBase::VideoUploadDecision;
    switch (decision) {
    case Decision::Copy: return "copy"_s;
    case Decision::Forced: return "forced"_s;
    case Decision::GateFunction: return "gate-function"_s;
    case Decision::GateSourceRect: return "gate-source-rect"_s;
    case Decision::GateCombination: return "gate-combination"_s;
    case Decision::GateVideoFrameFormat: return "gate-videoframe-format"_s;
    case Decision::NoFrame: return "no-frame"_s;
    }
    ASSERT_NOT_REACHED();
    return "unknown"_s;
}

static ASCIILiteral webglVideoUploadPathName(WebGLRenderingContextBase::VideoUploadPathTakenForTesting path)
{
    using Path = WebGLRenderingContextBase::VideoUploadPathTakenForTesting;
    switch (path) {
    case Path::Hardware: return "hardware"_s;
    case Path::Software: return "software"_s;
    case Path::None: return "none"_s;
    }
    ASSERT_NOT_REACHED();
    return "unknown"_s;
}

std::optional<Internals::WebGLVideoUploadRecord> Internals::webglLastVideoUpload(WebGLRenderingContextBase& context)
{
    auto record = context.lastVideoUploadForTesting();
    if (!record)
        return std::nullopt;
    WebGLVideoUploadRecord result { webglVideoUploadPathName(record->path), { }, emptyString(), record->sequence };
    if (record->decision != WebGLRenderingContextBase::VideoUploadDecision::Copy)
        result.reason = webglVideoUploadDecisionName(record->decision);
    else if (!record->copy)
        result.reason = "unknown"_s; // The copy record is not this upload's.
    else {
        result.reason = webglVideoUploadOutcomeName(record->copy->outcome);
        result.pixelFormat = webglVideoUploadFourCCString(record->copy->pixelFormat);
    }
    return result;
}
#endif
#endif

void Internals::setPageVisibility(bool isVisible)
{
    updatePageActivityState(ActivityState::IsVisible, isVisible);
}

void Internals::setPageIsFocused(bool isFocused)
{
    updatePageActivityState(ActivityState::IsFocused, isFocused);
}

void Internals::setPageIsFocusedAndActive(bool isFocusedAndActive)
{
    updatePageActivityState({ ActivityState::IsFocused, ActivityState::WindowIsActive }, isFocusedAndActive);
}

void Internals::setPageIsInWindow(bool isInWindow)
{
    updatePageActivityState(ActivityState::IsInWindow, isInWindow);
}

void Internals::updatePageActivityState(OptionSet<ActivityState> statesToChange, bool newValue)
{
    RefPtr page = contextDocument() ? contextDocument()->page() : nullptr;
    if (!page)
        return;
    auto state = page->activityState();

    if (!newValue)
        state.remove(statesToChange);
    else
        state.add(statesToChange);

    page->setActivityState(state);
}

bool Internals::isPageActive() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return false;
    Ref page = *document->page();
    return page->activityState().contains(ActivityState::WindowIsActive);
}

#if ENABLE(MEDIA_STREAM)
void Internals::setMockAudioTrackChannelNumber(MediaStreamTrack& track, unsigned short channelNumber)
{
    if (RefPtr source = dynamicDowncast<MockRealtimeAudioSource>(track.source()))
        source->setChannelCount(channelNumber);
}

void Internals::setCameraMediaStreamTrackOrientation(MediaStreamTrack& track, int orientation)
{
    Ref source = track.source();
    if (!source->isCaptureSource())
        return;
    m_orientationNotifier.orientationChanged(orientation);
    source->monitorOrientation(m_orientationNotifier);
}

void Internals::stopObservingRealtimeMediaSource()
{
    if (!m_trackSource)
        return;

    Ref trackSource = *m_trackSource;
    switch (trackSource->type()) {
    case RealtimeMediaSource::Type::Audio:
        trackSource->removeAudioSampleObserver(*this);
        break;
    case RealtimeMediaSource::Type::Video:
        trackSource->removeVideoFrameObserver(*this);
        break;
    }
    trackSource->removeObserver(*this);

    m_trackSource = nullptr;
    m_trackAudioSampleCount = 0;
    m_trackVideoSampleCount = 0;
}

void Internals::observeMediaStreamTrack(MediaStreamTrack& track)
{
    stopObservingRealtimeMediaSource();

    m_trackVideoRotation = -1;
    m_trackSource = track.source();
    Ref trackSource = *m_trackSource;
    trackSource->addObserver(*this);
    switch (trackSource->type()) {
    case RealtimeMediaSource::Type::Audio:
        trackSource->addAudioSampleObserver(*this);
        break;
    case RealtimeMediaSource::Type::Video:
        trackSource->addVideoFrameObserver(*this);
        break;
    }
}

void Internals::mediaStreamTrackVideoFrameRotation(DOMPromiseDeferred<IDLShort>&& promise)
{
    promise.resolve(m_trackVideoRotation);
}

void Internals::videoFrameAvailable(VideoFrame& videoFrame, VideoFrameTimeMetadata)
{
    callOnMainThread([this, weakThis = WeakPtr { *this }, videoFrame = Ref { videoFrame }] {
        if (!weakThis)
            return;
        m_trackVideoSampleCount++;
        m_trackVideoRotation = static_cast<int>(videoFrame->rotation());
    });
}

void Internals::delayMediaStreamTrackSamples(MediaStreamTrack& track, float delay)
{
    protect(track.source())->delaySamples(Seconds { delay });
}

void Internals::setMediaStreamTrackMuted(MediaStreamTrack& track, bool muted)
{
    protect(track.source())->setMuted(muted);
}

void Internals::removeMediaStreamTrack(MediaStream& stream, MediaStreamTrack& track)
{
    stream.allowEventTracksForTesting();
    stream.privateStream().removeTrack(track.privateTrack());
}

void Internals::simulateMediaStreamTrackCaptureSourceFailure(MediaStreamTrack& track)
{
    protect(track.source())->captureFailed();
}

void Internals::setMediaStreamTrackIdentifier(MediaStreamTrack& track, String&& id)
{
    track.setIdForTesting(WTF::move(id));
}

void Internals::setMediaStreamSourceInterrupted(MediaStreamTrack& track, bool interrupted)
{
    protect(track.source())->setInterruptedForTesting(interrupted);
}

const String& Internals::mediaStreamTrackPersistentId(const MediaStreamTrack& track)
{
    return track.source().persistentID();
}

size_t Internals::audioCaptureSourceCount() const
{
    if (RefPtr manager = sessionManager())
        return manager->audioCaptureSourceCount();

    return false;
}

bool Internals::supportsMultiMicrophoneCaptureWithoutEchoCancellation() const
{
#if PLATFORM(MAC)
    return true;
#else
    return false;
#endif
}

void Internals::deleteAudioUnit()
{
#if ENABLE(MEDIA_STREAM) && PLATFORM(COCOA)
    AudioMediaStreamTrackRendererUnit::singleton().deleteUnitForTesting();
#endif
}

bool Internals::isMediaStreamSourceInterrupted(MediaStreamTrack& track) const
{
    return protect(track.source())->interrupted();
}

bool Internals::isMediaStreamSourceEnded(MediaStreamTrack& track) const
{
    return track.source().isEnded();
}

bool Internals::isMockRealtimeMediaSourceCenterEnabled()
{
    return MockRealtimeMediaSourceCenter::mockRealtimeMediaSourceCenterEnabled();
}

bool Internals::shouldAudioTrackPlay(const AudioTrack& track)
{
    auto* audioTrack = dynamicDowncast<AudioTrackPrivateMediaStream>(track.privateTrack());
    return audioTrack && audioTrack->shouldPlay();
}
#endif // ENABLE(MEDIA_STREAM)

#if ENABLE(WEB_RTC)
String Internals::rtcNetworkInterfaceName() const
{
    RefPtr document = contextDocument();
    RefPtr rtcNetworkManager = document ? document->rtcNetworkManager() : nullptr;
    if (!rtcNetworkManager)
        return { };

    return rtcNetworkManager->interfaceNameForTesting();
}
#endif // ENABLE(WEB_RTC)

bool Internals::isHardwareVP9DecoderExpected()
{
#if PLATFORM(IOS_FAMILY_SIMULATOR)
    return false;
#elif PLATFORM(IOS_FAMILY)
    return true;
#elif PLATFORM(MAC) && CPU(ARM64)
    return true;
#else
    return false;
#endif
}

bool Internals::supportsAudioSession() const
{
#if USE(AUDIO_SESSION)
    return true;
#else
    return false;
#endif
}

auto Internals::audioSessionCategory() const -> AudioSessionCategory
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().category();
#else
    return AudioSessionCategory::None;
#endif
}

void Internals::systemAudioSessionCategory(DOMPromiseDeferred<IDLEnumeration<AudioSessionCategory>>&& promise)
{
#if USE(AUDIO_SESSION)
    AudioSession::singleton().systemCategoryForTesting()->whenSettled(RunLoop::mainSingleton(),
        [promise = WTF::move(promise)](auto&& result) mutable {
            if (!result) {
                promise.reject(Exception { ExceptionCode::InvalidStateError, "Could not read the system audio session category"_s });
                return;
            }
            promise.resolve(*result);
        });
#else
    promise.resolve(AudioSessionCategory::None);
#endif
}

void Internals::systemAudioSessionActivationCount(DOMPromiseDeferred<IDLUnsignedLongLong>&& promise)
{
#if USE(AUDIO_SESSION)
    AudioSession::singleton().systemActivationCountForTesting()->whenSettled(RunLoop::mainSingleton(),
        [promise = WTF::move(promise)](auto&& result) mutable {
            if (!result) {
                promise.reject(Exception { ExceptionCode::InvalidStateError, "Could not read the system audio session activation count"_s });
                return;
            }
            promise.resolve(*result);
        });
#else
    promise.resolve(0);
#endif
}

auto Internals::audioSessionMode() const -> AudioSessionMode
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().mode();
#else
    return AudioSessionMode::Default;
#endif
}

auto Internals::routeSharingPolicy() const -> RouteSharingPolicy
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().routeSharingPolicy();
#else
    return RouteSharingPolicy::Default;
#endif
}

#if ENABLE(VIDEO)
auto Internals::categoryAtMostRecentPlayback(HTMLMediaElement& element) const -> AudioSessionCategory
{
#if USE(AUDIO_SESSION)
    return element.categoryAtMostRecentPlayback();
#else
    UNUSED_PARAM(element);
    return AudioSessionCategory::None;
#endif
}

auto Internals::modeAtMostRecentPlayback(HTMLMediaElement& element) const -> AudioSessionMode
{
#if USE(AUDIO_SESSION)
    WTFLogAlways("Internals::modeAtMostRecentPlayback");
    return element.modeAtMostRecentPlayback();
#else
    UNUSED_PARAM(element);
    return AudioSessionMode::Default;
#endif
}
#endif

double Internals::preferredAudioBufferSize() const
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().preferredBufferSize();
#endif
    return 0;
}

double Internals::currentAudioBufferSize() const
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().bufferSize();
#endif
    return 0;
}


bool Internals::audioSessionActive() const
{
#if USE(AUDIO_SESSION)
    return AudioSession::singleton().isActive();
#endif
    return false;
}

void Internals::storeRegistrationsOnDisk(DOMPromiseDeferred<void>&& promise)
{
    if (!contextDocument())
        return;

    Ref connection = ServiceWorkerProvider::singleton().serviceWorkerConnection();
    connection->storeRegistrationsOnDiskForTesting([promise = WTF::move(promise)]() mutable {
        promise.resolve();
    });
}

void Internals::sendH2Ping(const String& url, DOMPromiseDeferred<IDLDouble>&& promise)
{
    RefPtr document = contextDocument();
    if (!document) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    RefPtr frame = document->frame();
    if (!frame) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }

    frame->loader().client().sendH2Ping(URL { url.impl() }, [promise = WTF::move(promise)](std::expected<Seconds, ResourceError>&& result) mutable {
        if (result.has_value())
            promise.resolve(result.value().value());
        else
            promise.reject(ExceptionCode::InvalidStateError);
    });
}

void Internals::clearCacheStorageMemoryRepresentation(DOMPromiseDeferred<void>&& promise)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    if (!m_cacheStorageConnection) {
        if (RefPtr page = document->page())
            m_cacheStorageConnection = page->cacheStorageProvider().createCacheStorageConnection();
        if (!m_cacheStorageConnection)
            return;
    }

    document->enqueueTaskWhenSettled(protect(m_cacheStorageConnection)->clearMemoryRepresentation(ClientOrigin { document->topOrigin().data(), document->securityOrigin().data() }), TaskSource::DOMManipulation, [promise = WTF::move(promise)] (auto&&) mutable {
        promise.resolve();
    });
}

void Internals::cacheStorageEngineRepresentation(DOMPromiseDeferred<IDLDOMString>&& promise)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    if (!m_cacheStorageConnection) {
        if (RefPtr page = document->page())
            m_cacheStorageConnection = page->cacheStorageProvider().createCacheStorageConnection();
        if (!m_cacheStorageConnection)
            return;
    }
    document->enqueueTaskWhenSettled(protect(m_cacheStorageConnection)->engineRepresentation(), TaskSource::DOMManipulation, [promise = WTF::move(promise)](auto&& result) mutable {
        if (!result) {
            promise.reject(Exception { ExceptionCode::InvalidStateError, "internal error"_s });
            return;
        }
        promise.resolve(WTF::move(result.value()));
    });
}

void Internals::updateQuotaBasedOnSpaceUsage()
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    if (!m_cacheStorageConnection) {
        if (RefPtr page = contextDocument()->page())
            m_cacheStorageConnection = page->cacheStorageProvider().createCacheStorageConnection();
        if (!m_cacheStorageConnection)
            return;
    }

    protect(m_cacheStorageConnection)->updateQuotaBasedOnSpaceUsage(ClientOrigin { document->topOrigin().data(), document->securityOrigin().data() });
}

void Internals::setConsoleMessageListener(RefPtr<StringCallback>&& listener)
{
    if (!contextDocument())
        return;

    if (RefPtr page = contextDocument()->page())
        page->setConsoleMessageListenerForTesting(WTF::move(listener));
}

void Internals::configureLoggingChannel(const String& channelName, bool enabled)
{
    if (auto* channel = getLogChannel(channelName)) {
        channel->state = enabled ? WTFLogChannelState::On : WTFLogChannelState::Off;
        channel->level = enabled ? WTFLogLevel::Info : WTFLogLevel::Error;
    }
}

void Internals::setResponseSizeWithPadding(FetchResponse& response, uint64_t size)
{
    response.setBodySizeWithPadding(size);
}

uint64_t Internals::responseSizeWithPadding(FetchResponse& response) const
{
    return response.bodySizeWithPadding();
}

const String& Internals::responseNetworkLoadMetricsProtocol(const FetchResponse& response)
{
    return response.networkLoadMetrics().protocol;
}

void Internals::hasServiceWorkerRegistration(const String& clientURL, HasRegistrationPromise&& promise)
{
    RefPtr contextDocument = this->contextDocument();
    if (!contextDocument)
        return;

    URL parsedURL = contextDocument->encodingParseURL(clientURL);

    return ServiceWorkerProvider::singleton().serviceWorkerConnection()->matchRegistration(SecurityOriginData { contextDocument->topOrigin().data() }, parsedURL, [promise = WTF::move(promise)](auto&& result) mutable {
        promise.resolve(!!result);
    });
}

void Internals::terminateServiceWorker(ServiceWorker& worker, DOMPromiseDeferred<void>&& promise)
{
    ServiceWorkerProvider::singleton().terminateWorkerForTesting(worker.identifier(), [promise = WTF::move(promise)]() mutable {
        promise.resolve();
    });
}

void Internals::whenServiceWorkerIsTerminated(ServiceWorker& worker, DOMPromiseDeferred<void>&& promise)
{
    return ServiceWorkerProvider::singleton().serviceWorkerConnection()->whenServiceWorkerIsTerminatedForTesting(worker.identifier(), [promise = WTF::move(promise)] mutable {
        promise.resolve();
    });
}

void Internals::numberOfWebSocketChannelsInNetworkProcess(DOMPromiseDeferred<IDLUnsignedLong>&& promise)
{
    RefPtr document = contextDocument();
    if (!document) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }
    RefPtr page = document->page();
    if (!page) {
        promise.reject(ExceptionCode::InvalidStateError);
        return;
    }
    page->socketProvider().countWebSocketChannelsForTesting([promise = WTF::move(promise)](unsigned count) mutable {
        promise.resolve(count);
    });
}

void Internals::terminateWebContentProcess()
{
    exit(0);
}

unsigned Internals::getpid() const
{
    return static_cast<unsigned>(getCurrentProcessID());
}

#if ENABLE(APPLE_PAY)
ExceptionOr<Ref<MockPaymentCoordinator>> Internals::mockPaymentCoordinator(Document& document)
{
    RefPtr page = document.page();
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    Ref mockPaymentCoordinator = downcast<MockPaymentCoordinator>(page->paymentCoordinator().client());
    return mockPaymentCoordinator;
}
#endif

Internals::ImageOverlayLine::~ImageOverlayLine() = default;
Internals::ImageOverlayText::~ImageOverlayText() = default;
Internals::ImageOverlayBlock::~ImageOverlayBlock() = default;
Internals::ImageOverlayDataDetector::~ImageOverlayDataDetector() = default;

#if ENABLE(IMAGE_ANALYSIS)

template<typename T>
NODELETE static FloatQuad getQuad(const T& overlayTextOrLine)
{
    return {
        FloatPoint(overlayTextOrLine.topLeft->x(), overlayTextOrLine.topLeft->y()),
        FloatPoint(overlayTextOrLine.topRight->x(), overlayTextOrLine.topRight->y()),
        FloatPoint(overlayTextOrLine.bottomRight->x(), overlayTextOrLine.bottomRight->y()),
        FloatPoint(overlayTextOrLine.bottomLeft->x(), overlayTextOrLine.bottomLeft->y()),
    };
}

static TextRecognitionLineData makeDataForLine(const Internals::ImageOverlayLine& line)
{
    return {
        getQuad<Internals::ImageOverlayLine>(line),
        line.children.map([](auto& textChild) -> TextRecognitionWordData {
            return { textChild.text, getQuad(textChild), textChild.hasLeadingWhitespace };
        }),
        line.hasTrailingNewline,
        line.isVertical
    };
}

void Internals::requestTextRecognition(Element& element, Ref<VoidCallback>&& callback)
{
    RefPtr page = contextDocument()->page();
    if (!page) {
        callback->invoke();
        return;
    }
    page->chrome().client().requestTextRecognition(element, { }, [callback = WTF::move(callback)] (auto&&) {
        callback->invoke();
    });
}

RefPtr<Element> Internals::textRecognitionCandidate() const
{
    if (RefPtr frame = protect(contextDocument())->frame())
        return frame->eventHandler().textRecognitionCandidateElement();

    return nullptr;
}

#endif // ENABLE(IMAGE_ANALYSIS)

void Internals::installImageOverlay(Element& element, Vector<ImageOverlayLine>&& lines, Vector<ImageOverlayBlock>&& blocks, Vector<ImageOverlayDataDetector>&& dataDetectors)
{
    if (!is<HTMLElement>(element))
        return;

#if ENABLE(IMAGE_ANALYSIS)
    // FIXME: Call argument uses a forward declared type 'VKCImageAnalysis *' for TextRecognitionResult::extractAttributedString() result.
    SUPPRESS_FORWARD_DECL_ARG ImageOverlay::updateWithTextRecognitionResult(downcast<HTMLElement>(element), TextRecognitionResult {
        lines.map([] (auto& line) -> TextRecognitionLineData {
            return makeDataForLine(line);
        })
#if ENABLE(DATA_DETECTION)
        , dataDetectors.map([](auto& dataDetector) -> TextRecognitionDataDetector {
            return { fakeDataDetectorResultForTesting(), { getQuad(dataDetector) } };
        })
#endif // ENABLE(DATA_DETECTION)
        , blocks.map([] (auto& block) {
            return TextRecognitionBlockData { block.text, getQuad(block) };
        })
        , TextRecognitionResult::extractAttributedString(fakeImageAnalysisResultForTesting(lines).get())
    });
#else
    UNUSED_PARAM(blocks);
    UNUSED_PARAM(dataDetectors);
    UNUSED_PARAM(lines);
#endif
}

bool Internals::hasActiveDataDetectorHighlight() const
{
#if ENABLE(DATA_DETECTION) && ENABLE(IMAGE_ANALYSIS)
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return false;
    if (auto* controller = document->page()->imageOverlayControllerIfExists())
        return controller->hasActiveDataDetectorHighlightForTesting();
#endif
    return false;
}

bool Internals::isSystemPreviewLink(Element& element) const
{
#if USE(SYSTEM_PREVIEW)
    auto* anchor = dynamicDowncast<HTMLAnchorElement>(element);
    return anchor && anchor->isSystemPreviewLink();
#else
    UNUSED_PARAM(element);
    return false;
#endif
}

bool Internals::isSystemPreviewImage(Element& element) const
{
#if USE(SYSTEM_PREVIEW)
    if (auto* image = dynamicDowncast<HTMLImageElement>(element))
        return image->isSystemPreviewImage();
    if (auto* picture = dynamicDowncast<HTMLPictureElement>(element))
        return picture->isSystemPreviewImage();
    return false;
#else
    UNUSED_PARAM(element);
    return false;
#endif
}

bool Internals::usingAppleInternalSDK() const
{
#if USE(APPLE_INTERNAL_SDK)
    return true;
#else
    return false;
#endif
}

bool Internals::usingGStreamer() const
{
#if USE(GSTREAMER)
    return true;
#else
    return false;
#endif
}

void Internals::setCaptureExtraNetworkLoadMetricsEnabled(bool value)
{
    platformStrategies()->loaderStrategy()->setCaptureExtraNetworkLoadMetricsEnabled(value);
}

String Internals::ongoingLoadsDescriptions() const
{
    StringBuilder builder;
    builder.append('[');
    bool isStarting = true;
    for (auto& identifier : platformStrategies()->loaderStrategy()->ongoingLoads()) {
        if (isStarting)
            isStarting = false;
        else
            builder.append(',');

        builder.append('[');

        for (auto& info : platformStrategies()->loaderStrategy()->intermediateLoadInformationFromResourceLoadIdentifier(identifier))
            builder.append('[', (int)info.type, ",\""_s, info.request.url().string(), "\",\""_s, info.request.httpMethod(), "\","_s, info.response.httpStatusCode(), ']');

        builder.append(']');
    }
    builder.append(']');
    return builder.toString();
}

void Internals::reloadWithoutContentExtensions()
{
    if (RefPtr frame = this->frame())
        frame->loader().reload(ReloadOption::DisableContentBlockers);
}

void Internals::disableContentExtensionsChecks()
{
    RefPtr frame = this->frame();
    RefPtr loader = frame ? frame->loader().documentLoader() : nullptr;
    if (loader)
        loader->setContentExtensionEnablement({ ContentExtensionDefaultEnablement::Disabled, { } });
}

size_t Internals::pluginCount()
{
    if (!contextDocument() || !contextDocument()->page())
        return 0;

    return protect(protect(contextDocument()->page())->pluginData())->webVisiblePlugins().size();
}

static std::optional<ScrollPosition> scrollPositionForPlugin(Element& element)
{
    auto* pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (RefPtr pluginViewBase = pluginElement ? pluginElement->pluginWidget() : nullptr)
        return pluginViewBase->scrollPositionForTesting();
    return std::nullopt;
}

ExceptionOr<unsigned> Internals::pluginScrollPositionX(Element& element)
{
    if (std::optional scrollPosition = scrollPositionForPlugin(element))
        return scrollPosition->x();
    return Exception { ExceptionCode::InvalidAccessError };
}

ExceptionOr<unsigned> Internals::pluginScrollPositionY(Element& element)
{
    if (std::optional scrollPosition = scrollPositionForPlugin(element))
        return scrollPosition->y();
    return Exception { ExceptionCode::InvalidAccessError };
}

void Internals::notifyResourceLoadObserver()
{
    ResourceLoadObserver::singleton().updateCentralStatisticsStore([] { });
}

unsigned Internals::primaryScreenDisplayID()
{
#if PLATFORM(COCOA)
    return PlatformScreen::singleton()->primaryScreenDisplayID();
#else
    return 0;
#endif
}

bool Internals::capsLockIsOn()
{
    return WebCore::PlatformKeyboardEvent::currentCapsLockState();
}

auto Internals::parseHEVCCodecParameters(StringView string) -> std::optional<HEVCParameterSet>
{
    return WebCore::parseHEVCCodecParameters(string);
}

String Internals::createHEVCCodecParametersString(const HEVCParameterSet& parameters)
{
    return WebCore::createHEVCCodecParametersString(parameters);
}

auto Internals::parseDoViCodecParameters(StringView string) -> std::optional<DoViParameterSet>
{
    auto parseResult = WebCore::parseDoViCodecParameters(string);
    if (!parseResult)
        return std::nullopt;
    DoViParameterSet convertedResult;
    switch (parseResult->codec) {
    case DoViParameters::Codec::AVC1:
        convertedResult.codecName = "avc1"_s;
        break;
    case DoViParameters::Codec::AVC3:
        convertedResult.codecName = "avc3"_s;
        break;
    case DoViParameters::Codec::HEV1:
        convertedResult.codecName = "hev1"_s;
        break;
    case DoViParameters::Codec::HVC1:
        convertedResult.codecName = "hvc1"_s;
        break;
    }
    convertedResult.bitstreamProfileID = parseResult->bitstreamProfileID;
    convertedResult.bitstreamLevelID = parseResult->bitstreamLevelID;
    return convertedResult;
}

String Internals::createDoViCodecParametersString(const DoViParameterSet& parameterSet)
{
    DoViParameters::Codec codec;
    if (parameterSet.codecName == "avc1"_s)
        codec = DoViParameters::Codec::AVC1;
    else if (parameterSet.codecName == "avc3"_s)
        codec = DoViParameters::Codec::AVC3;
    else if (parameterSet.codecName == "hev1"_s)
        codec = DoViParameters::Codec::HEV1;
    else if (parameterSet.codecName == "hvc1"_s)
        codec = DoViParameters::Codec::HVC1;
    else
        return emptyString();

    return WebCore::createDoViCodecParametersString({ codec, parameterSet.bitstreamProfileID, parameterSet.bitstreamLevelID });
}

std::optional<VPCodecConfigurationRecord> Internals::parseVPCodecParameters(StringView string)
{
    return WebCore::parseVPCodecParameters(string);
}

std::optional<AV1CodecConfigurationRecord> Internals::parseAV1CodecParameters(const String& parameters)
{
    return WebCore::parseAV1CodecParameters(parameters);
}

String Internals::createAV1CodecParametersString(const AV1CodecConfigurationRecord& configuration)
{
    return WebCore::createAV1CodecParametersString(configuration);
}

bool Internals::validateAV1PerLevelConstraints(const String& parameters, VideoConfiguration&& configuration)
{
    if (auto record = WebCore::parseAV1CodecParameters(parameters))
        return WebCore::validateAV1PerLevelConstraints(*record, toPlatform(WTF::move(configuration)));
    return false;
}

bool Internals::validateAV1ConfigurationRecord(const String& parameters)
{
    if (auto record = WebCore::parseAV1CodecParameters(parameters))
        return WebCore::validateAV1ConfigurationRecord(*record);
    return false;
}

void Internals::setCookie(CookieData&& cookieData)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->cookieJar().setRawCookie(*document, document->cookieURL(), CookieData::toCookie(WTF::move(cookieData)), ShouldPartitionCookie::No);
}

void Internals::deleteCookie(const String& cookieName)
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    page->cookieJar().deleteCookie(*document, document->cookieURL(), cookieName, [] { });
}

auto Internals::getCookies() const -> Vector<CookieData>
{
    RefPtr document = contextDocument();
    if (!document)
        return { };

    RefPtr page = document->page();
    if (!page)
        return { };

    Vector<Cookie> cookies;
    page->cookieJar().getRawCookies(*document, document->cookieURL(), cookies);
    return WTF::map(cookies, [](auto& cookie) {
        return CookieData::fromCookie(cookie);
    });
}

static Internals::WebDriverCookieData createWebDriverCookieData(Cookie cookie)
{
    Internals::WebDriverCookieData data;
    data.name = cookie.name;
    data.value = cookie.value;
    data.path = cookie.path;
    data.domain = cookie.domain;
    data.secure = cookie.secure;
    data.httpOnly = cookie.httpOnly;
    data.expiry = cookie.expires ? std::make_optional(*cookie.expires / 1000) : std::nullopt;

    // Due to how CFNetwork handles host-only cookies, we may need to prepend a '.' to the domain when
    // setting a cookie (see CookieStore::set). So we must strip this '.' when returning the cookie.
    if (data.domain.startsWith('.'))
        data.domain = data.domain.substring(1, data.domain.length() - 1);

    switch (cookie.sameSite) {
    case Cookie::SameSitePolicy::Strict:
        data.sameSite = "Strict"_s;
        break;
    case Cookie::SameSitePolicy::Lax:
        data.sameSite = "Lax"_s;
        break;
    case Cookie::SameSitePolicy::None:
        data.sameSite = "None"_s;
        break;
    }

    return data;
}

auto Internals::webDriverGetCookies(Document& document) const -> Vector<WebDriverCookieData>
{
    RefPtr page = document.page();
    if (!page)
        return { };

    Vector<Cookie> cookies;
    page->cookieJar().getRawCookies(document, document.cookieURL(), cookies);
    return WTF::map(cookies, [](auto& cookie) {
        return createWebDriverCookieData(cookie);
    });
}

void Internals::setAlwaysAllowLocalWebarchive(bool alwaysAllowLocalWebarchive)
{
    RefPtr localFrame = frame();
    if (!localFrame)
        return;
    localFrame->loader().setAlwaysAllowLocalWebarchive(alwaysAllowLocalWebarchive);
}

void Internals::processWillSuspend()
{
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (RefPtr manager = sessionManager())
        manager->processWillSuspend();
#endif
}

void Internals::processDidResume()
{
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (RefPtr manager = sessionManager())
        manager->processDidResume();
#endif
}

void Internals::testDictionaryLogging()
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    RefPtr page = document->page();
    if (!page)
        return;

    DiagnosticLoggingClient::ValueDictionary dictionary;
    dictionary.set("stringKey"_s, String("stringValue"_s));
    dictionary.set("uint64Key"_s, std::numeric_limits<uint64_t>::max());
    dictionary.set("int64Key"_s, std::numeric_limits<int64_t>::min());
    dictionary.set("boolKey"_s, true);
    dictionary.set("doubleKey"_s, 2.7182818284590452353602874);

    protect(page->diagnosticLoggingClient())->logDiagnosticMessageWithValueDictionary("testMessage"_s, "testDescription"_s, dictionary, ShouldSample::No);
}

void Internals::setMaximumIntervalForUserGestureForwardingForFetch(double interval)
{
    UserGestureToken::setMaximumIntervalForUserGestureForwardingForFetchForTesting(Seconds(interval));
}

void Internals::setTransientActivationDuration(double seconds)
{
    LocalDOMWindow::overrideTransientActivationDurationForTesting(Seconds { seconds });
}

void Internals::setIsPlayingToAutomotiveHeadUnit(bool isPlaying)
{
#if ENABLE(VIDEO) || ENABLE(WEB_AUDIO)
    if (RefPtr manager = sessionManager())
        manager->setIsPlayingToAutomotiveHeadUnit(isPlaying);
#else
    UNUSED_PARAM(isPlaying);
#endif
}

String Internals::highlightPseudoElementColor(const AtomString& highlightName, Element& element)
{
    Ref document = element.document();
    document->updateStyleIfNeeded();

    Ref styleResolver = document->styleScope().resolver();
    CheckedPtr parentStyle = element.computedStyle();
    if (!parentStyle)
        return { };

    auto resolvedStyle = styleResolver->styleForPseudoElement(element, { PseudoElementType::Highlight, highlightName }, { parentStyle.get() });
    if (!resolvedStyle)
        return { };

    return serializationForCSS(resolvedStyle->style->color());
}

Internals::TextIndicatorInfo Internals::textIndicatorForRange(const Range& range, TextIndicatorOptions options)
{
    auto indicator = TextIndicator::createWithRange(makeSimpleRange(range), options.coreOptions(), TextIndicatorPresentationTransition::None);
    auto data = indicator->data();
    return {
        DOMRect::create(data.textBoundingRectInRootViewCoordinates),
        DOMRectList::create(data.textRectsInBoundingRectCoordinates)
    };
}

void Internals::addPrefetchLoadEventListener(HTMLLinkElement& link, RefPtr<EventListener>&& listener)
{
    if (link.document().settings().linkPrefetchEnabled() && equalLettersIgnoringASCIICase(link.rel(), "prefetch"_s)) {
        link.allowPrefetchLoadAndErrorForTesting();
        link.addEventListener(eventNames().loadEvent, listener.releaseNonNull());
    }
}

#if ENABLE(WEB_AUTHN)
void Internals::setMockWebAuthenticationConfiguration(const MockWebAuthenticationConfiguration& configuration)
{
    RefPtr document = contextDocument();
    if (!document)
        return;
    RefPtr page = document->page();
    if (!page)
        return;
    page->chrome().client().setMockWebAuthenticationConfiguration(configuration);
}
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
void Internals::setMockPhoneNumberPossessionConfiguration(const MockPhoneNumberPossessionConfiguration& configuration)
{
    RefPtr document = contextDocument();
    if (!document)
        return;
    RefPtr page = document->page();
    if (!page)
        return;
    page->phoneNumberPossessionCoordinator().setMockConfigurationForTesting(configuration);
}
#endif

void Internals::setMaxCanvasArea(unsigned size)
{
    CanvasBase::setMaxCanvasAreaForTesting(size);
}

int Internals::processIdentifier() const
{
    return getCurrentProcessID();
}

Ref<InternalsMapLike> Internals::createInternalsMapLike()
{
    return InternalsMapLike::create();
}

Ref<InternalsSetLike> Internals::createInternalsSetLike()
{
    return InternalsSetLike::create();
}

bool Internals::hasSandboxMachLookupAccessToGlobalName(const String& process, const String& service)
{
#if PLATFORM(COCOA)
    pid_t pid;
    if (process == "com.apple.WebKit.WebContent"_s)
        pid = getpid();
    else
        RELEASE_ASSERT_NOT_REACHED();

    return !sandboxCheck(pid, "mach-lookup", static_cast<enum sandbox_filter_type>(SANDBOX_FILTER_GLOBAL_NAME | SANDBOX_CHECK_NO_REPORT), makeUTF8CString(service));
#else
    UNUSED_PARAM(process);
    UNUSED_PARAM(service);
    return false;
#endif
}

bool Internals::hasSandboxMachLookupAccessToXPCServiceName(const String& process, const String& service)
{
#if PLATFORM(COCOA)
    pid_t pid;
    if (process == "com.apple.WebKit.WebContent"_s)
        pid = getpid();
    else
        RELEASE_ASSERT_NOT_REACHED();

    return !sandboxCheck(pid, "mach-lookup", static_cast<enum sandbox_filter_type>(SANDBOX_FILTER_XPC_SERVICE_NAME | SANDBOX_CHECK_NO_REPORT), makeUTF8CString(service));
#else
    UNUSED_PARAM(process);
    UNUSED_PARAM(service);
    return false;
#endif
}

bool Internals::hasSandboxUnixSyscallAccess(const String& process, unsigned syscall) const
{
#if PLATFORM(COCOA)
    RELEASE_ASSERT(process == "com.apple.WebKit.WebContent"_s);
    auto pid = getpid();
    return !sandbox_check(pid, "syscall-unix", static_cast<enum sandbox_filter_type>(SANDBOX_FILTER_SYSCALL_NUMBER | SANDBOX_CHECK_NO_REPORT), syscall);
#else
    UNUSED_PARAM(process);
    UNUSED_PARAM(syscall);
    return false;
#endif
}

String Internals::windowLocationHost(DOMWindow& window)
{
    return protect(window.location())->host();
}

void Internals::setNavigationRateLimiterParameters(DOMWindow& window, unsigned maxNavigations, double windowDurationSeconds)
{
    if (RefPtr localWindow = dynamicDowncast<LocalDOMWindow>(window))
        localWindow->navigation().rateLimiterForTesting().setParametersForTesting(maxNavigations, Seconds(windowDurationSeconds));
}

void Internals::resetNavigationRateLimiter(DOMWindow& window)
{
    if (RefPtr localWindow = dynamicDowncast<LocalDOMWindow>(window))
        localWindow->navigation().rateLimiterForTesting().resetForTesting();
}

#if ENABLE(GEOLOCATION)
Internals::ReceivedGeolocationPosition Internals::lastReceivedGeolocationPosition()
{
    RefPtr page = contextDocument() ? contextDocument()->page() : nullptr;
    if (!page)
        return { };
    CheckedPtr controller = GeolocationController::from(page.get());
    if (!controller)
        return { };
    auto position = controller->lastPosition();
    if (!position)
        return { };
    return { true, position->latitude, position->longitude, position->accuracy, position->altitude, position->altitudeAccuracy, position->heading, position->speed, position->floorLevel };
}
#endif

ExceptionOr<String> Internals::systemColorForCSSValue(const String& cssValue, bool useDarkModeAppearance, bool useElevatedUserInterfaceLevel)
{
    CSSValueID id = cssValueKeywordID(cssValue);
    if (!CSS::isSystemColorKeyword(id))
        return Exception { ExceptionCode::InvalidAccessError };

    OptionSet<StyleColorOptions> options;
    if (useDarkModeAppearance)
        options.add(StyleColorOptions::UseDarkAppearance);
    if (useElevatedUserInterfaceLevel)
        options.add(StyleColorOptions::UseElevatedUserInterfaceLevel);
    
    return serializationForCSS(RenderTheme::singleton().systemColor(id, options));
}

bool Internals::systemHasBattery() const
{
#if PLATFORM(COCOA)
    return WebCore::systemHasBattery();
#else
    return false;
#endif
}

void Internals::setSystemHasBatteryForTesting(bool hasBattery)
{
#if PLATFORM(COCOA)
    SystemBatteryStatusTestingOverrides::singleton().setHasBattery(hasBattery);
#else
    UNUSED_PARAM(hasBattery);
#endif
}

void Internals::setSystemHasACForTesting(bool hasAC)
{
#if PLATFORM(MAC)
    SystemBatteryStatusTestingOverrides::singleton().setHasAC(hasAC);
#else
    UNUSED_PARAM(hasAC);
#endif
}

void Internals::setHardwareVP9DecoderDisabledForTesting(bool disabled)
{
#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().setHardwareDecoderDisabled(disabled);
#else
    UNUSED_PARAM(disabled);
#endif
}

void Internals::setVP9DecoderDisabledForTesting(bool disabled)
{
#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().setVP9DecoderDisabled(disabled);
#else
    UNUSED_PARAM(disabled);
#endif
}

void Internals::setVP9ScreenSizeAndScaleForTesting(double width, double height, double scale)
{
#if ENABLE(VP9) && PLATFORM(COCOA)
    VP9TestingOverrides::singleton().setVP9ScreenSizeAndScale(ScreenDataOverrides { width, height, scale });
#else
    UNUSED_PARAM(width);
    UNUSED_PARAM(height);
    UNUSED_PARAM(scale);
#endif
}

int Internals::readPreferenceInteger(const String& domain, const String& key)
{
#if PLATFORM(COCOA)
    Boolean keyExistsAndHasValidFormat = false;
    return CFPreferencesGetAppIntegerValue(key.createCFString().get(), domain.createCFString().get(), &keyExistsAndHasValidFormat);
#else
    UNUSED_PARAM(domain);
    UNUSED_PARAM(key);
    return -1;
#endif
}

#if !PLATFORM(COCOA)
String Internals::encodedPreferenceValue(const String&, const String&)
{
    return emptyString();
}

void Internals::setPresentationIntentHTMLInterchangeEnabled(bool)
{
}

bool Internals::isRemoteUIAppForAccessibility()
{
    return false;
}

bool Internals::isIOKitAvailable()
{
    return false;
}

bool Internals::hasSandboxIOKitOpenAccessToClass(const String& process, const String& ioKitClass)
{
    UNUSED_PARAM(process);
    UNUSED_PARAM(ioKitClass);
    return false;
}
#endif

#if ENABLE(APP_HIGHLIGHTS)
Vector<String> Internals::appHighlightContextMenuItemTitles() const
{
    return {{
        contextMenuItemTagAddHighlightToCurrentQuickNote(),
        contextMenuItemTagAddHighlightToNewQuickNote(),
    }};
}

unsigned Internals::numberOfAppHighlights()
{
    RefPtr document = contextDocument();
    if (!document)
        return 0;
    auto appHighlightRegistry = document->appHighlightRegistryIfExists();
    if (!appHighlightRegistry)
        return 0;
    unsigned numHighlights = 0;
    for (auto& highlight : appHighlightRegistry->map())
        numHighlights += highlight.value->highlightRanges().size();
    return numHighlights;
}

bool Internals::appHighlightsVisible()
{
    RefPtr document = contextDocument();
    return document && protect(document->appHighlightRegistry())->highlightsVisibility() == HighlightVisibility::Visible;
}
#endif

Vector<Ref<AbstractRange>> Internals::textExtractionHighlightRanges() const
{
    RefPtr document = contextDocument();
    if (!document)
        return { };

    RefPtr registry = document->textExtractionHighlightRegistryIfExists();
    if (!registry)
        return { };

    return flatMap(copyToVector(registry->map().values()), [](auto&& highlight) {
        return highlight->highlightRanges().map([](auto& range) {
            return Ref { range->range() };
        });
    });
}

bool Internals::supportsPictureInPicture()
{
    return WebCore::supportsPictureInPicture();
}

String Internals::focusRingColor()
{
    return serializationForCSS(RenderTheme::singleton().focusRingColor(StyleColorOptions::UseSystemAppearance));
}

String Internals::autocorrectionReplacementMarkerColor(Node& textNode)
{
    protect(textNode.document())->updateLayout(LayoutOptions::IgnorePendingStylesheets);
    CheckedPtr renderer = dynamicDowncast<RenderText>(textNode.renderer());
    if (!renderer)
        return { };
    return serializationForCSS(RenderTheme::singleton().documentMarkerLineColor(*renderer, DocumentMarkerLineStyleMode::AutocorrectionReplacement));
}

double Internals::switchAnimationVisuallyOnDuration() const
{
    return RenderTheme::singleton().switchAnimationVisuallyOnDuration().seconds();
}

ExceptionOr<unsigned> Internals::createSleepDisabler(const String& reason, bool display)
{
    RefPtr document = contextDocument();
    if (!document || !document->pageID())
        return Exception { ExceptionCode::InvalidAccessError };

    static unsigned lastUsedIdentifier = 0;
    auto sleepDisabler = makeUnique<WebCore::SleepDisabler>(reason, display ? PAL::SleepDisabler::Type::Display : PAL::SleepDisabler::Type::System, *document->pageID());
    m_sleepDisablers.add(++lastUsedIdentifier, WTF::move(sleepDisabler));
    return lastUsedIdentifier;
}

bool Internals::destroySleepDisabler(unsigned identifier)
{
    return m_sleepDisablers.remove(identifier);
}

#if ENABLE(WEBXR)

ExceptionOr<Ref<WebXRTest>> Internals::xrTest()
{
    RefPtr document = contextDocument();
    if (!document || !document->window() || !document->settings().webXREnabled())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!m_xrTest) {
        RefPtr navigator = document->window()->optionalNavigator();
        if (!navigator)
            return Exception { ExceptionCode::InvalidAccessError };

        lazyInitialize(m_xrTest, WebXRTest::create(NavigatorWebXR::xr(*navigator)));
    }
    return Ref<WebXRTest> { *m_xrTest };
}

#endif

#if ENABLE(ENCRYPTED_MEDIA)
unsigned Internals::mediaKeysInternalInstanceObjectRefCount(const MediaKeys& mediaKeys) const
{
    return mediaKeys.internalInstanceObjectRefCount();
}

unsigned Internals::mediaKeySessionInternalInstanceSessionObjectRefCount(const MediaKeySession& mediaKeySession) const
{
    return mediaKeySession.internalInstanceSessionObjectRefCount();
}
#endif

void Internals::setContentSizeCategory(Internals::ContentSizeCategory category)
{
#if PLATFORM(IOS) || PLATFORM(VISION)
    CFStringRef ctCategory = nil;
    switch (category) {
    case Internals::ContentSizeCategory::L:
        ctCategory = PAL::kCTFontContentSizeCategoryL;
        break;
    case Internals::ContentSizeCategory::XXXL:
        ctCategory = kCTFontContentSizeCategoryXXXL;
        break;
    }
    if (WebCore::setContentSizeCategory(ctCategory))
        Page::invalidateAllFontCaches();
    else
        Page::updateStyleForAllPagesAfterGlobalChangeInEnvironment();
#else
    UNUSED_PARAM(category);
#endif
}

void Internals::setTextScaleFactor(float textScaleFactor)
{
#if HAVE(TEXT_SCALE_FACTOR)
    WebCore::setTextScaleFactor(textScaleFactor);
    Page::updateStyleForAllPagesAfterGlobalChangeInEnvironment();
#else
    UNUSED_PARAM(textScaleFactor);
#endif
}

#if ENABLE(TELEPHONE_NUMBER_DETECTION)
unsigned Internals::telephoneNumberRangesChangedCount() const
{
#if PLATFORM(MAC)
    if (RefPtr document = contextDocument()) {
        if (RefPtr page = document->page())
            return page->servicesOverlayController().telephoneNumberRangesChangedCountForTesting();
    }
#endif
    return 0;
}
#endif

#if ENABLE(SERVICE_CONTROLS)
void Internals::setHasRelevantSelectionServicesForTesting(bool hasServices)
{
    if (RefPtr document = contextDocument()) {
        if (RefPtr page = document->page())
            page->servicesOverlayController().setHasRelevantSelectionServicesForTesting(hasServices);
    }
}
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
#if ENABLE(SERVICE_CONTROLS)
bool Internals::hasImageControls(const HTMLImageElement& element) const
{
    return ImageControlsMac::hasImageControls(element);
}
#endif // ENABLE(SERVICE_CONTROLS)

String Internals::attachmentElementShadowUserAgentStyleSheet() const
{
    return HTMLAttachmentElement::shadowUserAgentStyleSheetText();
}
#endif // ENABLE(ATTACHMENT_ELEMENT)

#if ENABLE(MEDIA_SESSION)
ExceptionOr<double> Internals::currentMediaSessionPosition(const MediaSession& session)
{
    if (auto currentPosition = session.currentPosition())
        return *currentPosition;
    return Exception { ExceptionCode::InvalidStateError };
}

ExceptionOr<void> Internals::sendMediaSessionAction(MediaSession& session, const MediaSessionActionDetails& actionDetails)
{
    if (session.callActionHandler(actionDetails))
        return { };

    return Exception { ExceptionCode::InvalidStateError };
}

#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
std::optional<CallToActionLabel> Internals::mediaSessionCallToActionLabel(const MediaSession& session)
{
    if (!session.hasActionHandler(MediaSessionAction::CallToAction))
        return std::nullopt;
    return session.callToActionLabel();
}
#endif

#if ENABLE(WEB_CODECS)
void Internals::loadArtworkImage(String&& url, ArtworkImagePromise&& promise)
{
    if (!contextDocument()) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "No document."_s });
        return;
    }
    if (m_artworkImagePromise) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "Another download is currently pending."_s });
        return;
    }
    m_artworkImagePromise = makeUnique<ArtworkImagePromise>(WTF::move(promise));
    Ref document = *contextDocument();
    auto rendition = ImageRenditionOptions::forDocument(document, document->parseURL(url));
    m_artworkLoader = ArtworkImageLoader::create(document, url, [weakThis = WeakPtr { *this }, rendition = WTF::move(rendition)](Image* image) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        RefPtr document = protectedThis->contextDocument();
        if (!document)
            return;

        auto promise = std::exchange(protectedThis->m_artworkImagePromise, { });
        RefPtr nativeImage = image ? image->nativeImage(ImageDrawDescriptor { MediaSessionArtworkSizing { }.resolve(image->naturalDimensions(rendition)), rendition }) : nullptr;
        if (!nativeImage) {
            promise->reject(Exception { ExceptionCode::InvalidAccessError, "No image retrieved."_s });
            return;
        }
        promise->settle(WebCodecsVideoFrame::create(*document, *nativeImage, { }));
    });
    protect(m_artworkLoader)->requestImageResource();
}
#endif

ExceptionOr<Vector<String>> Internals::platformSupportedCommands() const
{
    RefPtr manager = sessionManager();
    if (!manager || !contextDocument())
        return Exception { ExceptionCode::InvalidAccessError };

    auto commands = manager->supportedCommands();
    Vector<String> commandStrings;
    for (auto command : commands)
        commandStrings.append(convertEnumerationToString(command));

    return commandStrings;
}

#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
ExceptionOr<void> Internals::registerMockMediaSessionCoordinator(ScriptExecutionContext& context, Ref<StringCallback>&& listener)
{
    if (m_mockMediaSessionCoordinator)
        return { };

    RefPtr document = contextDocument();
    if (!document || !document->window())
        return Exception { ExceptionCode::InvalidAccessError };

    if (!document->settings().mediaSessionCoordinatorEnabled())
        return Exception { ExceptionCode::InvalidAccessError };

    Ref session = NavigatorMediaSession::mediaSession(protect(protect(document->window())->navigator()));
    auto mock = MockMediaSessionCoordinator::create(context, WTF::move(listener));
    lazyInitialize(m_mockMediaSessionCoordinator, mock.copyRef());
    session->coordinator().setMediaSessionCoordinatorPrivate(WTF::move(mock));

    return { };
}

ExceptionOr<void> Internals::setMockMediaSessionCoordinatorCommandsShouldFail(bool shouldFail)
{
    if (!m_mockMediaSessionCoordinator)
        return Exception { ExceptionCode::InvalidStateError };

    m_mockMediaSessionCoordinator->setCommandsShouldFail(shouldFail);
    return { };
}
#endif // ENABLE(MEDIA_SESSION)

constexpr ASCIILiteral string(std::partial_ordering ordering)
{
    if (is_lt(ordering))
        return "less"_s;
    if (is_gt(ordering))
        return "greater"_s;
    if (is_eq(ordering))
        return "equivalent"_s;
    return "unordered"_s;
}

NODELETE constexpr TreeType convertType(Internals::TreeType type)
{
    switch (type) {
    case Internals::Tree:
        return Tree;
    case Internals::ShadowIncludingTree:
        return ShadowIncludingTree;
    case Internals::ComposedTree:
        return ComposedTree;
    case Internals::ComposedTreeIncludingPseudoElements:
        return ComposedTreeIncludingPseudoElements;
    }
    ASSERT_NOT_REACHED();
    return Tree;
}

String Internals::treeOrder(Node& a, Node& b, TreeType type)
{
    return string(treeOrderForTesting(convertType(type), a, b));
}

String Internals::treeOrderBoundaryPoints(Node& containerA, unsigned offsetA, Node& containerB, unsigned offsetB, TreeType type)
{
    return string(treeOrderForTesting(convertType(type), BoundaryPoint( containerA, offsetA ), BoundaryPoint(containerB, offsetB)));
}

bool Internals::rangeContainsNode(const AbstractRange& range, Node& node, TreeType type)
{
    return contains(convertType(type), makeSimpleRange(range), node);
}

bool Internals::rangeContainsBoundaryPoint(const AbstractRange& range, Node& container, unsigned offset, TreeType type)
{
    return contains(convertType(type), makeSimpleRange(range), { container, offset });
}

bool Internals::rangeContainsRange(const AbstractRange& outerRange, const AbstractRange& innerRange, TreeType type)
{
    return contains(convertType(type), makeSimpleRange(outerRange), makeSimpleRange(innerRange));
}

bool Internals::rangeIntersectsNode(const AbstractRange& range, Node& node, TreeType type)
{
    return intersectsForTesting(convertType(type), makeSimpleRange(range), node);
}

bool Internals::rangeIntersectsRange(const AbstractRange& a, const AbstractRange& b, TreeType type)
{
    return intersectsForTesting(convertType(type), makeSimpleRange(a), makeSimpleRange(b));
}

String Internals::dumpStyleResolvers()
{
    RefPtr document = contextDocument();
    if (!document || !document->window())
        return { };

    document->updateStyleIfNeeded();

    unsigned currentIdentifier = 0;
    HashMap<Style::Resolver*, unsigned> resolverIdentifiers;

    StringBuilder result;

    auto dumpResolver = [&](ASCIILiteral name, Style::Resolver& resolver) {
        auto identifier = resolverIdentifiers.ensure(&resolver, [&] {
            return currentIdentifier++;
        }).iterator->value;

        result.append('(', name, ' ', "(identifier="_s, identifier, ") (author rule count="_s,
            resolver.ruleSets().authorStyle().ruleCount(), "))\n"_s);
    };

    dumpResolver("document resolver"_s, protect(document->styleScope().resolver()));

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    for (Ref shadowRoot : document->inDocumentShadowRoots()) {
        auto name = shadowRoot->mode() == ShadowRootMode::UserAgent ? "shadow root resolver (user agent)"_s : "shadow root resolver (author)"_s;
        dumpResolver(name, protect(protect(const_cast<ShadowRoot&>(shadowRoot.get()).styleScope())->resolver()));
    }

    return result.toString();
}

ExceptionOr<void> Internals::setDocumentAutoplayPolicy(Document& document, Internals::AutoplayPolicy policy)
{
    static_assert(static_cast<uint8_t>(WebCore::AutoplayPolicy::Default) == static_cast<uint8_t>(Internals::AutoplayPolicy::Default), "Internals::Default != WebCore::Default");
    static_assert(static_cast<uint8_t>(WebCore::AutoplayPolicy::Allow) == static_cast<uint8_t>(Internals::AutoplayPolicy::Allow), "Internals::Allow != WebCore::Allow");
    static_assert(static_cast<uint8_t>(WebCore::AutoplayPolicy::AllowWithoutSound) == static_cast<uint8_t>(Internals::AutoplayPolicy::AllowWithoutSound), "Internals::AllowWithoutSound != WebCore::AllowWithoutSound");
    static_assert(static_cast<uint8_t>(WebCore::AutoplayPolicy::Deny) == static_cast<uint8_t>(Internals::AutoplayPolicy::Deny), "Internals::Deny != WebCore::Deny");

    RefPtr loader = document.loader();
    if (!loader)
        return Exception { ExceptionCode::InvalidStateError };

    loader->setAutoplayPolicy(static_cast<WebCore::AutoplayPolicy>(policy));

    return { };
}

void Internals::retainTextIteratorForDocumentContent()
{
    RefPtr document = contextDocument();
    if (!document)
        return;

    auto range = makeRangeSelectingNodeContents(*document);
    m_textIterator = makeUnique<TextIterator>(range);
}

RefPtr<PushSubscription> Internals::createPushSubscription(const String& endpoint, std::optional<EpochTimeStamp> expirationTime, const ArrayBuffer& serverVAPIDPublicKey, const ArrayBuffer& clientECDHPublicKey, const ArrayBuffer& auth)
{
    return PushSubscription::create(PushSubscriptionData { std::nullopt, { endpoint }, expirationTime, serverVAPIDPublicKey.toVector(), clientECDHPublicKey.toVector(), auth.toVector() });
}

bool Internals::hasSleepDisabler() const
{
    RefPtr document = contextDocument();
    return document && document->hasSleepDisabler();
}

void Internals::acceptTypedArrays(Int32Array&)
{
    // Do nothing.
}

Internals::SelectorFilterHashCounts Internals::selectorFilterHashCounts(const String& selector)
{
    auto selectorList = CSSSelectorParser::parseSelectorList(selector, CSSParserContext(*protect(contextDocument())));
    if (!selectorList)
        return { };

    auto hashes = SelectorFilter::collectHashesForTesting(selectorList->first());

    return { hashes.ids.size(), hashes.classes.size(), hashes.tags.size(), hashes.attributes.size() };
}

// This produces statistics for every JS wrapper (including duplicate JS wrappers for the same dom node).
JSC::JSValue Internals::dumpJSNodeStatistics()
{
    RefPtr document = contextDocument();
    if (!document)
        return JSC::jsNull();

    auto& vm = document->vm();
    auto* globalObject = vm.topCallFrame->lexicalGlobalObject(vm);

    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);

    struct Entry {
        size_t connected { 0 };
        size_t count { 0 };
    };
    HashMap<String, Entry> stats;
    Entry totals;

    {
        JSC::HeapIterationScope iterationScope(vm.heap);
        vm.heap.objectSpace().forEachLiveCell(iterationScope, [&](JSC::HeapCell* heapCell, JSC::HeapCell::Kind kind) {
            if (!isJSCellKind(kind))
                return IterationStatus::Continue;
            SUPPRESS_MEMORY_UNSAFE_CAST auto* jsNode = dynamicDowncast<JSNode>(static_cast<JSC::JSCell*>(heapCell));
            if (!jsNode)
                return IterationStatus::Continue;

            Ref node = jsNode->wrapped();
            String nodeName;
            if (node->isElementNode())
                nodeName = downcast<Element>(node.get()).tagName();
            else
                nodeName = node->localName();
            bool connected = node->isConnected();

            if (!nodeName)
                return IterationStatus::Continue;

            auto& entry = stats.add(WTF::move(nodeName), Entry { }).iterator->value;
            ++entry.count;
            ++totals.count;
            if (connected) {
                ++entry.connected;
                ++totals.connected;
            }

            return IterationStatus::Continue;
        });
    }

    auto* result = JSC::constructEmptyObject(globalObject);
    auto makeEntry = [&](const Entry& e) {
        auto* obj = JSC::constructEmptyObject(globalObject);
        obj->putDirect(vm, JSC::Identifiers::connectedAtom(), JSC::jsNumber(e.connected));
        obj->putDirect(vm, JSC::Identifiers::countAtom(), JSC::jsNumber(e.count));
        return obj;
    };
    result->putDirect(vm, JSC::Identifiers::nodesAtom(), makeEntry(totals));
    for (auto& [key, entry] : borrow(stats))
        result->putDirect(vm, JSC::Identifier::fromString(vm, key.impl()), makeEntry(entry));

    return result;
}

bool Internals::isVisuallyNonEmpty() const
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return false;

    RefPtr frameView = document->frame()->view();
    return frameView && frameView->isVisuallyNonEmpty();
}

bool Internals::isUsingUISideCompositing() const
{
    RefPtr document = contextDocument();
    if (!document)
        return false;
    RefPtr page = document->page();
    if (!page)
        return false;
    return page->chrome().client().isUsingUISideCompositing();
}

AccessibilityObject* Internals::axObjectForElement(Element& element) const
{
    RefPtr document = contextDocument();
    if (!document)
        return nullptr;
    WebCore::AXObjectCache::enableAccessibility();

    if (CheckedPtr cache = document->axObjectCache()) {
        cache->performDeferredCacheUpdate(ForceLayout::No);
        return cache->exportedGetOrCreate(element);
    }
    return nullptr;
}

String Internals::getComputedLabel(Element& element) const
{
    // Force a layout. If we don't, and this request has come in before the render tree was built,
    // the accessibility object for this element will not be created (because it doesn't yet have its renderer).
    updateLayoutAndStyleForAllFrames();

    RefPtr axObject = axObjectForElement(element);
    return axObject ? axObject->computedLabel() : ""_s;
}

String Internals::getComputedRole(Element& element) const
{
    updateLayoutAndStyleForAllFrames();

    RefPtr axObject = axObjectForElement(element);
    return axObject ? axObject->computedRoleString() : ""_s;
}

static void performDeferredAccessibilityCacheUpdates(Page& page)
{
    for (RefPtr frame = &page.mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        RefPtr document = localFrame ? localFrame->document() : nullptr;
        if (CheckedPtr cache = document ? document->axObjectCache() : nullptr)
            cache->performDeferredCacheUpdate(ForceLayout::No);
    }
}

static String accessibilityIdForObject(AXCoreObject& axObject)
{
    RefPtr document = axObject.document();
    RefPtr frame = document ? document->frame() : nullptr;
    if (!frame)
        return { };

    return makeString("axnode-"_s, Process::identifier().toUInt64(), '.', frame->frameID().toUInt64(), '.', axObject.objectID().toUInt64());
}

static std::optional<std::pair<FrameIdentifier, AXID>> parseAccessibilityId(StringView accessibilityId)
{
    static constexpr auto prefix = "axnode-"_s;
    if (!accessibilityId.startsWith(prefix))
        return std::nullopt;

    auto identifiers = accessibilityId.substring(prefix.length());
    auto firstDot = identifiers.find('.');
    auto secondDot = firstDot == notFound ? notFound : identifiers.find('.', firstDot + 1);
    if (secondDot == notFound)
        return std::nullopt;

    auto processValue = parseInteger<uint64_t>(identifiers.left(firstDot));
    auto frameValue = parseInteger<uint64_t>(identifiers.substring(firstDot + 1, secondDot - firstDot - 1));
    auto axValue = parseInteger<uint64_t>(identifiers.substring(secondDot + 1));
    if (processValue != Process::identifier().toUInt64() || !frameValue || !FrameIdentifier::isValidIdentifier(*frameValue) || !axValue || !AXID::isValidIdentifier(*axValue))
        return std::nullopt;

    return std::pair { FrameIdentifier(*frameValue), AXID(*axValue) };
}

static String stringForButtonState(AccessibilityButtonState state)
{
    switch (state) {
    case AccessibilityButtonState::Off:
        return "false"_s;
    case AccessibilityButtonState::On:
        return "true"_s;
    case AccessibilityButtonState::Mixed:
        return "mixed"_s;
    }
    ASSERT_NOT_REACHED();
    return "false"_s;
}

static Internals::AccessibilityProperties accessibilityPropertiesForObject(AccessibilityObject& axObject)
{
    Internals::AccessibilityProperties properties;
    properties.accessibilityId = accessibilityIdForObject(axObject);
    properties.role = axObject.computedRoleString();
    properties.label = axObject.computedLabel();

    if (axObject.isToggleButton())
        properties.pressed = stringForButtonState(axObject.checkboxOrRadioValue());
    else if (axObject.supportsCheckedState())
        properties.checked = stringForButtonState(axObject.checkboxOrRadioValue());

    if (RefPtr parent = axObject.crossFrameParentObjectUnignored())
        properties.parent = accessibilityIdForObject(*parent);

    for (auto& child : axObject.crossFrameUnignoredChildren()) {
        if (auto childId = accessibilityIdForObject(child.get()); !childId.isNull())
            properties.children.append(WTF::move(childId));
    }

    return properties;
}

ExceptionOr<Internals::AccessibilityProperties> Internals::getAccessibilityPropertiesForElement(Element& element) const
{
    RefPtr document = contextDocument();
    RefPtr page = document ? document->page() : nullptr;
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    updateLayoutAndStyleForAllFrames();

    RefPtr axObject = axObjectForElement(element);
    if (!axObject)
        return Exception { ExceptionCode::NotFoundError, "The element has no accessibility node."_s };

    performDeferredAccessibilityCacheUpdates(*page);
    return accessibilityPropertiesForObject(*axObject);
}

ExceptionOr<Internals::AccessibilityProperties> Internals::getAccessibilityPropertiesForAccessibilityNode(const String& accessibilityId) const
{
    RefPtr document = contextDocument();
    RefPtr page = document ? document->page() : nullptr;
    if (!page)
        return Exception { ExceptionCode::InvalidAccessError };

    auto identifiers = parseAccessibilityId(accessibilityId);
    if (!identifiers)
        return Exception { ExceptionCode::NotFoundError, "No accessibility node has this ID."_s };
    auto [frameID, axID] = *identifiers;

    updateLayoutAndStyleForAllFrames();
    AXObjectCache::enableAccessibility();
    performDeferredAccessibilityCacheUpdates(*page);

    for (RefPtr frame = &page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        if (frame->frameID() != frameID)
            continue;

        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        RefPtr frameDocument = localFrame ? localFrame->document() : nullptr;
        CheckedPtr cache = frameDocument ? frameDocument->axObjectCache() : nullptr;
        if (RefPtr axObject = cache ? cache->objectForID(axID) : nullptr; axObject && axObject->document() == frameDocument)
            return accessibilityPropertiesForObject(*axObject);
        break;
    }

    return Exception { ExceptionCode::NotFoundError, "No accessibility node has this ID."_s };
}

void Internals::setHistoryTotalStateObjectPayloadLimitOverride(uint32_t limit)
{
    RefPtr window = contextDocument() ? contextDocument()->window() : nullptr;
    if (!window)
        return;
    window->history().setTotalStateObjectPayloadLimitOverride(limit);
}

void Internals::setPDFDisplayModeForTesting(Element& element, const String& displayMode) const
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return;

    RefPtr pluginViewBase = pluginElement->pluginWidget();
    if (!pluginViewBase)
        return;

    pluginViewBase->setPDFDisplayModeForTesting(displayMode);
}

void Internals::unlockPDFDocumentForTesting(Element& element, const String& password) const
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return;

    RefPtr pluginViewBase = pluginElement->pluginWidget();
    if (!pluginViewBase)
        return;

    pluginViewBase->unlockPDFDocumentForTesting(password);
}

bool Internals::sendEditingCommandToPDFForTesting(Element& element, const String& commandName, const String& argument) const
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return false;

    RefPtr pluginViewBase = pluginElement->pluginWidget();
    if (!pluginViewBase)
        return false;

    return pluginViewBase->sendEditingCommandToPDFForTesting(commandName, argument);
}

Vector<String> Internals::pdfContextMenuItemTitlesForTesting(Element& element, int x, int y) const
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return { };

    RefPtr pluginViewBase = pluginElement->pluginWidget();
    if (!pluginViewBase)
        return { };

    return pluginViewBase->pdfContextMenuItemTitlesForTesting({ x, y });
}

Ref<DOMRect> Internals::pdfBoundsOnScreenForTesting(Element& element) const
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return DOMRect::create();

    RefPtr pluginViewBase = pluginElement->pluginWidget();
    if (!pluginViewBase)
        return DOMRect::create();

    return DOMRect::create(pluginViewBase->pdfBoundsOnScreenForTesting());
}

Vector<Internals::PDFAnnotationRect> Internals::pdfAnnotationRectsForTesting(Element& element) const
{
    Vector<PDFAnnotationRect> annotationRects;
    if (RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element)) {
        if (RefPtr pluginViewBase = pluginElement ? pluginElement->pluginWidget() : nullptr) {
            for (auto& annotationRect : pluginViewBase->pdfAnnotationRectsForTesting())
                annotationRects.append({ annotationRect.x(), annotationRect.y(), annotationRect.width(), annotationRect.height() });
        }
    }
    return annotationRects;
}

void Internals::setPDFTextAnnotationValueForTesting(Element& element, unsigned pageIndex, unsigned annotationIndex, const String& value)
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return;

    RefPtr pluginView = pluginElement->pluginWidget();
    if (!pluginView)
        return;

    pluginView->setPDFTextAnnotationValueForTesting(pageIndex, annotationIndex, value);
}

void Internals::registerPDFTest(Ref<VoidCallback>&& callback, Element& element)
{
    RefPtr pluginElement = dynamicDowncast<HTMLPlugInElement>(element);
    if (!pluginElement)
        return;

    if (RefPtr pluginViewBase = pluginElement->pluginWidget())
        pluginViewBase->registerPDFTestCallback(WTF::move(callback));
}

String Internals::defaultSpatialTrackingLabel() const
{
#if HAVE(SPATIAL_TRACKING_LABEL)
    RefPtr document = contextDocument();
    if (!document)
        return nullString();
    if (RefPtr page = document->page())
        return page->defaultSpatialTrackingLabel();
#endif
    return nullString();
}

#if ENABLE(VIDEO)
bool Internals::isEffectivelyMuted(const HTMLMediaElement& element)
{
    return element.effectiveMuted();
}

Ref<EventTarget> Internals::addInternalEventTarget(HTMLMediaElement& element)
{
    return EventTargetForTesting::create(protect(element.document()), element);
}
#endif

std::optional<RenderingMode> Internals::getEffectiveRenderingModeOfNewlyCreatedAcceleratedImageBuffer()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return std::nullopt;

    if (RefPtr imageBuffer = ImageBuffer::create({ 100, 100 }, RenderingMode::Accelerated, RenderingPurpose::DOM, 1, ColorSpace::SRGB(), PixelFormat::BGRA8,  &document->page()->chrome()))
        return imageBuffer->getEffectiveRenderingModeForTesting();
    return std::nullopt;
}

void Internals::getImageBufferResourceLimits(ImageBufferResourceLimitsPromise&& promise)
{
    RefPtr document = contextDocument();
    if (!document || !document->page()) {
        promise.reject(Exception { ExceptionCode::InvalidStateError });
        return;
    }

    document->page()->chrome().client().getImageBufferResourceLimitsForTesting([promise = WTF::move(promise)](auto&& limits) mutable {
        if (!limits) {
            promise.reject(Exception { ExceptionCode::InvalidStateError });
            return;
        }
        promise.resolve(*limits);
    });
}

void Internals::setResourceCachingDisabledByWebInspector(bool disabled)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    document->page()->setResourceCachingDisabledByWebInspector(disabled);
}

// Witnesses the network interception configuration active in THIS web content process.
// Under Site Isolation each process hosting a frame of the page holds its own replica, so a
// test can evaluate this inside a cross-origin subframe to confirm the configuration reached
// that subframe's process.
bool Internals::isNetworkInterceptionConfiguredForTesting(const String& url)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return false;

    return document->page()->networkInterception().isConfiguredForURL(URL { url.impl() });
}

ExceptionOr<void> Internals::lowerAllFrameMemoryMonitorLimits()
{
    RefPtr document = contextDocument();

    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };


    document->frameMemoryMonitor().lowerAllMemoryLimitsForTesting();
    return { };
}

void Internals::setTopDocumentURLForQuirks(const String& urlString)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    protect(document->page())->settings().setNeedsSiteSpecificQuirks(true);
    document->quirks().setTopDocumentURLForTesting(URL { urlString.impl() });
}

void Internals::setSubframeURLForQuirks(const String& urlString)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    Ref page = *protect(document->page());
    page->settings().setNeedsSiteSpecificQuirks(true);
    page->setQuirksSubframeURLForTesting(URL { urlString.impl() });
}

void Internals::setTopDocumentHostForQuirks(const String& host)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    Ref page = *protect(document->page());
    page->settings().setNeedsSiteSpecificQuirks(true);
    page->setQuirksTopDocumentHostForTesting(String { host });
}

ExceptionOr<void> Internals::setQuirkTableForTesting(JSDOMGlobalObject& globalObject, JSC::JSValue table)
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::InvalidAccessError };

    auto& vm = globalObject.vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    String json = JSC::JSONStringify(&globalObject, table, 0u);
    RETURN_IF_EXCEPTION(scope, Exception { ExceptionCode::ExistingExceptionError });

    RefPtr root = JSON::Value::parseJSON(json);
    RefPtr rows = root ? root->asArray() : nullptr;
    if (!rows)
        return Exception { ExceptionCode::SyntaxError, "the quirk table must be an array of rows"_s };

    StringBuilder lines;
    for (Ref row : *rows)
        lines.append(row->toJSONString(), '\n');

    auto result = parseQuirkTable(lines.toString());
    if (!result.errors.isEmpty()) {
        StringBuilder message;
        for (auto& error : borrow(result.errors))
            message.append(error.description(), '\n');
        return Exception { ExceptionCode::SyntaxError, WTF::move(message).toString() };
    }

    QuirkTableOverride::install(WTF::move(result.table));

    protect(document->page())->settings().setNeedsSiteSpecificQuirks(true);
    document->quirks().urlsDidChange();
    return { };
}

Vector<String> Internals::activeQuirks() const
{
    RefPtr document = contextDocument();
    if (!document)
        return { };

    return document->quirks().activeQuirks();
}

Vector<String> Internals::activeQuirkNames() const
{
    RefPtr document = contextDocument();
    if (!document)
        return { };

    return document->quirks().activeQuirkNames();
}

#if ENABLE(DAMAGE_TESTING)
ExceptionOr<Vector<Internals::FrameDamage>> Internals::getFrameDamageHistory() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::NotSupportedError };

    // Damage is tracked in device pixels, but testing expectations are written in CSS pixels, so convert
    // back using the page's device scale factor to keep results independent of the host display's scale.
    float deviceScaleFactor = document->page()->deviceScaleFactor();

    Vector<Internals::FrameDamage> damageDetails;
    unsigned sequenceId = 0;
    document->page()->chrome().client().foreachRegionInDamageHistoryForTesting([&](const auto& region) {
        const auto& regionBounds = region.bounds();
        damageDetails.append(FrameDamage {
            .sequenceId = sequenceId++,
            .bounds = DOMRectReadOnly::create(regionBounds.x() / deviceScaleFactor, regionBounds.y() / deviceScaleFactor, regionBounds.width() / deviceScaleFactor, regionBounds.height() / deviceScaleFactor),
            .rects = region.rects().map([deviceScaleFactor](const IntRect& rect) -> Ref<DOMRectReadOnly> {
                return DOMRectReadOnly::create(rect.x() / deviceScaleFactor, rect.y() / deviceScaleFactor, rect.width() / deviceScaleFactor, rect.height() / deviceScaleFactor);
            }),
        });
    });

    return damageDetails;
}

ExceptionOr<bool> Internals::hasPendingRenderingUpdatesForTesting() const
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return Exception { ExceptionCode::NotSupportedError };

    return document->page()->chrome().client().hasPendingRenderingUpdatesForTesting();
}
#endif

RefPtr<MediaSessionManagerInterface> Internals::sessionManager() const
{
    RefPtr document = contextDocument();
    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    return page->mediaSessionManager();
}

bool Internals::hasMediaSessionManager() const
{
    RefPtr document = contextDocument();
    if (!document)
        return false;

    RefPtr page = document->page();
    if (!page)
        return false;

    return !!page->mediaSessionManagerIfExists();
}

size_t Internals::fileConnectionHandleCount(const FileSystemHandle& handle) const
{
    return handle.connectionHandleCount();
}

static void storeNextResults(DOMAsyncIterator& iterator, Vector<JSC::Strong<JSC::Unknown>>&& results, Internals::IteratorResultPromise&& promise)
{
    iterator.callNext([iterator = Ref { iterator }, results = WTF::move(results), promise = WTF::move(promise)](auto* globalObject, bool isOK, JSC::JSValue value) mutable {
        if (!globalObject) {
            promise.reject(Exception { ExceptionCode::InvalidStateError });
            return;
        }

        if (!isOK) {
            promise.rejectWithCallback([value](auto&) {
                return value;
            });
            return;
        }

        Ref vm = globalObject->vm();
        results.append({ vm.get(), value });

        auto scope = DECLARE_THROW_SCOPE(vm);
        auto done = value.get(globalObject, JSC::Identifiers::doneAtom());
        if (scope.exception()) {
            promise.reject(Exception { ExceptionCode::ExistingExceptionError });
            return;
        }

        if (done.toBoolean(globalObject)) {
            promise.resolve(WTF::move(results));
            return;
        }

        storeNextResults(iterator.get(), WTF::move(results), WTF::move(promise));
    });

}

void Internals::testAsyncIterator(JSDOMGlobalObject& globalObject, JSC::JSValue value, IteratorResultPromise&& promise)
{
    auto domIteratorOrException = DOMAsyncIterator::create(globalObject, value);
    if (domIteratorOrException.hasException()) {
        promise.reject(domIteratorOrException.releaseException());
        return;
    }

    Vector<JSC::Strong<JSC::Unknown>> results;
    Ref domIterator = domIteratorOrException.releaseReturnValue();
    storeNextResults(domIterator.get(), WTF::move(results), WTF::move(promise));
}

ExceptionOr<Ref<ReadableStream>> Internals::readableStreamFromMessagePort(JSDOMGlobalObject& globalObject, MessagePort& port)
{
    return setupCrossRealmTransformReadable(globalObject, port);
}

ExceptionOr<Ref<WritableStream>> Internals::writableStreamFromMessagePort(JSDOMGlobalObject& globalObject, MessagePort& port)
{
    return setupCrossRealmTransformWritable(globalObject, port);
}

#if ENABLE(MODEL_ELEMENT)
void Internals::disableModelLoadDelaysForTesting()
{
    RefPtr document = contextDocument();
    if (!document || !document->page())
        return;

    document->page()->setModelLoadDelaysDisabledForTesting(true);
}

String Internals::modelElementState(HTMLModelElement& element)
{
    return element.modelElementStateForTesting();
}

bool Internals::isModelElementIntersectingViewport(HTMLModelElement& element)
{
    return element.isIntersectingViewport();
}
#endif

#if ENABLE(MODEL_PROCESS)
void Internals::modelSceneGraphAsText(Element& element, const ModelSceneGraphAsTextOptions& options, DOMPromiseDeferred<IDLDOMString>&& promise)
{
    protect(element.document())->updateStyleIfNeeded();

    auto completionHandler = [promise = WTF::move(promise)](String&& sceneGraph) mutable {
        if (sceneGraph.isNull()) {
            promise.reject(Exception { ExceptionCode::InvalidStateError, "The element has no loaded model"_s });
            return;
        }
        promise.resolve(WTF::move(sceneGraph));
    };

#if ENABLE(SPATIAL_PORTAL)
    CheckedPtr controller = element.spatialPortalController();
    if (controller) {
        controller->sceneGraphAsTextForTesting(std::nullopt, options, WTF::move(completionHandler));
        return;
    }
#endif

    RefPtr model = dynamicDowncast<HTMLModelElement>(element);
    if (model) {
        model->sceneGraphAsTextForTesting(options, WTF::move(completionHandler));
        return;
    }

    completionHandler({ });
}

void Internals::modelLayerTreeAsText(Element& element, unsigned options, DOMPromiseDeferred<IDLDOMString>&& promise)
{
    protect(element.document())->updateStyleIfNeeded();

    auto completionHandler = [promise = WTF::move(promise)](String&& layerTree) mutable {
        if (layerTree.isNull()) {
            promise.reject(Exception { ExceptionCode::InvalidStateError, "The element has no loaded model"_s });
            return;
        }
        promise.resolve(WTF::move(layerTree));
    };

#if ENABLE(SPATIAL_PORTAL)
    CheckedPtr controller = element.spatialPortalController();
    if (controller) {
        controller->layerTreeAsTextForTesting(options, WTF::move(completionHandler));
        return;
    }
#else
    UNUSED_PARAM(options);
#endif

    completionHandler({ });
}
#endif

#if ENABLE(SPATIAL_PORTAL)
unsigned Internals::numberOfHostedModelsInSpatialPortal(Element& element)
{
    CheckedPtr controller = element.spatialPortalController();
    return controller ? controller->numberOfHostedModels() : 0;
}

unsigned Internals::numberOfHostedPromotedChildrenInSpatialPortal(Element& element)
{
    CheckedPtr controller = element.spatialPortalController();
    return controller ? controller->numberOfHostedPromotedChildren() : 0;
}

bool Internals::establishesSpatialPortal(Element& element)
{
    return element.establishesSpatialPortal();
}

RefPtr<Element> Internals::spatialPortalAnchorForModel(HTMLModelElement& model)
{
    CheckedPtr controller = model.lastRegisteredPortalController();
    if (!controller)
        return nullptr;

    return controller->anchorModelForChild(model.nodeIdentifier());
}

RefPtr<Element> Internals::spatialPortalAnchorForPromotedChild(Element& element)
{
    RefPtr portal = element.parentElement();
    CheckedPtr controller = portal ? portal->spatialPortalController() : nullptr;
    if (!controller)
        return nullptr;

    return controller->anchorModelForPromotedChild(element.nodeIdentifier());
}

// Returned as column-major values.
std::optional<Vector<double>> Internals::spatialPortalResolvedTransform(Element& element)
{
    CheckedPtr controller = element.spatialPortalController();
    if (!controller)
        return std::nullopt;

    auto& transform = controller->resolvedPortalTransform();
    if (!transform)
        return std::nullopt;

    return Vector<double> {
        transform->m11(), transform->m12(), transform->m13(), transform->m14(),
        transform->m21(), transform->m22(), transform->m23(), transform->m24(),
        transform->m31(), transform->m32(), transform->m33(), transform->m34(),
        transform->m41(), transform->m42(), transform->m43(), transform->m44()
    };
}

String Internals::effectiveEnvironmentMap(Element& element)
{
#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
    if (CheckedPtr controller = element.spatialPortalController())
        return controller->effectiveEnvironmentMapForTesting();

    if (RefPtr model = dynamicDowncast<HTMLModelElement>(element))
        return model->effectiveEnvironmentMapForTesting();
#else
    UNUSED_PARAM(element);
#endif
    return "auto"_s;
}
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
String Internals::volumetricScenePresentationMode(Element& element)
{
    return ElementVolumetricScene::presentationModeForTesting(element);
}

void Internals::volumetricSceneAsText(Element& element, DOMPromiseDeferred<IDLDOMString>&& promise)
{
    RefPtr page = protect(element.document())->page();
    if (!page) {
        promise.reject(Exception { ExceptionCode::InvalidStateError, "The element has no page"_s });
        return;
    }

    page->chrome().client().volumetricSceneAsTextForTesting(element, [promise = WTF::move(promise)](String&& sceneDescription) mutable {
        if (sceneDescription.isNull()) {
            promise.reject(Exception { ExceptionCode::InvalidStateError, "The element is not presented in a volumetric scene"_s });
            return;
        }
        promise.resolve(WTF::move(sceneDescription));
    });
}
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
bool Internals::isAXCustomColorModeActive(const Document& document)
{
    return document.isAXCustomColorModeActive();
}

#endif

ExceptionOr<void> Internals::copyImageAtLocation(int x, int y)
{
    RefPtr document = contextDocument();
    if (!document || !document->frame())
        return Exception { ExceptionCode::InvalidAccessError };

    document->updateLayout(LayoutOptions::IgnorePendingStylesheets);

    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };

    RefPtr localFrame = dynamicDowncast<LocalFrame>(protect(document->frame())->mainFrame());
    if (!localFrame)
        return Exception { ExceptionCode::InvalidAccessError };

    auto hitTestResult = localFrame->eventHandler().hitTestResultAtPoint(IntPoint(x, y), hitType);
    protect(localFrame->editor())->copyImage(hitTestResult);
    return { };
}

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
MockMediaDeviceRouteController& Internals::mockMediaDeviceRouteController()
{
    if (!m_mockMediaDeviceRouteController)
        m_mockMediaDeviceRouteController = MockMediaDeviceRouteController::create();
    return *m_mockMediaDeviceRouteController;
}
#endif

} // namespace WebCore
