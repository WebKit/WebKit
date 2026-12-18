/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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

#include "APIObject.h"
#include "BidiPreloadScripts.h"
#include "ImageOptions.h"
#include "MessageReceiver.h"
#include "MessageSender.h"
#include "RemoteSnapshotIdentifier.h"
#include "RunJavaScriptResult.h"
#include "SandboxExtension.h"
#include "SharedPreferencesForWebProcess.h"
#include <JavaScriptCore/InspectorFrontendChannel.h>
#include <WebCore/AgentClusterAssignment.h>
#include <WebCore/BoxExtents.h>
#include <WebCore/CornerRadii.h>
#include <WebCore/DevicePostureType.h>
#include <WebCore/DictionaryPopupInfo.h>
#include <WebCore/DisabledAdaptations.h>
#include <WebCore/DragActions.h>
#include <WebCore/Element.h>
#include <WebCore/FixedContainerEdges.h>
#include <WebCore/FocusOptions.h>
#include <WebCore/FrameGeometrySyncData.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/FrameTreeSyncData.h>
#include <WebCore/HighlightVisibility.h>
#include <WebCore/IntDegrees.h>
#include <WebCore/IntRectHash.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/MediaControlsContextMenuItem.h>
#include <WebCore/MediaKeySystemRequest.h>
#include <WebCore/MediaSessionIdentifier.h>
#include <WebCore/MouseEventTypes.h>
#include <WebCore/NodeIdentifier.h>
#include <WebCore/NowPlayingMetadataObserver.h>
#include <WebCore/OwnerPermissionsPolicyData.h>
#include <WebCore/Page.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/PageOverlay.h>
#include <WebCore/PendingNavigateEventIdentifier.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/PlaybackTargetClientContextIdentifier.h>
#include <WebCore/PluginData.h>
#include <WebCore/PointerCharacteristics.h>
#include <WebCore/PointerID.h>
#include <WebCore/RectEdges.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/SecurityPolicyViolationEvent.h>
#include <WebCore/ShareData.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/SimpleRange.h>
#include <WebCore/SubstituteData.h>
#include <WebCore/URLKeepingBlobAlive.h>
#include <WebCore/UserContentTypes.h>
#include <WebCore/UserGestureTokenIdentifier.h>
#include <WebCore/UserScriptTypes.h>
#include <WebCore/ViewportSegments.h>
#include <WebCore/WebCoreKeyboardUIMode.h>
#include <WebCore/WebKitJSHandle.h>
#include <memory>
#include <pal/HysteresisActivity.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CompletionHandler.h>
#include <wtf/HashMap.h>
#include <wtf/Markable.h>
#include <wtf/MonotonicTime.h>
#include <wtf/OptionSet.h>
#include <wtf/RefPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/Seconds.h>
#include <wtf/UUID.h>
#include <wtf/WallTime.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakHashSet.h>
#include <wtf/text/WTFString.h>

#if USE(ATSPI)
#include <WebCore/AccessibilityRootAtspi.h>
#endif

#if PLATFORM(GTK)
#include "WebPrintOperationGtk.h"
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
#include "InputMethodState.h"
#endif

#if PLATFORM(COCOA)
#include <WebCore/InspectorOverlay.h>
#endif

#if PLATFORM(IOS_FAMILY)
#include "DynamicViewportSizeUpdate.h"
#include <WebCore/IntPoint.h>
#endif

#if ENABLE(META_VIEWPORT)
#include <WebCore/ViewportConfiguration.h>
#endif

#if ENABLE(APPLICATION_MANIFEST)
#include <WebCore/ApplicationManifest.h>
#endif

#if ENABLE(IOS_TOUCH_EVENTS)
#include <WebKitAdditions/PlatformTouchEventIOS.h>
#elif ENABLE(TOUCH_EVENTS)
#include <WebCore/PlatformTouchEvent.h>
#endif

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
#include <WebCore/DocumentURLMutationData.h>
#include <WebCore/LinkDecorationFilteringData.h>
#endif

#if ENABLE(MAC_GESTURE_EVENTS)
#include <WebKitAdditions/PlatformGestureEventMac.h>
#endif

#if PLATFORM(COCOA)
#include "GestureTypes.h"
#include <WebCore/VisibleSelection.h>
#include <wtf/RetainPtr.h>

OBJC_CLASS NSArray;
OBJC_CLASS NSDictionary;
OBJC_CLASS NSObject;
OBJC_CLASS PDFDocument;
OBJC_CLASS PDFSelection;
OBJC_CLASS WKAccessibilityWebPageObject;
#endif

#if ENABLE(WEB_AUTHN)
#include <WebCore/DigitalCredentialsRequestData.h>
#endif

#define ENABLE_VIEWPORT_RESIZING PLATFORM(IOS_FAMILY)

namespace WTF {
enum class Critical : bool;
}

namespace API {
class Array;
namespace InjectedBundle {
class EditorClient;
#if ENABLE(CONTEXT_MENUS)
class PageContextMenuClient;
#endif
class EditorClient;
class FormClient;
class PageLoaderClient;
class ResourceLoadClient;
class PageUIClient;
} // namespace InjectedBundle
} // namespace API

namespace IPC {
class Connection;
class Decoder;
class FormDataReference;
class SharedBufferReference;
}

namespace Inspector {
enum class NetworkInterceptOwner : uint8_t;
enum class NetworkInterceptionPhase : uint8_t;
struct NetworkInterception;
struct NetworkInterceptionResolution;
}

namespace WebCore {

class AXIsolatedTree;
class CachedPage;
class CaptureDevice;
class DocumentLoader;
class DocumentSyncData;
class DragData;
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
class DynamicContentScalingDisplayList;
#endif
class WeakPtrImplWithEventTargetData;
class Exception;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
class FloatPoint3D;
#endif
class FontAttributeChanges;
class FontChanges;
class Frame;
class FrameView;
class FrameSelection;
class FrameTreeSyncData;
class GraphicsContext;
class HTMLAnchorElement;
class HTMLElement;
class HTMLImageElement;
class HTMLPlugInElement;
class HTMLSelectElement;
class HTMLTextFormControlElement;
class HTMLVideoElement;
class HandleUserInputEventResult;
class HistoryItem;
class IgnoreSelectionChangeForScope;
class ImageBuffer;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
class ImmersiveElement;
#endif
class IntPoint;
class IntRect;
class KeyboardEvent;
class LegacyWebArchive;
class LocalFrame;
class LocalFrameView;
class MediaPlaybackTarget;
class MediaSessionCoordinator;
class MediaSessionManagerInterface;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
class ModelPlayer;
#endif
class Page;
class PolicyDecision;
class PrintContext;
class Range;
class RegistrableDomain;
class RemoteFrame;
class RemoteFrameGeometryTransformer;
class RenderImage;
class RenderObject;
class Report;
class ResourceRequest;
class ResourceResponse;
class ResourceTiming;
class ScrollingCoordinator;
class SelectionData;
class SelectionGeometry;
class Settings;
class SharedBuffer;
class FragmentedSharedBuffer;
class SubstituteData;
class TextCheckingRequest;
class VisiblePosition;
class LayoutRect;

enum class AccessibilityMode : uint8_t;
enum class AccuracyMode : bool;
enum class ActivityState : uint16_t;
enum class AdjustViewSize : bool;
enum class COEPDisposition : bool;
enum class CaretAnimatorType : uint8_t;
enum class ContentChange : uint8_t;
enum class CreateNewGroupForHighlight : bool;
enum class DidFilterLinkDecoration : bool;
enum class DOMPasteAccessCategory : uint8_t;
enum class DOMPasteAccessResponse : uint8_t;
enum class DataDetectorType : uint8_t;
enum class DragApplicationFlags : uint8_t;
enum class DragHandlingMethod : uint8_t;
enum class DragEventHandled : bool;
enum class DeviceOrientationOrMotionPermissionState : uint8_t;
enum class EditAction : uint8_t;
enum class EventHandling : uint8_t;
enum class EventMakesGamepadsVisible : bool;
enum class ExceptionCode : uint8_t;
enum class FinalizeRenderingUpdateFlags : uint8_t;
enum class HasUserGestureOrNoUserGestureRequired : bool;
enum class HighlightRequestOriginatedInApp : bool;
enum class IFrameUnloadReason : bool;
enum class ImageDecodingError : uint8_t;
enum class InputMode : uint8_t;
enum class IsLoggedIn : uint8_t;
enum class LastKnownMousePositionSource : uint8_t;
enum class LayerTreeAsTextOptions : uint16_t;
enum class LayoutMilestone : uint16_t;
enum class LinkDecorationFilteringTrigger : uint8_t;
enum class MediaConstraintType : uint8_t;
enum class MediaProducerMediaCaptureKind : uint8_t;
enum class MediaProducerMediaState : uint32_t;
enum class MediaProducerMutedState : uint8_t;
enum class PlatformEventModifier : uint8_t;
enum class PlatformMediaSessionRemoteControlCommandType : uint8_t;
enum class RenderAsTextFlag : uint16_t;
enum class RenderingMode : uint8_t;
enum class ScheduleLocationChangeResult : uint8_t;
enum class SelectionDirection : uint8_t;
enum class ScrollDirection : uint8_t;
enum class ScrollIsAnimated : bool;
enum class ScrollGranularity : uint8_t;
enum ScrollLogicalDirection : uint8_t;
enum class ScrollPinningBehavior : uint8_t;
enum class ScrollbarMode : uint8_t;
enum class ScrollbarOverlayStyle : uint8_t;
enum class ScrollbarStyle : uint8_t;
enum class ShouldTreatAsContinuingLoad : uint8_t;
enum class StorageAccessScope : bool;
enum class SyntheticClickResult : uint8_t;
enum class SyntheticClickType : uint8_t;
enum class TextAnimationRunMode : uint8_t;
enum class TextAnimationType : uint8_t;
enum class TextIndicatorPresentationTransition : uint8_t;
enum class TextGranularity : uint8_t;
enum class UserInterfaceLayoutDirection : bool;
enum class ViolationReportType : uint8_t;
enum class WheelEventProcessingSteps : uint8_t;
enum class WheelScrollGestureState : uint8_t;
enum class WritingDirection : uint8_t;
enum class PaginationMode : uint8_t;
enum class PaintBehavior : uint32_t;

struct AXDebugInfo;
struct AXRemoteFrameSelectedTextChange;
struct AccessibilityRemoteToken;
struct AccessibilitySearchCriteriaIPC;
struct AppHighlight;
struct AriaNotifyData;
struct AttributedString;
struct BackForwardFrameItemIdentifierType;
struct BackForwardItemIdentifierType;
struct BlockPresentationIntent;
struct CharacterRange;
struct CompositionHighlight;
struct CompositionUnderline;
struct ContactInfo;
struct ContactsRequestData;
struct DataDetectorElementInfo;
struct DictationAlternative;
struct DictationContextType;
struct ElementContext;
struct ExceptionData;
struct ExceptionDetails;
struct FocusOptions;
struct FontAttributes;
struct FrameTreeSyncSerializationData;
struct GlobalFrameIdentifier;
struct GlobalWindowIdentifier;
#if ENABLE(ATTACHMENT_ELEMENT)
class HTMLAttachmentElement;
#endif
#if ENABLE(IOS_TOUCH_EVENTS)
class HandleUserInputEventResult;
#endif
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
struct AXFrameGeometry;
struct InheritedFrameState;
#endif
struct ImageBufferParameters;
struct InteractionRegion;
struct KeypressCommand;
struct LiveRegionAnnouncementData;
struct MarkupExclusionRule;
struct MediaDeviceHashSalts;
struct MediaPlayerClientIdentifierType;
struct MediaUsageInfo;
struct MessageWithMessagePorts;
struct NavigationIdentifierType;
struct NowPlayingInfo;
struct NowPlayingSelectionState;
struct PlatformMediaSessionRemoteCommandArgument;
struct DocumentSyncSerializationData;
struct PromisedAttachmentInfo;
struct RemoteUserInputEventData;
struct RequestStorageAccessResult;
struct ScrollingNodeIDType;
struct SystemPreviewInfo;
struct TargetedFrameContent;
struct TargetedElementAdjustment;
struct TargetedElementInfo;
struct TargetedElementRequest;
struct TargetedTextSearchResult;
struct TextAnimationData;
struct TextCheckingResult;
struct TextEffectData;
struct TextManipulationControllerExclusionRule;
struct TextManipulationControllerManipulationResult;
struct TextManipulationItem;
struct TextRecognitionOptions;
struct TextRecognitionResult;
#if HAVE(TRANSLATION_UI_SERVICES) && ENABLE(CONTEXT_MENUS)
struct TranslationContextMenuInfo;
#endif
struct UserGestureTokenData;
struct UserMediaRequestIdentifierType;
struct ViewportArguments;

struct DigitalCredentialsResponseData;
struct MobileDocumentRequest;


struct FrameIdentifierType;
using FrameIdentifier = ObjectIdentifier<FrameIdentifierType>;

using BackForwardItemIdentifier = ProcessQualified<ObjectIdentifier<BackForwardItemIdentifierType>>;
using BackForwardFrameItemIdentifier = ProcessQualified<ObjectIdentifier<BackForwardFrameItemIdentifierType>>;
using DictationContext = ObjectIdentifier<DictationContextType>;
using DragEventTargetData = Variant<DragEventHandled, RemoteUserInputEventData>;
using HTMLMediaElementIdentifier = ObjectIdentifier<MediaPlayerClientIdentifierType>;
using InteractiveModelElementHitTestResult = Variant<std::optional<NodeIdentifier>, RemoteUserInputEventData>;
using MediaProducerMediaStateFlags = OptionSet<MediaProducerMediaState>;
using MediaProducerMutedStateFlags = OptionSet<MediaProducerMutedState>;
using NavigationIdentifier = ProcessQualified<ObjectIdentifier<NavigationIdentifierType>>;
using PlatformDisplayID = uint32_t;
using ScrollingNodeID = ProcessQualified<ObjectIdentifier<ScrollingNodeIDType>>;
using ScrollOffset = IntPoint;
using UserMediaRequestIdentifier = ObjectIdentifier<UserMediaRequestIdentifierType>;

namespace TextExtraction {
struct FilterRuleData;
struct FilterRule;
}

namespace WritingTools {
enum class Action : uint8_t;
enum class EditAction : uint8_t;
enum class ReplacementState : uint8_t;
enum class TextSuggestionState : uint8_t;

struct Context;
struct Replacement;
struct Session;
struct TextSuggestion;

using ReplacementID = WTF::UUID;
using SessionID = WTF::UUID;
using TextSuggestionID = WTF::UUID;
} // namespace WritingTools

} // namespace WebCore

namespace WebKit {

enum class LoginDetectionMethod : uint8_t;

class CallbackID;
class ContextMenuContextData;
class DrawingArea;
class FindController;
class FindMatchRectsCollector;
class FrameState;
class JavaScriptEvaluationResult;
class GPUProcessConnection;
class GamepadData;
class GeolocationPermissionRequestManager;
class InjectedBundleScriptWorld;
class LayerHostingContext;
class MediaDeviceSandboxExtensions;
class MediaKeySystemPermissionRequestManager;
class MediaPlaybackTargetContextSerialized;
class ModelProcessConnection;
class NotificationPermissionRequestManager;
class PDFPluginBase;
class PageBanner;
#if ENABLE(WEBXR)
class PlatformXRSystemProxy;
#endif
class PluginView;
class RemoteLayerTreeTransaction;
class RemoteMediaSessionCoordinator;
class RemoteRenderingBackendProxy;
class RemoteSnapshotRecorderProxy;
class RemoteWebInspectorUI;
#if ENABLE(REVEAL)
class RevealItem;
#endif
class SandboxExtension;
class SandboxExtensionHandle;
class SharedMemoryHandle;
class TextCheckingControllerProxy;
class TextAnimationController;
class UserMediaPermissionRequestManager;
class ViewGestureGeometryCollector;
class WebColorChooser;
class WebContextMenu;
class WebContextMenuItemData;
class WebDataListSuggestionPicker;
class WebDateTimeChooser;
class WebEvent;
class WebFoundTextRangeController;
class WebHistoryItemClient;
class PlaybackSessionManager;
class UserData;
class VideoPresentationManager;
#if ENABLE(UI_SIDE_COMPOSITING)
class VisibleContentRectUpdateInfo;
#endif
class WebBackForwardListItem;
#if ENABLE(WK_WEB_EXTENSIONS)
class WebExtensionControllerProxy;
#endif
class WebFrame;
class WebFullScreenManager;
class WebGestureEvent;
class WebImage;
class NetworkInterceptionSink;
class WebInspectorBackend;
class WebInspectorBackendClient;
class WebInspectorUI;
class WebKeyboardEvent;
class WebMouseEvent;
class WebNotificationClient;
class WebOpenPanelResultListener;
class WebPageGroupProxy;
class PageInspectorTarget;
class WebPageOverlay;
class WebPageTesting;
class WebPaymentCoordinator;
class WebPopupMenu;
class WebRemoteObjectRegistry;
class WebScreenOrientationManager;
class WebTouchEvent;
class WebURLSchemeHandler;
class WebURLSchemeHandlerProxy;
class WebUndoStep;
class WebUserContentController;
class WebWheelEvent;

enum class ContentInversion : uint8_t;
enum class DidCacheOutgoingDocument : bool;
enum class DragControllerAction : uint8_t;
enum class FindOptions : uint16_t;
enum class FindDecorationStyle : uint8_t;
enum class FindOverlayOwnerType : uint8_t;
enum class FrameTraversalResult : uint8_t;
enum class ImageOption : uint8_t;
enum class InputType : uint8_t;
enum class NavigatingToAppBoundDomain : bool;
enum class MediaPlaybackState : uint8_t;
#if ENABLE(UNIFIED_PDF)
enum class PDFPluginDisplayMode : uint8_t;
#endif
enum class SnapshotOption : uint16_t;
enum class SyntheticEditingCommandType : uint8_t;
enum class TextInteractionSource : uint8_t;
enum class TextRecognitionUpdateResult : uint8_t;
enum class VisitedLinkTableIdentifierType;
enum class WebEventModifier : uint8_t;
enum class WebEventPhase : uint8_t;
enum class WebEventType : uint32_t;
enum class WebEventInputSource : uint8_t;
enum class WebMouseEventSyntheticClickType : uint8_t;

struct BackForwardItemIdentifiers;
struct ContentWorldData;
struct ContentWorldIdentifierType;
struct ContextMenuForDragRequestIdentifierType;
struct CoreIPCAuditToken;
#if (PLATFORM(GTK) || PLATFORM(WPE)) && (USE(GBM) || OS(ANDROID))
struct RendererBufferFormat;
#endif
struct DataDetectionResult;
struct DeferredDidReceiveMouseEvent;
struct DocumentEditingContext;
struct DocumentEditingContextRequest;
struct DragEventForwardingData;
struct DragInitiationResult;
struct EditingRange;
struct EditorState;
struct FrameInfoData;
struct FrameTreeCreationParameters;
struct FrameTreeNodeData;
struct FocusedElementInformation;
struct FrameTreeNodeData;
struct GeolocationIdentifierType;
struct GoToBackForwardItemParameters;
#if PLATFORM(IOS_FAMILY)
struct HardwareKeyboardState;
#endif
struct InsertTextOptions;
struct InteractionInformationAtPosition;
struct InteractionInformationRequest;
struct LoadParameters;
struct MainFrameData;
struct NodeHitTestResult;
struct PDFPluginIdentifierType;
struct PlatformFontInfo;
#if ENABLE(REVEAL)
struct PrepareSelectionForContextMenuResult;
#endif
struct PrintInfo;
struct ProvisionalFrameCreationParameters;
#if PLATFORM(GTK) || PLATFORM(WPE)
struct RenderProcessInfo;
#endif
struct RunJavaScriptParameters;
struct StorageNamespaceIdentifierType;
struct TapIdentifierType;
struct TextAnimationData;
struct TextCheckerRequestType;
struct TextInputContext;
#if ENABLE(IOS_TOUCH_EVENTS)
struct TouchEventData;
#endif
struct TransactionIDType;
struct UserContentControllerIdentifierType;
struct UserMessage;
struct ViewWindowCoordinates;
struct WebAutocorrectionData;
struct WebAutocorrectionContext;
struct WebFoundTextRange;
struct WebHitTestResultData;
struct WebPageCreationParameters;
struct WebPageProxyIdentifierType;
struct WebPreferencesStore;
struct WebURLSchemeHandlerIdentifierType;
struct WebUndoStepIDType;
struct WebsitePoliciesData;

using ActivityStateChangeID = uint64_t;
using ContentWorldIdentifier = WebCore::ProcessQualified<ObjectIdentifier<ContentWorldIdentifierType>>;
using ContextMenuForDragRequestIdentifier = ObjectIdentifier<ContextMenuForDragRequestIdentifierType>;
using GeolocationIdentifier = ObjectIdentifier<GeolocationIdentifierType>;
using DragOperationResult = Variant<bool, DragEventForwardingData>;
using ImageBufferBackendHandle = Variant<
    WebCore::ShareableBitmapHandle
#if PLATFORM(COCOA)
    , MachSendRight
#endif
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    , WebCore::DynamicContentScalingDisplayList
#endif
>;
using ImageOptions = OptionSet<ImageOption>;
using LayerHostingContextID = uint32_t;
using PDFPluginIdentifier = ObjectIdentifier<PDFPluginIdentifierType>;
using SnapshotOptions = OptionSet<SnapshotOption>;
using StorageNamespaceIdentifier = ObjectIdentifier<StorageNamespaceIdentifierType>;
using TapIdentifier = ObjectIdentifier<TapIdentifierType>;
using TextCheckerRequestID = ObjectIdentifier<TextCheckerRequestType>;
using TransactionIdentifier = MonotonicObjectIdentifier<TransactionIDType>;
using TransactionID = WebCore::ProcessQualified<TransactionIdentifier>;
using UserContentControllerIdentifier = ObjectIdentifier<UserContentControllerIdentifierType>;
using VisitedLinkTableIdentifier = ObjectIdentifier<VisitedLinkTableIdentifierType>;
using WebPageProxyIdentifier = ObjectIdentifier<WebPageProxyIdentifierType>;
using WebURLSchemeHandlerIdentifier = ObjectIdentifier<WebURLSchemeHandlerIdentifierType>;
using WebUndoStepID = ObjectIdentifier<WebUndoStepIDType>;

enum class DisallowLayoutViewportHeightExpansionReason : uint8_t {
    ElementFullScreen       = 1 << 0,
    LargeContainer          = 1 << 1,
};

String plainTextForContext(const WebCore::SimpleRange&);
String plainTextForContext(const std::optional<WebCore::SimpleRange>&);
String plainTextForDisplay(const WebCore::SimpleRange&);
String plainTextForDisplay(const std::optional<WebCore::SimpleRange>&);

class WebPage final : public API::ObjectImpl<API::Object::Type::BundlePage>, public IPC::MessageReceiver, public IPC::MessageSender {
public:
    static Ref<WebPage> create(WebCore::PageIdentifier, WebPageCreationParameters&&);

    virtual ~WebPage();

    void ref() const final;
    void deref() const final;

    void reinitializeWebPage(WebPageCreationParameters&&);
    void platformReinitializeAccessibilityToken();

    void close(CompletionHandler<void()>&&);

    static WebPage* fromCorePage(WebCore::Page&);

    WebCore::Page* corePage() const LIFETIME_BOUND { return m_page.get(); }
    WebCore::PageIdentifier identifier() const { return m_identifier; }
    inline StorageNamespaceIdentifier sessionStorageNamespaceIdentifier() const;
    PAL::SessionID sessionID() const;
    bool usesEphemeralSession() const;

    void setSize(const WebCore::IntSize&);
    const WebCore::IntSize& size() const LIFETIME_BOUND { return m_viewSize; }
    inline WebCore::IntRect bounds() const;

    DrawingArea* drawingArea() const LIFETIME_BOUND { return m_drawingArea.get(); }

    // Mirror the drawing area's scrolling-delegation mode onto the main frame's RemoteFrameView so its
    // coordinate conversions (e.g. selection rects) match the local main frame in the process that
    // actually hosts it. Without this the proxy would double-subtract the main frame's scroll offset.
    void updateRemoteMainFrameViewDelegatedScrolling();

#if ENABLE(ASYNC_SCROLLING)
    WebCore::ScrollingCoordinator* scrollingCoordinator() const;
#endif

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
    const WebCore::CornerRadii& scrollbarAvoidanceCornerRadii() const LIFETIME_BOUND { return m_scrollbarAvoidanceCornerRadii; }
#endif

    WebPageGroupProxy& pageGroup() const LIFETIME_BOUND { return m_pageGroup; }

    bool scrollBy(WebCore::ScrollDirection, WebCore::ScrollGranularity);

    void centerSelectionInVisibleArea();

    WebCore::DevicePostureType devicePostureType() const { return m_devicePostureType; }
    void setDevicePostureType(WebCore::DevicePostureType);

#if ENABLE(PDF_HUD)
    void createPDFHUD(PDFPluginBase&, WebCore::FrameIdentifier, const WebCore::IntRect&);
    void updatePDFHUDLocation(PDFPluginBase&, const WebCore::IntRect&);
#if ENABLE(AX_PDF_SUPPORT)
    void updatePDFHUDAccessibilityDisplayMode(PDFPluginBase&);
#endif
    void removePDFHUD(PDFPluginBase&);
    void showPDFHUD(PDFPluginBase&);
    void updatePDFHUDLocationsAfterRemoteFrameGeometryChange();
#endif

#if PLATFORM(MAC)
    void frameInspectorHighlightNeedsUpdate(WebCore::LocalFrame&);
    void frameInspectorHighlightsNeedUpdate();
    void hideFrameInspectorHighlight(WebCore::FrameIdentifier);
    void setInspectorRulerBarsSuppressed(bool);
#endif

#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)
    void createPDFPageNumberIndicator(PDFPluginBase&, const WebCore::IntRect&, size_t pageCount);
    void updatePDFPageNumberIndicatorLocation(PDFPluginBase&, const WebCore::IntRect&);
    void updatePDFPageNumberIndicatorCurrentPage(PDFPluginBase&, size_t pageIndex);
    void removePDFPageNumberIndicator(PDFPluginBase&);
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(UNIFIED_PDF)
    void setPDFDisplayMode(PDFPluginDisplayMode);
    void requestPDFDisplayMode(PDFPluginDisplayMode);

    PDFPluginDisplayMode initialPDFDisplayMode() const;
    void setInitialPDFDisplayMode(PDFPluginDisplayMode);
#endif

#if ENABLE(PDF_PLUGIN) && PLATFORM(MAC)
    void zoomPDFIn(PDFPluginIdentifier);
    void zoomPDFOut(PDFPluginIdentifier);
#if ENABLE(AX_PDF_SUPPORT)
    void togglePDFAccessibilityDisplayMode(PDFPluginIdentifier);
#endif
    void savePDF(PDFPluginIdentifier, CompletionHandler<void(const String&, const URL&, std::span<const uint8_t>)>&&);
    void openPDFWithPreview(PDFPluginIdentifier, CompletionHandler<void(const String&, std::optional<FrameInfoData>&&, std::span<const uint8_t>)>&&);
#endif

    void frameViewLayoutOrVisualViewportChanged(const WebCore::LocalFrameView&);

#if PLATFORM(COCOA)
    void willCommitLayerTree(RemoteLayerTreeTransaction&, WebCore::FrameIdentifier);
    void willCommitMainFrameData(MainFrameData&, const TransactionID&);
    void didFlushLayerTreeAtTime(MonotonicTime, bool flushSucceeded);
    std::optional<EditorState> editorStateIfUpdateNeeded();
#endif

    void layoutIfNeeded();
    void updateRendering();
    NODELETE bool hasRootFrames();
    String rootFrameOriginString();
    NODELETE bool shouldTriggerRenderingUpdate(unsigned rescheduledRenderingUpdateCount) const;
    void finalizeRenderingUpdate(OptionSet<WebCore::FinalizeRenderingUpdateFlags>);
    void serviceCanvasPaintEvents();

    void willStartRenderingUpdateDisplay();
    void didCompleteRenderingUpdateDisplay();
    // Called after didCompleteRenderingUpdateDisplay, but in the same run loop iteration.
    void didCompleteRenderingFrame();

    void releaseMemory(WTF::Critical);
    NODELETE void willDestroyDecodedDataForAllImages();

    NODELETE unsigned remoteImagesCountForTesting() const;

    enum class LazyCreationPolicy { UseExistingOnly, CreateIfNeeded };

    WebInspectorBackend* inspector(LazyCreationPolicy = LazyCreationPolicy::CreateIfNeeded);
    WebInspectorUI* inspectorUI();
    RemoteWebInspectorUI* remoteInspectorUI();
    bool isInspectorPage() { return !!m_inspectorUI || !!m_remoteInspectorUI; }

    void inspectorFrontendCountChanged(unsigned);

#if PLATFORM(IOS_FAMILY) || (PLATFORM(MAC) && ENABLE(VIDEO_PRESENTATION_MODE))
    PlaybackSessionManager& playbackSessionManager() LIFETIME_BOUND;
    void videoControlsManagerDidChange();
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    VideoPresentationManager& videoPresentationManager() LIFETIME_BOUND;

    void startPlayingPredominantVideo(CompletionHandler<void(bool)>&&);
#endif

    void simulateClickOverFirstMatchingTextInViewportWithUserInteraction(const String& targetText, CompletionHandler<void(bool)>&&);

#if PLATFORM(IOS_FAMILY)
    void setAllowsMediaDocumentInlinePlayback(bool);
    bool allowsMediaDocumentInlinePlayback() const { return m_allowsMediaDocumentInlinePlayback; }
#endif

#if ENABLE(FULLSCREEN_API)
    WebFullScreenManager& fullScreenManager() LIFETIME_BOUND;

    enum class IsInFullscreenMode : bool { No, Yes };
    void isInFullscreenChanged(IsInFullscreenMode);

    void prepareToEnterElementFullScreen();
    void prepareToExitElementFullScreen();
    void closeFullScreen();
#endif

    void addConsoleMessage(WebCore::FrameIdentifier, MessageSource, MessageLevel, const String&, std::optional<WebCore::ResourceLoaderIdentifier> = std::nullopt);
    void enqueueSecurityPolicyViolationEvent(WebCore::FrameIdentifier, WebCore::SecurityPolicyViolationEventInit&&);

    void notifyReportObservers(WebCore::FrameIdentifier, Ref<WebCore::Report>&&);
    void sendReportToEndpoints(WebCore::FrameIdentifier, URL&& baseURL, const Vector<String>& endpointURIs, const Vector<String>& endpointTokens, IPC::FormDataReference&&, WebCore::ViolationReportType);

    // -- Called by the DrawingArea.
    // FIXME: We could genericize these into a DrawingArea client interface. Would that be beneficial?
    void drawRect(WebCore::GraphicsContext&, const WebCore::IntRect&);

    // -- Called from WebCore clients.
    bool handleEditingKeyboardEvent(WebCore::KeyboardEvent&);

    void didStartPageTransition();
    void didCompletePageTransition();
    void didCommitLoad(WebFrame*);
    void willReplaceMultipartContent(const WebFrame&);
    void didReplaceMultipartContent(const WebFrame&);
    void didFinishDocumentLoad(WebFrame&);
    void didFinishLoad(WebFrame&);
    void didSameDocumentNavigationForFrame(WebFrame&);
    void didNavigateWithinPageForFrame(WebFrame&);
    void show();
    String userAgent(const URL&) const;
    NODELETE String platformUserAgent(const URL&) const;
    bool hasCustomUserAgent() const { return m_hasCustomUserAgent; }
    WebCore::KeyboardUIMode keyboardUIMode();

    void setMainFrameDocumentVisualUpdatesAllowed(bool);

    bool hasAccessoryMousePointingDevice() const;
    NODELETE bool hoverSupportedByPrimaryPointingDevice() const;
    bool hoverSupportedByAnyAvailablePointingDevice() const;
    NODELETE std::optional<WebCore::PointerCharacteristics> pointerCharacteristicsOfPrimaryPointingDevice() const;
    OptionSet<WebCore::PointerCharacteristics> pointerCharacteristicsOfAllAvailablePointingDevices() const;

    void animationDidFinishForElement(const WebCore::Element&);

    const String& overrideContentSecurityPolicy() const LIFETIME_BOUND { return m_overrideContentSecurityPolicy; }

    WebUndoStep* webUndoStep(WebUndoStepID);
    void addWebUndoStep(WebUndoStepID, Ref<WebUndoStep>&&);
    void removeWebEditCommand(WebUndoStepID);
    void unapplyEditCommand(uint64_t sequence, WebUndoStepID, CompletionHandler<void()>&&);
    void reapplyEditCommand(uint64_t sequence, WebUndoStepID, CompletionHandler<void()>&&);
    bool isInRedo() const { return m_isInRedo; }
    void setIsInRedo(bool isInRedo) { m_isInRedo = isInRedo; }

    void closeCurrentTypingCommand();

    void setActivePopupMenu(WebPopupMenu*);

    inline void setHiddenPageDOMTimerThrottlingIncreaseLimit(Seconds);

    NODELETE WebColorChooser* activeColorChooser() const;
    NODELETE void setActiveColorChooser(WebColorChooser*);
    void didChooseColor(const WebCore::Color&);
    void didEndColorPicker();

    NODELETE void setActiveDataListSuggestionPicker(WebDataListSuggestionPicker&);
    void didSelectDataListOption(const String&);
    void didCloseSuggestions();

    NODELETE void setActiveDateTimeChooser(WebDateTimeChooser&);
    void didChooseDate(const String&);
    void didEndDateTimePicker();

    WebOpenPanelResultListener* activeOpenPanelResultListener() const LIFETIME_BOUND { return m_activeOpenPanelResultListener.get(); }
    void setActiveOpenPanelResultListener(Ref<WebOpenPanelResultListener>&&);

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&) override;

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const;

    // -- InjectedBundle methods
#if ENABLE(CONTEXT_MENUS)
    void setInjectedBundleContextMenuClient(std::unique_ptr<API::InjectedBundle::PageContextMenuClient>&&);
#endif
    void setInjectedBundleEditorClient(std::unique_ptr<API::InjectedBundle::EditorClient>&&);
    void setInjectedBundleFormClient(std::unique_ptr<API::InjectedBundle::FormClient>&&);
    void setInjectedBundlePageLoaderClient(std::unique_ptr<API::InjectedBundle::PageLoaderClient>&&);
    void setInjectedBundleResourceLoadClient(std::unique_ptr<API::InjectedBundle::ResourceLoadClient>&&);
    void setInjectedBundleUIClient(std::unique_ptr<API::InjectedBundle::PageUIClient>&&);

#if ENABLE(CONTEXT_MENUS)
    API::InjectedBundle::PageContextMenuClient& injectedBundleContextMenuClient() LIFETIME_BOUND { return *m_contextMenuClient; }
#endif
    API::InjectedBundle::EditorClient& injectedBundleEditorClient() LIFETIME_BOUND { return *m_editorClient; }
    API::InjectedBundle::FormClient& injectedBundleFormClient() LIFETIME_BOUND { return *m_formClient; }
    API::InjectedBundle::PageLoaderClient& injectedBundleLoaderClient() LIFETIME_BOUND { return *m_loaderClient; }
    API::InjectedBundle::ResourceLoadClient& injectedBundleResourceLoadClient() LIFETIME_BOUND { return *m_resourceLoadClient; }
    API::InjectedBundle::PageUIClient& injectedBundleUIClient() LIFETIME_BOUND { return *m_uiClient; }

    void replaceStringMatchesFromInjectedBundle(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly);

    void setTextIndicator(RefPtr<WebCore::TextIndicator>&&);
    void updateTextIndicator(RefPtr<WebCore::TextIndicator>&&);

    WebFrame& mainWebFrame() const LIFETIME_BOUND { return m_mainFrame; }

    // Receives the page's network interception configuration from the UI process
    // authority. Created on first use, since most pages are never inspected.
    NetworkInterceptionSink& networkInterceptionSink() LIFETIME_BOUND;
    const URL& mainFrameOpenerURL() const LIFETIME_BOUND { return m_mainFrameOpenerURL; }

    NODELETE WebCore::Frame* mainFrame() const;
    WebCore::FrameView* mainFrameView() const;
    WebCore::LocalFrameView* localMainFrameView() const;
    NODELETE RefPtr<WebCore::LocalFrame> localMainFrame() const;
    RefPtr<WebCore::Document> localTopDocument() const;

    void createRemoteSubframe(WebCore::FrameIdentifier parentID, WebCore::FrameIdentifier newChildID, const String& newChildFrameName, WebCore::ProcessIdentifier hostingProcessID, Ref<WebCore::FrameTreeSyncData>&&);

    Awaitable<std::optional<FrameTreeNodeData>> getFrameTree();
    Awaitable<URL> getBackForwardCacheEntryTopDocumentURL(WebCore::BackForwardFrameItemIdentifier);
    void didFinishLoadInAnotherProcess(WebCore::FrameIdentifier);
    void frameWasRemovedInAnotherProcess(WebCore::FrameIdentifier, CompletionHandler<void()>&&);

    void topDocumentSyncDataChangedInAnotherProcess(const WebCore::DocumentSyncSerializationData&);
    void allTopDocumentSyncDataChangedInAnotherProcess(Ref<WebCore::DocumentSyncData>&&);

    void frameTreeSyncDataChangedInAnotherProcess(WebCore::FrameIdentifier, const WebCore::FrameTreeSyncSerializationData&);
    void frameGeometryChangedInAnotherProcess(Vector<WebCore::FrameGeometryUpdate>&&);
    void allFrameTreeSyncDataChangedInAnotherProcess(WebCore::FrameIdentifier, Ref<WebCore::FrameTreeSyncData>&&);

    void broadcastFrameGeometryUpdatesIfNeeded();
    void scrollAndCallAfterRemoteParentScrolls(NOESCAPE const Function<void()>& scroll, CompletionHandler<void()>&&);
    CallbackAggregator* remoteParentScrollCallbackAggregator() const LIFETIME_BOUND { return m_remoteParentScrollCallbackAggregator.get(); }

    // Updates visible rect state (e.g. windowClipRect and exposedContentRect) in this process using
    // clipping rects from a parent frame process.
    void updateChildFrameVisibleRectsFromParentRemoteFrame(WebCore::RemoteFrame&);

    void updateRemoteIntersectionObservers();

    void updateUserActivationState(const Vector<WebCore::FrameIdentifier>&, MonotonicTime, std::optional<WebCore::UserGestureTokenIdentifier>);
    void consumeUserActivations();
    void consumeHistoryActionUserActivations();
    void revokeForcedUserActivation(WebCore::UserGestureTokenIdentifier);
    void updateLastHandledUserGestureTimestamp(const Vector<WebCore::FrameIdentifier>&, MonotonicTime);

    std::optional<WebCore::SimpleRange> currentSelectionAsRange();

    enum class ShouldPerformLayout : bool { Default, Yes };
    EditorState editorState(ShouldPerformLayout = ShouldPerformLayout::Default) const;
    void updateEditorStateAfterLayoutIfEditabilityChanged();

    // options are RenderTreeExternalRepresentationBehavior values.
    String renderTreeExternalRepresentation(unsigned options = 0) const;
    String renderTreeExternalRepresentationForPrinting() const;
    uint64_t renderTreeSize() const;

    bool isTrackingRepaints() const;
    Ref<API::Array> trackedRepaintRects();

    void executeEditingCommand(const String& commandName, const String& argument);
    void sendClose();

    bool suspendForProcessSwap();

    void sendSetWindowFrame(const WebCore::FloatRect&);

    double textZoomFactor() const;
    void didSetTextZoomFactor(double);
    double pageZoomFactor() const;
    void didSetPageZoomFactor(double);
    void windowScreenDidChange(WebCore::PlatformDisplayID, std::optional<unsigned> nominalFramesPerSecond);

    void accessibilitySettingsDidChange();
#if PLATFORM(COCOA)
    void accessibilityManageRemoteElementStatus(bool, int);
#endif
    // Called when we inherit an accessibility mode from the UI process.
    // The inheritance aspect is an important semantic, as if we inherit
    // AXThread mode, we should skip the client checks it normally does.

#if PLATFORM(MAC)
    void getAccessibilityWebProcessDebugInfo(CompletionHandler<void(WebCore::AXDebugInfo)>&&);
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    void clearAccessibilityIsolatedTree();
#endif
#endif // PLATFORM(MAC)

    void screenPropertiesDidChange(bool affectsStyle = true);

    // FIXME(site-isolation): Calls to these should be removed in favour of setting via WebPageProxy.
    void scalePage(double scale, const WebCore::IntPoint& origin);
    void scaleView(double scale);

    double pageScaleFactor() const;
    double totalScaleFactor() const;
    NODELETE double viewScaleFactor() const;

    void didScalePage(double scale, const WebCore::IntPoint& origin);
    void didScalePageInViewCoordinates(double scale, const WebCore::IntPoint& origin);
    void didScalePageRelativeToScrollPosition(double scale, const WebCore::IntPoint& origin);
    void didScaleView(double scale);

    void setUseFixedLayout(bool);
    bool useFixedLayout() const { return m_useFixedLayout; }
    bool setFixedLayoutSize(const WebCore::IntSize&);
    WebCore::IntSize fixedLayoutSize() const;

    void setDefaultUnobscuredSize(const WebCore::FloatSize&);
    void setMinimumUnobscuredSize(const WebCore::FloatSize&);
    void setMaximumUnobscuredSize(const WebCore::FloatSize&);

    NODELETE void listenForLayoutMilestones(OptionSet<WebCore::LayoutMilestone>);

    void setSuppressScrollbarAnimations(bool);
    void setScrollbarStyleOverride(std::optional<WebCore::ScrollbarStyle>);

    void setHasActiveAnimatedScrolls(bool);

    void setEnableVerticalRubberBanding(bool);
    void setEnableHorizontalRubberBanding(bool);

    void setBackgroundExtendsBeyondPage(bool);

    void setPaginationMode(WebCore::PaginationMode);
    void setPaginationBehavesLikeColumns(bool);
    void setPageLength(double);
    void setGapBetweenPages(double);

    void postInjectedBundleMessage(const String& messageName, const UserData&);

    void setUnderPageBackgroundColorOverride(WebCore::Color&&);

    void setShouldSuppressHDR(bool);

    void setUnderlayColor(const WebCore::Color& color) { m_underlayColor = color; }
    WebCore::Color underlayColor() const { return m_underlayColor; }

    void stopLoading();
    void stopLoadingDueToProcessSwap(WebCore::NavigationIdentifier);
    void releaseKeptBlobURLForNewWindowNavigation();
    NODELETE bool defersLoading() const;

    void enterAcceleratedCompositingMode(WebCore::Frame&, WebCore::GraphicsLayer*);
    void exitAcceleratedCompositingMode(WebCore::Frame&);

#if ENABLE(PDF_PLUGIN)
    void addPluginView(PluginView&);
    void removePluginView(PluginView&);
#endif

    inline bool isVisible() const;
    inline bool isVisibleOrOccluded() const;

    OptionSet<WebCore::ActivityState> activityState() const { return m_activityState; }
    bool isThrottleable() const;

#if PLATFORM(COCOA)
    const WebCore::FloatRect& windowFrameInUnflippedScreenCoordinates() const LIFETIME_BOUND { return m_windowFrameInUnflippedScreenCoordinates; }
    const WebCore::FloatRect& viewFrameInWindowCoordinates() const LIFETIME_BOUND { return m_viewFrameInWindowCoordinates; }

    bool hasCachedWindowFrame() const { return m_hasCachedWindowFrame; }

    void updateHeaderAndFooterLayersForDeviceScaleChange(float scaleFactor);

    bool isTransparentOrFullyClipped(const WebCore::Node&) const;
#endif

    enum class DidUpdateRenderingFlags {
        PaintedLayers = 1 << 0,
        NotifyUIProcess = 1 << 1,
    };
    void didUpdateRendering(OptionSet<DidUpdateRenderingFlags> = { DidUpdateRenderingFlags::PaintedLayers, DidUpdateRenderingFlags::NotifyUIProcess });

    // A "platform rendering update" here describes the work done by the system graphics framework before work is submitted to the system compositor.
    // On macOS, this is a CoreAnimation commit.
    void willStartPlatformRenderingUpdate();
    void didCompletePlatformRenderingUpdate();

#if PLATFORM(MAC)
    void setTopOverhangImage(WebImage*);
    void setBottomOverhangImage(WebImage*);

    void setUseFormSemanticContext(bool);
    void semanticContextDidChange(bool);

    void didBeginMagnificationGesture();
    void didEndMagnificationGesture();
#endif

    void setUseColorAppearance(bool useDarkAppearance, bool useElevatedUserInterfaceLevel);
    void setContentInversion(ContentInversion);

    NODELETE bool windowIsFocused() const;
    NODELETE bool windowAndWebPageAreFocused() const;

#if !PLATFORM(IOS_FAMILY)
    void setHeaderPageBanner(PageBanner*);
    NODELETE PageBanner* headerPageBanner();
    void setFooterPageBanner(PageBanner*);
    NODELETE PageBanner* footerPageBanner();

    void hidePageBanners();
    void showPageBanners();
#endif

#if PLATFORM(MAC)
    void setHeaderBannerHeight(int);
    void setFooterBannerHeight(int);
#endif

    WebCore::IntPoint screenToRootView(const WebCore::IntPoint&);
    WebCore::IntPoint rootViewToScreen(const WebCore::IntPoint&);
    WebCore::IntRect rootViewToScreen(const WebCore::IntRect&);
    WebCore::IntPoint accessibilityScreenToRootView(const WebCore::IntPoint&);
    WebCore::IntRect rootViewToAccessibilityScreen(const WebCore::IntRect&);
    // Allows remote web processes to request an asynchronous update to their screen position, computed in the UI process.
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void requestFrameScreenPosition(WebCore::FrameIdentifier);
    void scheduleAccessibilityFrameGeometryUpdate();
#endif
#if PLATFORM(IOS_FAMILY)
    void relayAccessibilityNotification(String&&, RetainPtr<NSData>&&);
    void relayAriaNotifyNotification(WebCore::AriaNotifyData&&);
    void relayLiveRegionNotification(WebCore::LiveRegionAnnouncementData&&);
    void didDisplayCaptions(Vector<String>&&);
#endif

    RefPtr<WebImage> scaledSnapshotWithOptions(const WebCore::IntRect&, double additionalScaleFactor, SnapshotOptions);

    NODELETE static const WebEvent* currentEvent();

    FindController& findController() LIFETIME_BOUND { return m_findController.get(); }
    WebFoundTextRangeController& foundTextRangeController() LIFETIME_BOUND { return m_foundTextRangeController.get(); }
#if PLATFORM(COCOA)
    FindMatchRectsCollector& findMatchRectsCollector() LIFETIME_BOUND { return m_findMatchRectsCollector.get(); }
#endif
    void setFindMatchRectsAreRequested(FindOverlayOwnerType, bool);
    void setFindMatchRectsNeedUpdate();

#if ENABLE(GEOLOCATION)
    GeolocationPermissionRequestManager& geolocationPermissionRequestManager() LIFETIME_BOUND { return m_geolocationPermissionRequestManager.get(); }
#endif

#if PLATFORM(IOS_FAMILY)
    void savePageState(WebCore::HistoryItem&);
    void restorePageState(const WebCore::HistoryItem&);
#endif

#if ENABLE(MEDIA_STREAM)
    UserMediaPermissionRequestManager& userMediaPermissionRequestManager() LIFETIME_BOUND { return m_userMediaPermissionRequestManager; }
    void captureDevicesChanged();
    void updateCaptureState(const WebCore::Document&, bool isActive, WebCore::MediaProducerMediaCaptureKind, CompletionHandler<void(std::optional<WebCore::Exception>&&)>&&);
    void voiceActivityDetected();
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    MediaKeySystemPermissionRequestManager& mediaKeySystemPermissionRequestManager() LIFETIME_BOUND { return m_mediaKeySystemPermissionRequestManager; }
#endif

    void copyLinkWithHighlight();

    void elementDidFocus(WebCore::Element&, const WebCore::FocusOptions&);
    void elementDidRefocus(WebCore::Element&, const WebCore::FocusOptions&);
    void elementDidBlur(WebCore::Element&);
    static InputType inputTypeForElement(const WebCore::Element&);
#if PLATFORM(IOS_FAMILY)
    void flushPendingFocusedElementUpdateIfNeeded();
    void focusedSelectElementDidChangeOptions(const WebCore::HTMLSelectElement&);
#endif
    void focusedElementDidChangeInputMode(WebCore::Element&, WebCore::InputMode);
    void resetFocusedElementForFrame(WebFrame*);
    void updateInputContextAfterBlurringAndRefocusingElementIfNeeded(WebCore::Element&);

    void disabledAdaptationsDidChange(const OptionSet<WebCore::DisabledAdaptations>&);
    void viewportPropertiesDidChange(const WebCore::ViewportArguments&);
    void executeEditCommandWithCallback(const String&, const String& argument, CompletionHandler<void()>&&);
    void selectAll();

    void setCanShowPlaceholder(const WebCore::ElementContext&, bool);

    bool handlesPageScaleGesture();

#if PLATFORM(COCOA)
    void insertTextPlaceholder(const WebCore::IntSize&, CompletionHandler<void(const std::optional<WebCore::ElementContext>&)>&&);
    void removeTextPlaceholder(const WebCore::ElementContext&, CompletionHandler<void()>&&);
#endif

#if PLATFORM(COCOA)
    bool shouldAllowSingleClickToChangeSelection(WebCore::Node& targetNode, const WebCore::VisibleSelection& newSelection, WebCore::MouseEventInputSource);
    HashMap<WebCore::FrameIdentifier, WebCore::AttributedString> attributedStringsForRemoteFrames(WebCore::FrameIdentifier rootFrameIdentifier, const Vector<WebCore::FrameIdentifier>&);
    void selectWithGesture(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, GestureType, GestureRecognizerState, bool isInteractingWithFocusedElement, CompletionHandler<void(SelectWithGestureResult, std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void updateFocusBeforeSelectingTextAtLocation(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&);
    static std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventDataForSelectionGesture(WebCore::LocalFrame* localRootFrame, WebCore::IntPoint pointInRootView);
    WebCore::VisiblePosition visiblePositionInFocusedNodeForPoint(const WebCore::LocalFrame&, const WebCore::IntPoint&, bool isInteractingWithFocusedElement);

    void requestPositionInformation(std::optional<WebCore::FrameIdentifier>, const InteractionInformationRequest&, CompletionHandler<void(Variant<InteractionInformationAtPosition, WebCore::RemoteUserInputEventData>&&)>&&);
    std::optional<InteractionInformationAtPosition> positionInformation(WebCore::LocalFrame&, const InteractionInformationRequest&);

    std::optional<WebCore::SimpleRange> rangeForGranularityAtPoint(WebCore::LocalFrame&, const WebCore::IntPoint&, WebCore::TextGranularity, bool isInteractingWithFocusedElement);
    void setSelectionRange(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, WebCore::TextGranularity, bool);

    void selectPositionAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, bool isInteractingWithFocusedElement, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void updateSelectionWithExtentPoint(WebCore::IntPoint, bool isInteractingWithFocusedElement, RespectSelectionAnchor, CompletionHandler<void(bool)>&&);
    void updateSelectionWithTouches(const WebCore::IntPoint&, SelectionTouch, bool baseIsStart, CompletionHandler<void(const WebCore::IntPoint&, SelectionTouch, OptionSet<SelectionFlags>)>&&);
    void updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint, WebCore::TextGranularity, bool isInteractingWithFocusedElement, TextInteractionSource, SelectionExtentAnchor, CompletionHandler<void(bool)>&&);
    void selectTextWithGranularityAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, WebCore::TextGranularity, bool isInteractingWithFocusedElement, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>, bool preventedByPage)>&&);
#endif // PLATFORM(COCOA)

#if ENABLE(TWO_PHASE_CLICKS)
    Awaitable<std::optional<WebCore::RemoteUserInputEventData>> potentialTapAtPosition(std::optional<WebCore::FrameIdentifier>, WebKit::TapIdentifier, WebCore::FloatPoint, bool shouldRequestMagnificationInformation, WebKit::WebEventInputSource);
    Awaitable<std::optional<WebCore::FrameIdentifier>> commitPotentialTap(std::optional<WebCore::FrameIdentifier>, OptionSet<WebKit::WebEventModifier>, TransactionID lastLayerTreeTransactionId, WebCore::PointerID, CompletesDoubleClick);
    void cancelPotentialTap();
    void cancelPotentialTapInFrame(WebFrame&);
    void clearPotentialTap();
    void commitPotentialTapFailed(WebCore::LocalFrame* localRootFrame);
    void didHandleTapAsHover(WebCore::Node& nodeRespondingToClick);
#if HAVE(APPKIT_GESTURES_SUPPORT)
    bool isHoverActivatedByClick(const WebCore::Node& hitNode, const WebCore::IntPoint& locationInRootView) const;
#endif
    void sendTapHighlightForNodeIfNecessary(WebKit::TapIdentifier, WebCore::Node*, WebCore::FloatPoint);
    static std::optional<WebCore::RemoteUserInputEventData> remoteUserInputEventDataForTapTarget(WebCore::LocalFrame* localRootFrame, WebCore::Node* tapTarget, const WebCore::FloatPoint& tapLocationInRootView);
    void handleSyntheticClick(std::optional<WebCore::FrameIdentifier>, WebCore::Node& nodeRespondingToClick, const WebCore::FloatPoint& location, OptionSet<WebKit::WebEventModifier>, WebCore::PointerID = WebCore::mousePointerID);
    void completeSyntheticClick(std::optional<WebCore::FrameIdentifier>, WebCore::Node& nodeRespondingToClick, const WebCore::FloatPoint& location, OptionSet<WebKit::WebEventModifier>, WebCore::SyntheticClickType, WebCore::PointerID = WebCore::mousePointerID, int clickCount = 1);
    Awaitable<std::optional<WebCore::RemoteUserInputEventData>> handleDoubleTapForDoubleClickAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, OptionSet<WebKit::WebEventModifier>, TransactionID lastLayerTreeTransactionId, WebEventInputSource, WebMouseEventSyntheticClickType);
    void invokePendingSyntheticClickCallback(WebCore::SyntheticClickResult);
#endif

#if PLATFORM(MAC)
    void setWantsSelectionGeometryUpdates(bool wantsUpdates) { m_wantsSelectionGeometryUpdates = wantsUpdates; }
    void dispatchTrackedPointerEvent(std::optional<WebCore::FrameIdentifier>, WebEventPhase, WebCore::FloatPoint locationInRootView, OptionSet<WebKit::WebEventModifier>, CompletionHandler<void(bool wasCanceled, std::optional<WebCore::RemoteUserInputEventData>)>&&);
#endif

#if PLATFORM(IOS_FAMILY)
    void textInputContextsInRect(WebCore::FloatRect, CompletionHandler<void(const Vector<WebCore::ElementContext>&)>&&);
    void focusTextInputContextAndPlaceCaret(const WebCore::ElementContext&, const WebCore::IntPoint&, CompletionHandler<void(bool)>&&);

    bool shouldRevealCurrentSelectionAfterInsertion() const { return m_shouldRevealCurrentSelectionAfterInsertion; }
    void setShouldRevealCurrentSelectionAfterInsertion(bool);

    WebCore::FloatSize screenSize() const;
    WebCore::FloatSize availableScreenSize() const;
    WebCore::FloatSize overrideScreenSize() const;
    WebCore::FloatSize overrideAvailableScreenSize() const;
    WebCore::IntDegrees deviceOrientation() const { return m_deviceOrientation; }
    void updateViewportDefaultConfiguration(bool hasMobileDoctype);

    bool screenIsBeingCaptured() const { return m_screenIsBeingCaptured; }
    void setScreenIsBeingCaptured(bool);

    void setInsertionPointColor(WebCore::Color);

    double minimumPageScaleFactor() const;
    double maximumPageScaleFactor() const;
    double maximumPageScaleFactorIgnoringAlwaysScalable() const;
    bool allowsUserScaling() const;

    void attemptSyntheticClick(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, OptionSet<WebKit::WebEventModifier>, TransactionID lastLayerTreeTransactionId, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void tapHighlightAtPosition(std::optional<WebCore::FrameIdentifier>, WebKit::TapIdentifier, const WebCore::FloatPoint&, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void didRecognizeLongPress();

    void inspectorNodeSearchMovedToPosition(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void inspectorNodeSearchEndedAtPosition(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);

    void blurFocusedElement();
    void requestFocusedElementInformation(CompletionHandler<void(const std::optional<FocusedElementInformation>&)>&&);
    void updateFocusedElementInformation();
    void selectWithTwoTouches(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint& from, const WebCore::IntPoint& to, GestureType, GestureRecognizerState, CompletionHandler<void(const WebCore::IntPoint&, GestureType, GestureRecognizerState, OptionSet<SelectionFlags>, std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void extendSelection(WebCore::TextGranularity, CompletionHandler<void()>&&);
    void extendSelectionForReplacement(CompletionHandler<void()>&&);
    void selectWordBackward();
    void moveSelectionByOffset(int32_t offset, CompletionHandler<void()>&&);
    void selectPositionAtBoundaryWithDirection(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, WebCore::TextGranularity, WebCore::SelectionDirection, bool isInteractingWithFocusedElement, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void moveSelectionAtBoundaryWithDirection(WebCore::TextGranularity, WebCore::SelectionDirection, CompletionHandler<void()>&&);
    void beginSelectionInDirection(WebCore::SelectionDirection, CompletionHandler<void(bool)>&&);
    void didReleaseAllTouchPoints();
    void clearSelectionAfterTappingSelectionHighlightIfNeeded(WebCore::FloatPoint location);
#if ENABLE(REVEAL)
    RevealItem revealItemForCurrentSelection();
    void requestRVItemInCurrentSelectedRange(CompletionHandler<void(const RevealItem&)>&&);
    void prepareSelectionForContextMenuWithLocationInView(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, CompletionHandler<void(Variant<PrepareSelectionForContextMenuResult, WebCore::RemoteUserInputEventData>&&)>&&);
#endif
    void willInsertFinalDictationResult();
    void didInsertFinalDictationResult();
    bool shouldRemoveDictationAlternativesAfterEditing() const;
    void replaceDictatedText(const String& oldText, const String& newText);
    void replaceSelectedText(const String& oldText, const String& newText);
    void requestAutocorrectionData(const String& textForAutocorrection, CompletionHandler<void(WebAutocorrectionData)>&& reply);
    void applyAutocorrection(const String& correction, const String& originalText, bool isCandidate, CompletionHandler<void(const String&)>&&);
    void syncApplyAutocorrection(const String& correction, const String& originalText, bool isCandidate, CompletionHandler<void(bool)>&&);
    void handleAutocorrectionContextRequest();
    void preemptivelySendAutocorrectionContext();
    void startInteractionWithElementContextOrPosition(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::ElementContext>&&, WebCore::IntPoint&&);
    void stopInteraction();
    void performActionOnElement(uint32_t action, const String& authorizationToken, CompletionHandler<void()>&&);
    void performActionOnElements(uint32_t action, const Vector<WebCore::ElementContext>& elements);
    void focusNextFocusedElement(bool isForward, CompletionHandler<void()>&&);
    void autofillLoginCredentials(const String&, const String&);
    void setFocusedElementValue(const WebCore::ElementContext&, const String&);
    void setFocusedElementSelectedIndex(const WebCore::ElementContext&, uint32_t index, bool allowMultipleSelection);
    void setSelectElementIsOpen(const WebCore::ElementContext&, bool isOpen);
    void setIsShowingInputViewForFocusedElement(bool);
    bool isShowingInputViewForFocusedElement() const { return m_isShowingInputViewForFocusedElement; }
    void getSelectionContext(CompletionHandler<void(const String&, const String&, const String&)>&&);
    void handleTwoFingerTapAtPoint(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, OptionSet<WebKit::WebEventModifier>, WebKit::TapIdentifier, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void getRectsForGranularityWithSelectionOffset(WebCore::TextGranularity, int32_t, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&&);
    void getRectsAtSelectionOffsetWithText(int32_t, const String&, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&&);
    void storeSelectionForAccessibility(bool);
    void requestEvasionRectsAboveSelection(std::optional<WebCore::FloatRect> selectionBoundsInMainFrameView, double pageScaleFactor, double contextMenuAreaLimit, CompletionHandler<void(const Vector<WebCore::FloatRect>&)>&&);

    void contentSizeCategoryDidChange(const String&);

    Seconds eventThrottlingDelay() const;

    void showInspectorHighlight(const WebCore::InspectorOverlay::Highlight&);
    void hideInspectorHighlight();

    void showInspectorIndication();
    void hideInspectorIndication();

    void enableInspectorNodeSearch();
    void disableInspectorNodeSearch();

    bool forceAlwaysUserScalable() const { return m_forceAlwaysUserScalable; }
    void setForceAlwaysUserScalable(bool);

    void updateSelectionWithDelta(int64_t locationDelta, int64_t lengthDelta, CompletionHandler<void()>&&);
    void requestDocumentEditingContext(WebKit::DocumentEditingContextRequest&&, CompletionHandler<void(WebKit::DocumentEditingContext&&)>&&);
    bool shouldDrawVisuallyContiguousBidiSelection() const;
#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(COCOA)
    void updateSelectionAppearance();
    void scheduleEditorStateUpdateForSelectionGeometry();
    void scheduleEditorStateUpdateAfterAnimationIfNeeded(const WebCore::Element&);
    WebCore::RenderObject* rendererForSelectionAutoscroll(WebCore::LocalFrame&) const;
    void startAutoscrollAtPosition(const WebCore::FloatPoint&, CompletionHandler<void(bool)>&&);
    void cancelAutoscroll();
#endif
#if PLATFORM(MAC)
    void updateSelectionAutoscroll(WebCore::LocalFrame&, const WebCore::IntPoint& pointInRootView);
#endif

    void willChangeSelectionForAccessibility() { m_isChangingSelectionForAccessibility = true; }
    void didChangeSelectionForAccessibility() { m_isChangingSelectionForAccessibility = false; }

#if PLATFORM(IOS_FAMILY) && ENABLE(IOS_TOUCH_EVENTS)
    void dispatchAsynchronousTouchEvents(UniqueRef<Vector<TouchEventData, 1>>&&);
    void cancelAsynchronousTouchEvents(UniqueRef<Vector<TouchEventData, 1>>&&);
#endif

    bool hasRichlyEditableSelection() const;

    enum class LayerTreeFreezeReason {
        PageTransition                   = 1 << 0,
        BackgroundApplication            = 1 << 1,
        ProcessSuspended                 = 1 << 2,
        PageSuspended                    = 1 << 3,
        Printing                         = 1 << 4,
        ProcessSwap                      = 1 << 5,
        SwipeAnimation                   = 1 << 6,
        DocumentVisualUpdatesNotAllowed  = 1 << 7,
#if ENABLE(QUICKLOOK_FULLSCREEN)
        OutOfProcessFullscreen           = 1 << 8,
#endif
    };
    void freezeLayerTree(LayerTreeFreezeReason);
    void unfreezeLayerTree(LayerTreeFreezeReason);

    void updateFrameScrollingMode(WebCore::FrameIdentifier, WebCore::ScrollbarMode);

    void markLayersVolatile(CompletionHandler<void(bool)>&& completionHandler = { });
    void cancelMarkLayersVolatile();

    void swipeAnimationDidStart();
    void swipeAnimationDidEnd();

    NotificationPermissionRequestManager* notificationPermissionRequestManager();

    void pageDidScroll();

#if ENABLE(CONTEXT_MENUS)
    WebContextMenu& contextMenu() LIFETIME_BOUND;
#if HAVE(APPKIT_GESTURES_SUPPORT)
    std::optional<ContextMenuForDragRequestIdentifier> contextMenuForDragRequestID() const { return m_contextMenuForDragRequestID; }
#endif
    RefPtr<WebContextMenu> contextMenuAtPointInWindow(WebCore::FrameIdentifier, const WebCore::DoublePoint&);
#endif

    static bool canHandleRequest(const WebCore::ResourceRequest&);

    class SandboxExtensionTracker {
    public:
        ~SandboxExtensionTracker();

        void invalidate();

        void beginLoad(SandboxExtensionHandle&&);
        void beginReload(WebFrame*, SandboxExtensionHandle&&);
        void willPerformLoadDragDestinationAction(RefPtr<SandboxExtension>&& pendingDropSandboxExtension);
        void didStartProvisionalLoad(WebCore::LocalFrame&);
        void didCommitProvisionalLoad(WebFrame*);
        void didFailProvisionalLoad(WebFrame*);

    private:
        void setPendingProvisionalSandboxExtension(RefPtr<SandboxExtension>&&);
        bool shouldReuseCommittedSandboxExtension(WebCore::LocalFrame&);

        RefPtr<SandboxExtension> m_pendingProvisionalSandboxExtension;
        RefPtr<SandboxExtension> m_provisionalSandboxExtension;
        RefPtr<SandboxExtension> m_committedSandboxExtension;
    };

    SandboxExtensionTracker& sandboxExtensionTracker() LIFETIME_BOUND { return m_sandboxExtensionTracker; }

#if PLATFORM(GTK) || PLATFORM(WPE)
    void cancelComposition(const String& text);
    void deleteSurrounding(int64_t offset, unsigned characterCount);
#endif

#if PLATFORM(GTK)
    void collapseSelectionInFrame(WebCore::FrameIdentifier);
    void showEmojiPicker(WebCore::LocalFrame&);
#endif

    void didApplyStyle();
    void didScrollSelection();
    void didChangeSelection(WebCore::LocalFrame&);
    void didChangeContents();
    void discardedComposition(const WebCore::Document&);
    void canceledComposition();
    void didUpdateComposition();
    void didEndUserTriggeredSelectionChanges();

    void navigateServiceWorkerClient(WebCore::ScriptExecutionContextIdentifier, const URL&, CompletionHandler<void(WebCore::ScheduleLocationChangeResult)>&&);

#if PLATFORM(COCOA)
    enum class ShouldInitializeNSAccessibility : bool { No, Yes };
    void platformInitializeAccessibility(ShouldInitializeNSAccessibility);
    void registerUIProcessAccessibilityTokens(WebCore::AccessibilityRemoteToken elementToken, WebCore::AccessibilityRemoteToken windowToken);
    void registerRemoteFrameAccessibilityTokens(pid_t, WebCore::AccessibilityRemoteToken, WebCore::FrameIdentifier);
    NODELETE WKAccessibilityWebPageObject* accessibilityRemoteObject();
    // Returns the mock element serving the local root frame that contains this frame. When several
    // cross-site frames share one Web process they are each a root frame of this page, and each
    // needs its own mock element; accessibilityRemoteObject() alone can't tell them apart.
    WKAccessibilityWebPageObject* accessibilityRemoteObjectForFrame(WebCore::LocalFrame&);
    // Returns the element serving this root frame, creating it if the UI process hasn't bound the
    // frame yet, so that the element's identity never depends on registration order.
    WKAccessibilityWebPageObject* ensureRemoteFrameAccessibilityElement(WebCore::FrameIdentifier);
    WebCore::IntPoint remoteFrameOffsetInMainFrame();
    WebCore::IntPoint mainFrameCoordinatesToRootView(WebCore::IntPoint) const;
    void createMockAccessibilityElement(pid_t);
    RetainPtr<WKAccessibilityWebPageObject> createMockAccessibilityElementWithPresenter(pid_t);
    void sendAccessibilityTokenIfNeeded();
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    void cacheAXPosition(const WebCore::FloatPoint&);
    void cacheAXSize(const WebCore::IntSize&);
    void setIsolatedTreeForFrame(WebCore::LocalFrame&, Ref<WebCore::AXIsolatedTree>&&);
    RefPtr<WebCore::AXIsolatedTree> isolatedTreeForFrame(WebCore::LocalFrame&);
#endif
    NSObject *accessibilityObjectForMainFramePlugin();
    bool shouldFallbackToWebContentAXObjectForMainFramePlugin() const;
    const WebCore::FloatPoint& accessibilityPosition() const LIFETIME_BOUND { return m_accessibilityPosition; }

    void setTextAsync(const String&);
    void insertTextAsync(const String& text, const EditingRange& replacementRange, InsertTextOptions&&);
    void hasMarkedText(CompletionHandler<void(bool)>&&);
    void isMarkedTextRequiredForComposition(CompletionHandler<void(bool)>&&);
    void getMarkedRangeAsync(CompletionHandler<void(const EditingRange&)>&&);
    void getSelectedRangeAsync(CompletionHandler<void(const EditingRange&, const EditingRange&)>&&);
    void characterIndexForPointAsync(const WebCore::IntPoint&, CompletionHandler<void(uint64_t)>&&);
    void firstRectForCharacterRangeAsync(const EditingRange&, CompletionHandler<void(const WebCore::IntRect&, const EditingRange&)>&&);
    void setCompositionAsync(const String& text, const Vector<WebCore::CompositionUnderline>&, const Vector<WebCore::CompositionHighlight>&, const HashMap<String, Vector<WebCore::CharacterRange>>&, const EditingRange& selectionRange, const EditingRange& replacementRange);
    void setWritingSuggestion(const String& text, const EditingRange& selection);
    void confirmCompositionAsync();

    void readSelectionFromPasteboard(const String& pasteboardName, CompletionHandler<void(bool&&)>&&);
    void getStringSelectionForPasteboard(CompletionHandler<void(String&&)>&&);
    void getDataSelectionForPasteboard(const String pasteboardType, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void shouldDelayWindowOrderingEvent(std::optional<WebCore::FrameIdentifier>, Ref<WebKit::WebMouseEvent>&&, CompletionHandler<void(Variant<bool, WebCore::RemoteUserInputEventData>&&)>&&);
    bool performNonEditingBehaviorForSelector(const String&, WebCore::KeyboardEvent*);

#if ENABLE(MULTI_REPRESENTATION_HEIC)
    void insertMultiRepresentationHEIC(std::span<const uint8_t>, const String&);
#endif

    void insertDictatedTextAsync(const String& text, const EditingRange& replacementRange, const Vector<WebCore::DictationAlternative>& dictationAlternativeLocations, InsertTextOptions&&);
    void addDictationAlternative(const String& text, WebCore::DictationContext, CompletionHandler<void(bool)>&&);
    void dictationAlternativesAtSelection(CompletionHandler<void(Vector<WebCore::DictationContext>&&)>&&);
    void clearDictationAlternatives(Vector<WebCore::DictationContext>&&);
    void setDictationStreamingOpacity(const String& hypothesisText, WebCore::CharacterRange streamingRangeInHypothesis, float opacity);
    void clearDictationStreamingOpacity();
#endif // PLATFORM(COCOA)

#if PLATFORM(MAC)
    void setCaretAnimatorType(WebCore::CaretAnimatorType);
    void setCaretBlinkingSuspended(bool);
    void attributedSubstringForCharacterRangeAsync(const EditingRange&, CompletionHandler<void(const WebCore::AttributedString&, const EditingRange&)>&&);
    void requestAcceptsFirstMouse(std::optional<WebCore::FrameIdentifier>, int eventNumber, Ref<WebKit::WebMouseEvent>&&);
#endif

#if PLATFORM(COCOA)
    void replaceSelectionWithPasteboardData(const Vector<String>& types, std::span<const uint8_t>);
#endif

#if ENABLE(IMAGE_ANALYSIS)
    void replaceImageForRemoveBackground(const WebCore::ElementContext&, const Vector<String>& types, std::span<const uint8_t>);
#endif

    void setCompositionForTesting(const String& compositionString, uint64_t from, uint64_t length, bool suppressUnderline, const Vector<WebCore::CompositionHighlight>&, const HashMap<String, Vector<WebCore::CharacterRange>>&);
    bool hasCompositionForTesting();
    void confirmCompositionForTesting(const String& compositionString);
    String frameTextForTestingIncludingSubframes(bool includingSubframes);

#if PLATFORM(COCOA)
    bool isSpeaking();

    void performDictionaryLookupForSelection(WebCore::LocalFrame&, const WebCore::VisibleSelection&, WebCore::TextIndicatorPresentationTransition);
#endif

    bool isStoppingLoadingDueToProcessSwap() const { return m_isStoppingLoadingDueToProcessSwap; }
    void keepBlobURLAliveForNewWindowNavigation(URL&&, std::optional<WebCore::SecurityOriginData>&&);

    NODELETE bool isIOSurfaceLosslessCompressionEnabled() const;

    NODELETE bool isSmartInsertDeleteEnabled();
    NODELETE void setSmartInsertDeleteEnabled(bool);

    NODELETE bool isSelectTrailingWhitespaceEnabled() const;
    NODELETE void setSelectTrailingWhitespaceEnabled(bool);

    void replaceSelectionWithText(WebCore::LocalFrame*, const String&, WebCore::EditAction);
    void clearSelection();
    void restoreSelectionInFocusedEditableElement();

#if ENABLE(DRAG_SUPPORT) && (PLATFORM(GTK) || PLATFORM(WPE))
    void performDragControllerAction(DragControllerAction, const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragOperation> draggingSourceOperationMask, WebCore::SelectionData&&, OptionSet<WebCore::DragApplicationFlags>, CompletionHandler<void(std::optional<WebCore::DragOperation>, WebCore::DragHandlingMethod, bool, unsigned, WebCore::IntRect, WebCore::IntRect, std::optional<WebCore::RemoteUserInputEventData>)>&&);
#endif

#if ENABLE(DRAG_SUPPORT) && !PLATFORM(GTK) && !PLATFORM(WPE)
    void performDragControllerAction(std::optional<WebCore::FrameIdentifier>, DragControllerAction, WebCore::DragData&&, CompletionHandler<void(std::optional<WebCore::DragOperation>, WebCore::DragHandlingMethod, bool, unsigned, WebCore::IntRect, WebCore::IntRect, std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void performDragOperation(std::optional<WebCore::FrameIdentifier>, WebCore::DragData&&, SandboxExtension::Handle&&, Vector<SandboxExtension::Handle>&&,  CompletionHandler<void(DragOperationResult dragOperationResult)>&&);
#endif

#if ENABLE(DRAG_SUPPORT)
    void dragEnded(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint clientPosition, WebCore::IntPoint globalPosition, OptionSet<WebCore::DragOperation>, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void dragSourceEnded(WebCore::FrameIdentifier, WebCore::IntPoint clientPositionInMainFrameView, WebCore::IntPoint globalPosition, OptionSet<WebCore::DragOperation>);

    void willPerformLoadDragDestinationAction();
    void mayPerformUploadDragDestinationAction();

    void willStartDrag() { ASSERT(!m_isStartingDrag); m_isStartingDrag = true; }
    void didStartDrag(std::optional<WebCore::FrameIdentifier>);
    void dragCancelled(std::optional<WebCore::FrameIdentifier>);
    OptionSet<WebCore::DragSourceAction> allowedDragSourceActions() const { return m_allowedDragSourceActions; }
#if ENABLE(MODEL_PROCESS)
    void modelDragEnded(WebCore::NodeIdentifier);
#endif
#endif

#if ENABLE(MODEL_PROCESS)
    void requestInteractiveModelElementAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint clientPosition, WebCore::IntPoint interactionLocation, CompletionHandler<void(WebCore::InteractiveModelElementHitTestResult&&)>&&);
    void stageModeSessionDidBegin(std::optional<WebCore::FrameIdentifier>, WebCore::NodeIdentifier, const WebCore::TransformationMatrix&);
    void stageModeSessionDidUpdate(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::NodeIdentifier>, const WebCore::TransformationMatrix&);
    void stageModeSessionDidEnd(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::NodeIdentifier>);
#if ENABLE(SPATIAL_PORTAL)
    void setPortalInteractionRegionContexts(WebCore::PlatformLayerIdentifier, Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&&);
    Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>> portalInteractionRegionContexts(WebCore::PlatformLayerIdentifier) const;
#endif
#endif

    void beginPrinting(WebCore::FrameIdentifier, const PrintInfo&);
    void beginPrintingDuringDOMPrintOperation(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo) { beginPrinting(frameID, printInfo); }
    void endPrinting(CompletionHandler<void()>&& = [] { });
    void endPrintingDuringDOMPrintOperation(CompletionHandler<void()>&& completionHandler) { endPrinting(WTF::move(completionHandler)); }
    void computePagesForPrinting(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(const Vector<WebCore::IntRect>&, double, const WebCore::FloatBoxExtent&)>&&);
    void computePagesForPrintingDuringDOMPrintOperation(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, CompletionHandler<void(const Vector<WebCore::IntRect>&, double, const WebCore::FloatBoxExtent&)>&& completionHandler) { computePagesForPrinting(frameID, printInfo, WTF::move(completionHandler)); }
    void computePagesForPrintingImpl(WebCore::FrameIdentifier, const PrintInfo&, Vector<WebCore::IntRect>& pageRects, double& totalScaleFactor, WebCore::FloatBoxExtent& computedMargin);
    static float totalScaleFactorForPrinting(WebCore::PrintContext&, const PrintInfo&);
#if PLATFORM(COCOA)
    void drawToPDF(const std::optional<WebCore::FloatRect>&, bool allowTransparentBackground,  CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void drawRectToImage(WebCore::FrameIdentifier, const PrintInfo&, const WebCore::IntRect&, const WebCore::IntSize&, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&&);
    void drawRectToImageDuringDOMPrintOperation(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, const WebCore::IntRect& rect, const WebCore::IntSize& imageSize, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&& completionHandler) { drawRectToImage(frameID, printInfo, rect, imageSize, WTF::move(completionHandler)); }
    void drawPagesToPDF(WebCore::FrameIdentifier, const PrintInfo&, uint32_t first, uint32_t count, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void drawPagesToPDFDuringDOMPrintOperation(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, uint32_t first, uint32_t count, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&& completionHandler) { drawPagesToPDF(frameID, printInfo, first, count, WTF::move(completionHandler)); }
    void drawPagesToPDFImpl(WebCore::FrameIdentifier, const PrintInfo&, uint32_t first, uint32_t count, RefPtr<WebCore::SharedBuffer>& pdfPageData);

    WebCore::FloatRect printedPageMediaBox(const PrintInfo&);
    void drawPrintContextPagesToGraphicsContext(WebCore::GraphicsContext&, const WebCore::FloatRect& mediaBox, uint32_t first, uint32_t count);

    void drawPrintingRectToSnapshot(RemoteSnapshotIdentifier, WebCore::FrameIdentifier, const PrintInfo&, const WebCore::IntRect&, const WebCore::IntSize&, CompletionHandler<void(bool)>&&);
    void drawPrintingRectToSnapshotDuringDOMPrintOperation(RemoteSnapshotIdentifier snapshotIdentifier, WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, const WebCore::IntRect& rect, const WebCore::IntSize& imageSize, CompletionHandler<void(bool)>&& completionHandler) { drawPrintingRectToSnapshot(snapshotIdentifier, frameID, printInfo, rect, imageSize, WTF::move(completionHandler)); }
    void drawPrintingPagesToSnapshot(RemoteSnapshotIdentifier, WebCore::FrameIdentifier, const PrintInfo&, uint32_t first, uint32_t count, CompletionHandler<void(bool)>&&);
    void drawPrintingPagesToSnapshotDuringDOMPrintOperation(RemoteSnapshotIdentifier snapshotIdentifier, WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, uint32_t first, uint32_t count, CompletionHandler<void(bool)>&& completionHandler) { drawPrintingPagesToSnapshot(snapshotIdentifier, frameID, printInfo, first, count, WTF::move(completionHandler)); }
#endif

#if PLATFORM(IOS_FAMILY)
    void computePagesForPrintingiOS(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(uint64_t, const WebCore::FloatBoxExtent&)>&&);
    void drawToPDFiOS(WebCore::FrameIdentifier, const PrintInfo&, uint64_t, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void drawToImage(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&)>&&);

    void drawPrintingPagesToSnapshotiOS(RemoteSnapshotIdentifier, WebCore::FrameIdentifier, const PrintInfo&, uint64_t, CompletionHandler<void(bool)>&&);
    void drawPrintingToSnapshotiOS(RemoteSnapshotIdentifier, WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(bool)>&&);
#endif

#if PLATFORM(GTK)
    void drawPagesForPrinting(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(std::optional<WebCore::SharedMemoryHandle>&&, WebCore::ResourceError&&)>&&);
    void drawPagesForPrintingDuringDOMPrintOperation(WebCore::FrameIdentifier frameID, const PrintInfo& printInfo, CompletionHandler<void(std::optional<WebCore::SharedMemoryHandle>&&, WebCore::ResourceError&&)>&& completionHandler) { drawPagesForPrinting(frameID, printInfo, WTF::move(completionHandler)); }
#endif

    // Starts the process of drawing the whole page to a snapshot.
    // The completion is either error or rect of the content. If the nullopt rect was passed in, the snapshot rect is resolved from the content.
    void drawToSnapshot(const std::optional<WebCore::FloatRect>&, bool allowTransparentBackground, RemoteSnapshotIdentifier, CompletionHandler<void(bool)>&&);

    // Submessage for a frame delivered during web page snapshot draw.
    void drawFrameToSnapshot(WebCore::FrameIdentifier, const WebCore::IntRect& rectRelativeToVisibleContent, RemoteSnapshotIdentifier, WebCore::RenderingMode, const WebCore::FloatSize& scale, SelectionInSnapshot);

    void addResourceRequest(WebCore::ResourceLoaderIdentifier, const WebCore::ResourceRequest&, const WebCore::DocumentLoader*, WebCore::LocalFrame*);
    void removeResourceRequest(WebCore::ResourceLoaderIdentifier, WebCore::LocalFrame*);

    void setMediaVolume(float);
    void setMuted(WebCore::MediaProducerMutedStateFlags, CompletionHandler<void()>&&);
    void setMayStartMediaWhenInWindow(bool);
    void stopMediaCapture(WebCore::MediaProducerMediaCaptureKind, CompletionHandler<void()>&&);

    void updateMainFrameScrollOffsetPinning();

    bool mainFrameHasCustomContentProvider() const;

    void mainFrameDidLayout();

    bool canRunBeforeUnloadConfirmPanel() const { return m_canRunBeforeUnloadConfirmPanel; }
    void setCanRunBeforeUnloadConfirmPanel(bool canRunBeforeUnloadConfirmPanel) { m_canRunBeforeUnloadConfirmPanel = canRunBeforeUnloadConfirmPanel; }

    bool canRunModal() const { return m_canRunModal; }
    void setCanRunModal(bool canRunModal) { m_canRunModal = canRunModal; }

    void runModal();

    void setDeviceScaleFactor(float);
    NODELETE float deviceScaleFactor() const;

#if USE(GRAPHICS_LAYER_TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)
    void setIntrinsicDeviceScaleFactor(float f) { m_intrinsicDeviceScaleFactor = f; }
    float intrinsicDeviceScaleFactor() const { return m_intrinsicDeviceScaleFactor; }
#endif

    void updateRenderingWithForcedRepaintWithoutCallback();

    void unmarkAllMisspellings();
    void unmarkAllBadGrammar();

#if PLATFORM(COCOA)
    void handleAlternativeTextUIResult(const String&);
#endif

    void handleWheelEvent(WebCore::FrameIdentifier, Ref<WebWheelEvent>&&, const OptionSet<WebCore::WheelEventProcessingSteps>&, std::optional<bool> willStartSwipe, CompletionHandler<void(std::optional<WebCore::ScrollingNodeID>, std::optional<WebCore::WheelScrollGestureState>, bool handled, std::optional<WebCore::RemoteUserInputEventData>)>&&);
    std::pair<WebCore::HandleUserInputEventResult, OptionSet<WebCore::EventHandling>> wheelEvent(const WebCore::FrameIdentifier&, const WebWheelEvent&, OptionSet<WebCore::WheelEventProcessingSteps>);

    void wheelEventHandlersChanged(bool);
    void recomputeShortCircuitHorizontalWheelEventsState();
    bool pageContainsAnyHorizontalScrollbars() const;

#if ENABLE(MAC_GESTURE_EVENTS)
    void gestureEvent(WebCore::FrameIdentifier, const WebGestureEvent&, CompletionHandler<void(std::optional<WebEventType>, bool, std::optional<WebCore::RemoteUserInputEventData>)>&&);
#endif

#if PLATFORM(IOS_FAMILY)
    void setDeviceOrientation(WebCore::IntDegrees);
    void dynamicViewportSizeUpdate(const DynamicViewportSizeUpdate&);
    void setUnobscuredSafeAreaInsets(const WebCore::FloatBoxExtent&);
    bool scaleWasSetByUIProcess() const { return m_scaleWasSetByUIProcess; }
    void willStartUserTriggeredZooming();
    void didEndUserTriggeredZooming();
    void applicationWillResignActive();
    void applicationDidEnterBackground(bool isSuspendedUnderLock);
    void applicationDidFinishSnapshottingAfterEnteringBackground();
    void applicationWillEnterForeground(bool isSuspendedUnderLock);
    void applicationDidBecomeActive();
    void applicationDidEnterBackgroundForMedia(bool isSuspendedUnderLock);
    void applicationWillEnterForegroundForMedia(bool isSuspendedUnderLock);

    bool platformPrefersTextLegibilityBasedZoomScaling() const;

    void hardwareKeyboardAvailabilityChanged(HardwareKeyboardState);
    bool hardwareKeyboardIsAttached() const { return m_keyboardIsAttached; }

    void updateStringForFind(const String&);

    bool canShowWhileLocked() const;

    void shouldDismissKeyboardAfterTapAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::FloatPoint, std::optional<float> unobscuredContentWidth, CompletionHandler<void(Variant<bool, WebCore::RemoteUserInputEventData>&&)>&&);
#endif

#if ENABLE(CONTENT_CHANGE_OBSERVER)
    void didFinishContentChangeObserving(WebCore::FrameIdentifier, WebCore::ContentChange);
#endif

    void processWillSuspend();
    void processDidResume();
    bool didReceiveRemoteCommand(WebCore::PlatformMediaSessionRemoteControlCommandType, const WebCore::PlatformMediaSessionRemoteCommandArgument&, std::optional<WebCore::MediaSessionIdentifier> targetSession);

#if PLATFORM(COCOA)
    void processSystemWillSleep() const;
    void processSystemDidWake() const;
#endif

#if ENABLE(META_VIEWPORT)
    void setViewportConfigurationViewLayoutSize(const WebCore::FloatSize&, double layoutSizeScaleFactorFromClient, double minimumEffectiveDeviceWidth);
    void setOverrideViewportArguments(const std::optional<WebCore::ViewportArguments>&);
    const WebCore::ViewportConfiguration& viewportConfiguration() const LIFETIME_BOUND { return m_viewportConfiguration; }

    void setUseTestingViewportConfiguration(bool useTestingViewport) { m_useTestingViewportConfiguration = useTestingViewport; }
    bool isUsingTestingViewportConfiguration() const { return m_useTestingViewportConfiguration; }
#endif

#if ENABLE(UI_SIDE_COMPOSITING)
    std::optional<float> scaleFromUIProcess(const VisibleContentRectUpdateInfo&) const;
    void updateVisibleContentRects(const VisibleContentRectUpdateInfo&, MonotonicTime oldestTimestamp);
    bool hasStablePageScaleFactor() const { return m_hasStablePageScaleFactor; }
    double minimumPageScaleFactorForUIProcessScale() const;
    double maximumPageScaleFactorForUIProcessScale() const;
#endif

#if ENABLE(IOS_TOUCH_EVENTS)
    std::expected<bool, WebCore::RemoteFrameGeometryTransformer> dispatchTouchEvent(WebCore::FrameIdentifier, const WebTouchEvent&);
#elif ENABLE(COORDINATED_TOUCH_EVENTS)
    bool dispatchTouchEvent(Ref<WebTouchEvent>&&);
#endif

    bool shouldUseCustomContentProviderForResponse(const WebCore::ResourceResponse&);

#if PLATFORM(COCOA)
    bool pdfPluginEnabled() const { return m_pdfPluginEnabled; }
    void setPDFPluginEnabled(bool enabled) { m_pdfPluginEnabled = enabled; }

    bool selectionFlippingEnabled() const { return m_selectionFlippingEnabled; }
    void setSelectionFlippingEnabled(bool enabled) { m_selectionFlippingEnabled = enabled; }

    std::optional<double> dataDetectionReferenceDate() const { return m_dataDetectionReferenceDate; }
#endif

    bool mainFrameIsScrollable() const { return m_mainFrameIsScrollable; }

    void setAlwaysShowsHorizontalScroller(bool);
    void setAlwaysShowsVerticalScroller(bool);

    bool alwaysShowsHorizontalScroller() const { return m_alwaysShowsHorizontalScroller; };
    bool alwaysShowsVerticalScroller() const { return m_alwaysShowsVerticalScroller; };

    void scrollToRect(const WebCore::FloatRect& targetRect, const WebCore::FloatPoint& origin);
    void setContentOffset(std::optional<int> x, std::optional<int> y, WebCore::ScrollIsAnimated);
    void scrollToEdge(WebCore::RectEdges<bool>, WebCore::ScrollIsAnimated);

    void setMinimumSizeForAutoLayout(const WebCore::IntSize&);
    WebCore::IntSize minimumSizeForAutoLayout() const { return m_minimumSizeForAutoLayout; }

    void setSizeToContentAutoSizeMaximumSize(const WebCore::IntSize&);
    WebCore::IntSize sizeToContentAutoSizeMaximumSize() const { return m_sizeToContentAutoSizeMaximumSize; }

    void setAutoSizingShouldExpandToViewHeight(bool shouldExpand);
    bool autoSizingShouldExpandToViewHeight() { return m_autoSizingShouldExpandToViewHeight; }

    void setViewportSizeForCSSViewportUnits(std::optional<WebCore::FloatSize>);
    std::optional<WebCore::FloatSize> viewportSizeForCSSViewportUnits() const { return m_viewportSizeForCSSViewportUnits; }

    void setViewportSegments(const WebCore::ViewportSegments&);

    bool canShowMIMEType(const String& MIMEType) const;
    bool canShowResponse(const WebCore::ResourceResponse&) const;

    void addTextCheckingRequest(TextCheckerRequestID, Ref<WebCore::TextCheckingRequest>&&);
    void didFinishCheckingText(TextCheckerRequestID, const Vector<WebCore::TextCheckingResult>&);
    void didCancelCheckingText(TextCheckerRequestID);

#if ENABLE(DATA_DETECTION)
    void setDataDetectionResults(NSArray *);
    void detectDataInAllFrames(OptionSet<WebCore::DataDetectorType>, CompletionHandler<void(DataDetectionResult&&)>&&);
    void removeDataDetectedLinks(CompletionHandler<void(DataDetectionResult&&)>&&);
    void handleClickForDataDetectionResult(const WebCore::DataDetectorElementInfo&, const WebCore::IntPoint&);
#endif

    NODELETE WebCore::ScrollPinningBehavior scrollPinningBehavior();
    void setScrollPinningBehavior(WebCore::ScrollPinningBehavior);

    std::optional<WebCore::ScrollbarOverlayStyle> scrollbarOverlayStyle() { return m_scrollbarOverlayStyle; }
    void setScrollbarOverlayStyle(std::optional<WebCore::ScrollbarOverlayStyle> scrollbarStyle);

    Ref<WebCore::DocumentLoader> createDocumentLoader(WebCore::LocalFrame&, WebCore::ResourceRequest&&, WebCore::SubstituteData&&, WebCore::ResourceRequest&&);
    Ref<WebCore::DocumentLoader> createDocumentLoader(WebCore::LocalFrame&, WebCore::ResourceRequest&&, WebCore::SubstituteData&&);
    void updateCachedDocumentLoader(WebCore::DocumentLoader&, WebCore::LocalFrame&);

    void getBytecodeProfile(CompletionHandler<void(const String&)>&&);
    void getSamplingProfilerOutput(CompletionHandler<void(const String&)>&&);

#if ENABLE(SERVICE_CONTROLS) || ENABLE(TELEPHONE_NUMBER_DETECTION)
    void handleTelephoneNumberClick(const String& number, const WebCore::IntPoint&, const WebCore::IntRect&);
    void handleSelectionServiceClick(WebCore::FrameIdentifier, WebCore::FrameSelection&, const Vector<String>& telephoneNumbers, const WebCore::IntPoint&);
    bool handleImageServiceClick(WebCore::FrameIdentifier, const WebCore::IntPoint&, WebCore::HTMLImageElement&);
    bool handlePDFServiceClick(WebCore::FrameIdentifier, const WebCore::IntPoint&, WebCore::HTMLAttachmentElement&);
#endif

    void didChangeScrollOffsetForFrame(WebCore::LocalFrame&);

    void setMainFrameProgressCompleted(bool completed) { m_mainFrameProgressCompleted = completed; }
    bool shouldDispatchFakeMouseMoveEvents() const { return m_shouldDispatchFakeMouseMoveEvents; }
    bool takeShouldConsiderEnhancedSecurityForInsecureResponseForCurrentNavigation() { return std::exchange(m_shouldConsiderEnhancedSecurityForInsecureResponseForCurrentNavigation, false); }

    void postMessage(const String& messageName, API::Object* messageBody);
    void postSynchronousMessageForTesting(const String& messageName, API::Object* messageBody, RefPtr<API::Object>& returnData);
    void postMessageIgnoringFullySynchronousMode(const String& messageName, API::Object* messageBody);

#if PLATFORM(GTK) || PLATFORM(WPE)
    void setInputMethodState(WebCore::Element*);
    void focusedElementDidChangeReadOnly(WebCore::Element&);
    void focusedElementDidChangeType(WebCore::Element&);
#endif

    void imageOrMediaDocumentSizeChanged(const WebCore::IntSize&);

#if ENABLE(MEDIA_STREAM) && USE(GSTREAMER)
    void setOrientationForMediaCapture(uint64_t rotation);
    void setMockCaptureDevicesInterrupted(bool isCameraInterrupted, bool isMicrophoneInterrupted);
    void triggerMockCaptureConfigurationChange(bool forCamera, bool forMicrophone, bool forDisplay);
#endif

    void addUserScript(String&& source, InjectedBundleScriptWorld&, WebCore::UserContentInjectedFrames = WebCore::UserContentInjectedFrames::InjectInAllFrames, WebCore::UserScriptInjectionTime = WebCore::UserScriptInjectionTime::DocumentStart, WebCore::UserContentMatchParentFrame = WebCore::UserContentMatchParentFrame::Never);
    void addUserStyleSheet(const String& source, WebCore::UserContentInjectedFrames);
    void injectUserStyleSheetsScopedToThisPage();
    void removeAllUserContent();

    void dispatchDidReachLayoutMilestone(OptionSet<WebCore::LayoutMilestone>);

    void didRestoreScrollPosition();

    NODELETE bool isControlledByAutomation() const;
    NODELETE void setControlledByAutomation(bool);
#if ENABLE(WEBDRIVER_BIDI)
    const BidiPreloadScripts& bidiPreloadScripts() const LIFETIME_BOUND { return m_bidiPreloadScripts; }
    void setBidiPreloadScripts(BidiPreloadScripts&&);
    void clearBidiPreloadScripts(const String& sessionIdentifier);
#endif
    void setNetworkInterception(Inspector::NetworkInterception&&, CompletionHandler<void()>&&);
    void resolveNetworkInterception(WebCore::ResourceLoaderIdentifier, Inspector::NetworkInterceptOwner, Inspector::NetworkInterceptionPhase, Inspector::NetworkInterceptionResolution&&);
    void setResourceCachingDisabledByAutomation(bool);

    void connectInspector(Inspector::FrontendChannel::ConnectionType);
    void disconnectInspector();
    void sendMessageToTargetBackend(const String& message);
    void setInspectorShowRulers(bool);

    void insertNewlineInQuotedContent();

#if USE(OS_STATE)
    WallTime loadCommitTime() const { return m_loadCommitTime; }
#endif

#if ENABLE(GAMEPAD)
    void gamepadActivity(const Vector<std::optional<GamepadData>>&, WebCore::EventMakesGamepadsVisible);
    void gamepadsRecentlyAccessed();
#if PLATFORM(VISION)
    void allowGamepadAccess();
#endif
#endif

#if ENABLE(POINTER_LOCK)
    void didAcquirePointerLock();
    void didNotAcquirePointerLock();
    void didLosePointerLock();
#endif

    void didGetLoadDecisionForIcon(bool decision, CallbackID, CompletionHandler<void(const IPC::SharedBufferReference&)>&&);

#if PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)
    void didConcludeEditDrag();
    void didConcludeDrop();
#endif

    void didFinishLoadingImageForElement(WebCore::HTMLImageElement&);

#if ENABLE(MODEL_PROCESS)
    void setHasModelElement(bool);
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void enterVolumetricSceneForElement(WebCore::Element&, CompletionHandler<void(bool)>&&);
    void exitVolumetricSceneForElement(WebCore::Element&);
    void reconnectVolumetricSceneForElement(WebCore::Element&);
    void dismissVolumetricScenesForDetachedElements();
    void volumetricSceneAsTextForTesting(const WebCore::Element&, CompletionHandler<void(String&&)>&&);

    void volumetricSceneDidClose(WebCore::NodeIdentifier);
    void updateVolumetricSceneSize(WebCore::NodeIdentifier, WebCore::FloatSize volumeSizeInMeters);
    void updateVolumetricSceneHitSphere(WebCore::ModelPlayer&, const WebCore::FloatPoint3D& center, float radius);
    void updateVolumetricSceneContentSize(WebCore::ModelPlayer&, const WebCore::FloatSize&);
    void setVolumetricSceneInteractionRegionContexts(WebCore::NodeIdentifier, Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&&);
    std::optional<Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>> volumetricSceneInteractionRegionContexts(const WebCore::ModelPlayer&) const;
#endif

    WebURLSchemeHandlerProxy* urlSchemeHandlerForScheme(StringView);
    void stopAllURLSchemeTasks();

    std::optional<double> cpuLimit() const { return m_cpuLimit; }

#if ENABLE(PDF_PLUGIN)
    static PluginView* focusedPluginViewForFrame(WebCore::LocalFrame&);
    NODELETE static PluginView* pluginViewForFrame(WebCore::LocalFrame*);
    PluginView* mainFramePlugIn() const;
#endif

    void themeColorChanged() { m_pendingThemeColorChange = true; }
#if PLATFORM(MAC) || PLATFORM(WPE) || PLATFORM(GTK)
    void flushPendingThemeColorChange();
#endif

    void pageExtendedBackgroundColorDidChange() { m_pendingPageExtendedBackgroundColorChange = true; }
    void flushPendingPageExtendedBackgroundColorChange();

    void sampledPageTopColorChanged() { m_pendingSampledPageTopColorChange = true; }
    void flushPendingSampledPageTopColorChange();

#if __has_include(<WebKitAdditions/WebPageAdditions.h>)
#include <WebKitAdditions/WebPageAdditions.h>
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void allowImmersiveElement(CompletionHandler<void(bool)>&&);
    void presentImmersiveElement(WebCore::ImmersiveElement&, CompletionHandler<void(bool)>&&);
    void dismissImmersiveElement(CompletionHandler<void()>&&);
    void exitImmersive(CompletionHandler<void()>&&);
    bool allowsImmersiveEnvironments() const;
#endif

    void flushPendingEditorStateUpdate();

    void loadAndDecodeImage(WebCore::ResourceRequest&&, std::optional<WebCore::FloatSize> sizeConstraint, uint64_t, CompletionHandler<void(std::expected<Ref<WebCore::ShareableBitmap>, WebCore::ResourceError>&&)>&&);
#if PLATFORM(COCOA)
    void getInformationFromImageData(const Vector<uint8_t>&, CompletionHandler<void(std::expected<std::pair<String, Vector<WebCore::IntSize>>, WebCore::ImageDecodingError>&&)>&&);
    void getImageMetadata(const Vector<uint8_t>&, CompletionHandler<void(std::expected<Vector<std::pair<String, float>>, WebCore::ImageDecodingError>&&)>&&);
    void createBitmapsFromImageData(Ref<WebCore::SharedBuffer>&&, const Vector<unsigned>&, CompletionHandler<void(Vector<Ref<WebCore::ShareableBitmap>>&&)>&&);
    void decodeImageData(Ref<WebCore::SharedBuffer>&&, std::optional<WebCore::FloatSize>, CompletionHandler<void(RefPtr<WebCore::ShareableBitmap>&&)>&&);
#endif

    void hasStorageAccess(WebCore::RegistrableDomain&& subFrameDomain, WebCore::RegistrableDomain&& topFrameDomain, WebFrame&, CompletionHandler<void(bool)>&&);
    void requestStorageAccess(WebCore::RegistrableDomain&& subFrameDomain, WebCore::RegistrableDomain&& topFrameDomain, WebFrame&, WebCore::StorageAccessScope, WebCore::HasUserGestureOrNoUserGestureRequired, CompletionHandler<void(WebCore::RequestStorageAccessResult)>&&);
    void setLoginStatus(WebCore::LocalFrame&, WebCore::RegistrableDomain&&, WebCore::IsLoggedIn, CompletionHandler<void()>&&);
    void isLoggedIn(WebCore::RegistrableDomain&&, CompletionHandler<void(bool)>&&);
    void didDetectPossibleLogin(WebCore::LocalFrame&, LoginDetectionMethod);
    bool hasPageLevelStorageAccess(const WebCore::RegistrableDomain& topLevelDomain, const WebCore::RegistrableDomain& resourceDomain) const;
    void addDomainWithPageLevelStorageAccess(const WebCore::RegistrableDomain& topLevelDomain, const WebCore::RegistrableDomain& resourceDomain);
    void clearPageLevelStorageAccess();
    void revokeFrameSpecificStorageAccess();
    void wasLoadedWithDataTransferFromPrevalentResource();
    void didLoadFromRegistrableDomain(WebCore::RegistrableDomain&&);
    void clearLoadedSubresourceDomains();
    void getLoadedSubresourceDomains(CompletionHandler<void(Vector<WebCore::RegistrableDomain>)>&&);
    NODELETE const HashSet<WebCore::RegistrableDomain>& loadedSubresourceDomains() const LIFETIME_BOUND;

#if ENABLE(DEVICE_ORIENTATION)
    void shouldAllowDeviceOrientationAndMotionAccess(WebCore::FrameIdentifier, FrameInfoData&&, bool mayPrompt, CompletionHandler<void(WebCore::DeviceOrientationOrMotionPermissionState)>&&);
    void clearDeviceOrientationAndMotionPermissions();
#endif

    void showShareSheet(WebCore::ShareDataWithParsedURL&&, CompletionHandler<void(bool)>&& callback);
    void showContactPicker(WebCore::ContactsRequestData&&, CompletionHandler<void(std::optional<Vector<WebCore::ContactInfo>>&&)>&&);

#if ENABLE(WEB_AUTHN)
    void showDigitalCredentialsChooser(std::optional<WebCore::FrameIdentifier>, const WebCore::DigitalCredentialsRequestData&, CompletionHandler<void(std::expected<WebCore::DigitalCredentialsResponseData, WebCore::ExceptionData>&&)>&&);
    void dismissDigitalCredentialsChooser(CompletionHandler<void(bool)>&&);
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    void insertAttachment(const String& identifier, std::optional<uint64_t>&& fileSize, const String& fileName, const String& contentType, CompletionHandler<void()>&&);
    void updateAttachmentAttributes(const String& identifier, std::optional<uint64_t>&& fileSize, const String& contentType, const String& fileName, const IPC::SharedBufferReference& associatedElementData, CompletionHandler<void()>&&);
#endif

#if ENABLE(APPLICATION_MANIFEST)
    void getApplicationManifest(CompletionHandler<void(const std::optional<WebCore::ApplicationManifest>&)>&&);
#endif

    void getTextFragmentMatch(CompletionHandler<void(const String&)>&&);

#if USE(WPE_RENDERER)
    UnixFileDescriptor hostFileDescriptor() const { return m_hostFileDescriptor.duplicate(); }
#endif

    NODELETE void updateCurrentModifierState(OptionSet<WebCore::PlatformEventModifier> modifiers);

    inline UserContentControllerIdentifier userContentControllerIdentifier() const;
    RefPtr<InjectedBundleScriptWorld> scriptWorldForContentWorld(const ContentWorldData&);

#if ENABLE(WK_WEB_EXTENSIONS)
    WebExtensionControllerProxy* webExtensionControllerProxy() const
    {
#if PLATFORM(COCOA)
        return m_webExtensionController.get();
#else
        return nullptr;
#endif
    }
#endif

    WebCore::UserInterfaceLayoutDirection userInterfaceLayoutDirection() const { return m_userInterfaceLayoutDirection; }

    bool isSuspended() const { return m_isSuspended; }

    bool dispatchMessage(IPC::Connection&, IPC::Decoder&);

    template<typename T>
    SendSyncResult<T> sendSyncWithDelayedReply(T&& message, OptionSet<IPC::SendSyncOption> sendSyncOptions = { })
    {
        cancelCurrentInteractionInformationRequest();
        return sendSync(std::forward<T>(message), Seconds::infinity(), sendSyncOptions);
    }

    WebCore::DOMPasteAccessResponse requestDOMPasteAccess(WebCore::DOMPasteAccessCategory, WebCore::FrameIdentifier, const String& originIdentifier);
    WebCore::IntRect rectForElementAtInteractionLocation() const;

    const std::optional<WebCore::Color>& backgroundColor() const LIFETIME_BOUND { return m_backgroundColor; }
    WebCore::Color effectiveBackgroundColor() const;

    void suspendAllMediaBuffering();
    void resumeAllMediaBuffering();

    void configureLoggingChannel(const String&, WTFLogChannelState, WTFLogLevel);

    RefPtr<WebCore::Element> elementForContext(const WebCore::ElementContext&) const;
    std::optional<WebCore::ElementContext> contextForElement(const WebCore::Element&) const;

    void startTextManipulations(Vector<WebCore::TextManipulationControllerExclusionRule>&&, bool includesSubframes, CompletionHandler<void()>&&);
    void completeTextManipulation(const Vector<WebCore::TextManipulationItem>&, CompletionHandler<void(const WebCore::TextManipulationControllerManipulationResult&)>&&);

#if ENABLE(APPLE_PAY)
    NODELETE WebPaymentCoordinator* paymentCoordinator();
#endif

#if ENABLE(PLATFORM_DRIVEN_TEXT_CHECKING)
    TextCheckingControllerProxy& textCheckingController() LIFETIME_BOUND { return m_textCheckingControllerProxy.get(); }
#endif

#if PLATFORM(COCOA)
    NODELETE void setRemoteObjectRegistry(WebRemoteObjectRegistry*);
    NODELETE WebRemoteObjectRegistry* remoteObjectRegistry();
#endif

    WebPageProxyIdentifier webPageProxyIdentifier() const { return m_webPageProxyIdentifier; }

    NODELETE void scheduleIntrinsicContentSizeUpdate(const WebCore::IntSize&);
    void flushPendingIntrinsicContentSizeUpdate();
    void updateIntrinsicContentSizeIfNeeded(const WebCore::IntSize&);

    void scheduleFullEditorStateUpdate();

    bool userIsInteracting() const { return m_userIsInteracting; }
    void setUserIsInteracting(bool userIsInteracting) { m_userIsInteracting = userIsInteracting; }

    static void adjustSettingsForLockdownMode(WebCore::Settings&, const WebPreferencesStore*);

#if PLATFORM(COCOA)
    // These include layout overflow for overflow:visible elements, but exclude borders.
    static WebCore::IntRect absoluteInteractionBounds(const WebCore::Node&);
    static WebCore::IntRect rootViewInteractionBounds(const WebCore::Node&);
    static WebCore::IntRect mainFrameViewInteractionBounds(const WebCore::Node&);

    static WebCore::IntPoint constrainPoint(const WebCore::IntPoint&, const WebCore::LocalFrame&, const WebCore::Element& focusedElement);

    static bool isAssistableElement(WebCore::Element&);

    static RefPtr<WebCore::HTMLAnchorElement> containingLinkAnchorElement(WebCore::Element&);
#endif

#if PLATFORM(IOS_FAMILY)
    // This excludes layout overflow, includes borders.
    static WebCore::IntRect mainFrameViewBounds(const WebCore::Node&);

    void setSceneIdentifier(String&&);
#endif // PLATFORM(IOS_FAMILY)

#if USE(QUICK_LOOK)
    void didStartLoadForQuickLookDocumentInMainFrame(const String& fileName, const String& uti);
    void didFinishLoadForQuickLookDocumentInMainFrame(const WebCore::FragmentedSharedBuffer&);
    void requestPasswordForQuickLookDocumentInMainFrame(const String& fileName, CompletionHandler<void(const String&)>&&);
#endif

    const AtomString& overriddenMediaType() const LIFETIME_BOUND { return m_overriddenMediaType; }
    void setOverriddenMediaType(const String&);

    void updateCORSDisablingPatterns(Vector<String>&&);

#if ENABLE(IPC_TESTING_API)
    bool ipcTestingAPIEnabled() const { return m_ipcTestingAPIEnabled; }
    uint64_t webPageProxyID() const { return messageSenderDestinationID(); }
    VisitedLinkTableIdentifier visitedLinkTableID() const { return m_visitedLinkTableID; }
#endif

    void getProcessDisplayName(CompletionHandler<void(String&&)>&&);

    WebCore::AllowsContentJavaScript allowsContentJavaScriptFromMostRecentNavigation() const { return m_allowsContentJavaScriptFromMostRecentNavigation; }
    void setAllowsContentJavaScriptFromMostRecentNavigation(WebCore::AllowsContentJavaScript allows) { m_allowsContentJavaScriptFromMostRecentNavigation = allows; }

#if ENABLE(APP_BOUND_DOMAINS)
    void notifyPageOfAppBoundBehavior();
    void setIsNavigatingToAppBoundDomain(std::optional<NavigatingToAppBoundDomain>, WebFrame&);
    bool needsInAppBrowserPrivacyQuirks() { return m_needsInAppBrowserPrivacyQuirks; }
#endif

#if ENABLE(MEDIA_USAGE)
    void addMediaUsageManagerSession(WebCore::MediaSessionIdentifier, const String&, const URL&);
    void updateMediaUsageManagerSessionState(WebCore::MediaSessionIdentifier, const WebCore::MediaUsageInfo&);
    void removeMediaUsageManagerSession(WebCore::MediaSessionIdentifier);
#endif

    void isPlayingMediaDidChange(WebCore::MediaProducerMediaStateFlags);

    std::pair<URL, WebCore::DidFilterLinkDecoration> applyLinkDecorationFilteringWithResult(const URL&, WebCore::LinkDecorationFilteringTrigger);
    URL applyLinkDecorationFiltering(const URL& url, WebCore::LinkDecorationFilteringTrigger trigger) { return applyLinkDecorationFilteringWithResult(url, trigger).first; }
    URL adjustedLinkComponentsParametersForAdvancedPrivacyProtections(const URL&, const URL& navigationSourceURL);

#if ENABLE(IMAGE_ANALYSIS)
    void requestTextRecognition(WebCore::Element&, WebCore::TextRecognitionOptions&&, CompletionHandler<void(RefPtr<WebCore::Element>&&)>&& = { });
    void updateWithTextRecognitionResult(const WebCore::TextRecognitionResult&, const WebCore::ElementContext&, const WebCore::FloatPoint& location, CompletionHandler<void(TextRecognitionUpdateResult)>&&);
    void startVisualTranslation(const String& sourceLanguageIdentifier, const String& targetLanguageIdentifier);
#endif

    void setDisplayedTranslationLocaleIdentifier(String&&);

    void requestImageBitmap(const WebCore::ElementContext&, CompletionHandler<void(std::optional<WebCore::ShareableBitmap::Handle>&&, const String& sourceMIMEType)>&&);

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS) && USE(UICONTEXTMENU)
    void showMediaControlsContextMenu(WebCore::FloatRect&&, Vector<WebCore::MediaControlsContextMenuItem>&&, WebCore::HTMLMediaElementIdentifier, CompletionHandler<void(WebCore::MediaControlsContextMenuItem::ID)>&&);
#endif // ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS) && USE(UICONTEXTMENU)

#if USE(GRAPHICS_LAYER_TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)
    uint64_t nativeWindowHandle() { return m_nativeWindowHandle; }
#endif

    static void updatePreferencesGenerated(const WebPreferencesStore&);
    static void updateSettingsGenerated(const WebPreferencesStore&, WebCore::Settings&);
    // Applies the preferences to the settings of a page, also of the pages of the shared and service workers.
    static void updateSettings(const WebPreferencesStore&, WebCore::Settings&);

#if ENABLE(GPU_PROCESS)
    void gpuProcessConnectionDidBecomeAvailable(GPUProcessConnection&);
    void gpuProcessConnectionWasDestroyed();
    RemoteRenderingBackendProxy& ensureRemoteRenderingBackendProxy() LIFETIME_BOUND;
#endif

#if ENABLE(MODEL_PROCESS)
    void modelProcessConnectionDidBecomeAvailable(ModelProcessConnection&);
#endif

    void createTextFragmentDirectiveFromSelection(CompletionHandler<void(URL&&)>&&);
    void getTextFragmentRanges(CompletionHandler<void(const Vector<EditingRange>&&)>&&);

#if ENABLE(APP_HIGHLIGHTS)
    NODELETE WebCore::CreateNewGroupForHighlight highlightIsNewGroup() const;
    NODELETE WebCore::HighlightRequestOriginatedInApp highlightRequestOriginatedInApp() const;
    WebCore::HighlightVisibility appHighlightsVisiblility() const { return m_appHighlightsVisible; }

    void createAppHighlightInSelectedRange(WebCore::FrameIdentifier, WebCore::CreateNewGroupForHighlight, WebCore::HighlightRequestOriginatedInApp, CompletionHandler<void(WebCore::AppHighlight&&)>&&);
    void restoreAppHighlightsAndScrollToIndex(Vector<WebCore::SharedMemoryHandle>&&, const std::optional<unsigned> index);
    void setAppHighlightsVisibility(const WebCore::HighlightVisibility);
#endif

    void didAddOrRemoveViewportConstrainedObjects();

#if PLATFORM(IOS_FAMILY)
    void dispatchWheelEventWithoutScrolling(WebCore::FrameIdentifier, Ref<WebWheelEvent>&&, CompletionHandler<void(bool, std::optional<WebCore::RemoteUserInputEventData>)>&&);
#endif

#if ENABLE(PDF_PLUGIN)
    bool shouldUsePDFPlugin(const String& contentType, StringView path) const;
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    void createMediaSessionCoordinator(const String&, CompletionHandler<void(bool)>&&);
#endif

    void setLastNavigationWasAppInitiated(bool wasAppBound) { m_lastNavigationWasAppInitiated = wasAppBound; }
    void lastNavigationWasAppInitiated(CompletionHandler<void(bool)>&&);

    bool isParentProcessAWebBrowser() const;

    void textAutosizingUsesIdempotentModeChanged();

#if ENABLE(META_VIEWPORT)
    double baseViewportLayoutSizeScaleFactor() const { return m_baseViewportLayoutSizeScaleFactor; }
#endif

#if ENABLE(WEBXR)
    PlatformXRSystemProxy& xrSystemProxy() LIFETIME_BOUND;
#endif

    void prepareToRunModalJavaScriptDialog();

#if ENABLE(IMAGE_ANALYSIS) && ENABLE(VIDEO)
    void beginTextRecognitionForVideoInElementFullScreen(const WebCore::HTMLVideoElement&);
    void cancelTextRecognitionForVideoInElementFullScreen();
#endif

#if ENABLE(IMAGE_ANALYSIS)
    void shouldAllowRemoveBackground(const WebCore::ElementContext&, CompletionHandler<void(bool)>&&) const;
#endif

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    void setIsWindowResizingEnabled(bool);
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    void setInteractionRegionsEnabled(bool);
#endif

    bool needsScrollGeometryUpdates() { return m_needsScrollGeometryUpdates; }
    void setNeedsScrollGeometryUpdates(bool needsUpdates) { m_needsScrollGeometryUpdates = needsUpdates; }

    NODELETE void startDeferringResizeEvents();
    void flushDeferredResizeEvents();

    NODELETE void startDeferringScrollEvents();
    void flushDeferredScrollEvents();

    NODELETE void startDeferringIntersectionObservations();
    void flushDeferredIntersectionObservations();

    void flushDeferredDidReceiveMouseEvent();

    void generateTestReport(String&& message, String&& group);

    NODELETE bool isUsingUISideCompositing() const;

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    void updateImageAnimationEnabled();
    void pauseAllAnimations(CompletionHandler<void()>&&);
    void playAllAnimations(CompletionHandler<void()>&&);
    void isAnyAnimationAllowedToPlayDidChange(bool /* anyAnimationCanPlay */);
#endif

#if ENABLE(ACCESSIBILITY_VIDEO_AUTOPLAY_CONTROL)
    void updateVideoAutoplayPreviewsEnabled();
#endif

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    void updatePrefersNonBlinkingCursor();
#endif

    bool shouldSkipDecidePolicyForResponse(const WebCore::ResourceResponse&) const;
    void setSkipDecidePolicyForResponseIfPossible(bool value) { m_skipDecidePolicyForResponseIfPossible = value; }

#if PLATFORM(IOS_FAMILY)
    bool isInStableState() const { return m_isInStableState; }
#endif

    WebCore::FloatSize screenSizeForFingerprintingProtections(const WebCore::LocalFrame&, WebCore::FloatSize defaultSize) const;

    const Logger& logger() const;
    NODELETE uint64_t logIdentifier() const;

#if (PLATFORM(GTK) || PLATFORM(WPE)) && (USE(GBM) || OS(ANDROID))
    const Vector<RendererBufferFormat>& preferredBufferFormats() const LIFETIME_BOUND { return m_preferredBufferFormats; }
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    const String& mediaPlaybackEnvironment() const LIFETIME_BOUND { return m_mediaPlaybackEnvironment; }
    const String& mediaPlaybackEnvironmentURL() const LIFETIME_BOUND { return m_mediaPlaybackEnvironmentURL; }
    void setMediaPlaybackEnvironment(const String& environment, const String& environmentURL);
    const String& displayCaptureEnvironment() const LIFETIME_BOUND { return m_displayCaptureEnvironment; }
    void setDisplayCaptureEnvironment(const String&);
#endif

#if ENABLE(WRITING_TOOLS)
    void proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(const WebCore::WritingTools::TextSuggestionID&, WebCore::IntRect);

    void proofreadingSessionUpdateStateForSuggestionWithID(WebCore::WritingTools::TextSuggestionState, const WebCore::WritingTools::TextSuggestionID&);

    void addTextAnimationForAnimationID(const WTF::UUID&, const WebCore::TextAnimationData&, const RefPtr<WebCore::TextIndicator>, CompletionHandler<void(WebCore::TextAnimationRunMode)>&& = { });

    void removeTextAnimationForAnimationID(const WTF::UUID&);

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
    void addTextEffectForID(const WTF::UUID&, WebCore::TextEffectData&&, RefPtr<WebCore::TextIndicator>&&, RefPtr<WebCore::TextIndicator>&&);
    void removeTextEffectForID(const WTF::UUID&);
#endif

    void removeInitialTextAnimationForActiveWritingToolsSession();
    void addInitialTextAnimationForActiveWritingToolsSession();
    void addSourceTextAnimationForActiveWritingToolsSession(const WTF::UUID& sourceAnimationUUID, const WTF::UUID& destinationAnimationUUID, bool finished, const WebCore::CharacterRange&, const String&, CompletionHandler<void(WebCore::TextAnimationRunMode)>&&);
    void addDestinationTextAnimationForActiveWritingToolsSession(Markable<WTF::UUID> sourceAnimationUUID, Markable<WTF::UUID> destinationAnimationUUID, const std::optional<WebCore::CharacterRange>&, const String&);
    void saveSnapshotOfTextPlaceholderForAnimation(const WebCore::SimpleRange&);
    void clearAnimationsForActiveWritingToolsSession();
    void showWritingToolsAffordance();

    bool writingToolsAvailable() const { return m_writingToolsAvailable; }
    void setWritingToolsAvailable(bool);

    void createTextIndicatorForTextAnimationID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);

    void didEndPartialIntelligenceTextAnimation();
#endif

#if PLATFORM(COCOA)
    void createTextIndicatorForElementWithID(const String& elementID, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
#endif

    void startObservingNowPlayingMetadata();
    void stopObservingNowPlayingMetadata();

    void didAdjustVisibilityWithSelectors(Vector<String>&&);

    void takeSnapshotForTargetedElement(WebCore::NodeIdentifier, WebCore::ScriptExecutionContextIdentifier, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void takeRemoteSnapshotForTargetedElement(WebCore::NodeIdentifier, WebCore::ScriptExecutionContextIdentifier, RemoteSnapshotIdentifier, CompletionHandler<void(bool)>&&);
    void snapshotCSSPageBoxesForTesting(const WebCore::IntSize& defaultPageBoxSize, int defaultPageMargin, Vector<std::pair<unsigned, unsigned>>&& pageRanges, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void remoteSnapshotCSSPageBoxesForTesting(const WebCore::IntSize& defaultPageBoxSize, int defaultPageMargin, Vector<std::pair<unsigned, unsigned>>&& pageRanges, RemoteSnapshotIdentifier, CompletionHandler<void(bool)>&&);

    OptionSet<LayerTreeFreezeReason> layerTreeFreezeReasons() const { return m_layerTreeFreezeReasons; }

#if ENABLE(CONTEXT_MENUS)
    void showContextMenuFromFrame(const FrameInfoData&, const ContextMenuContextData&, const UserData&);
#endif
    void loadRequest(LoadParameters&&);

    void setObscuredContentInsets(const WebCore::FloatBoxExtent&);

#if HAVE(NSREFRESHCONTROLLER)
    void setHasRefreshController(bool);
#endif

    void updateOpener(WebCore::FrameIdentifier, std::optional<WebCore::FrameIdentifier>);
    void setFramePrinting(WebCore::FrameIdentifier, bool printing, WebCore::FloatSize pageSize, WebCore::FloatSize originalPageSize, float maximumShrinkRatio, WebCore::AdjustViewSize shouldAdjustViewSize);

    WebHistoryItemClient& historyItemClient() const LIFETIME_BOUND { return m_historyItemClient.get(); }

    bool isAlwaysOnLoggingAllowed() const;

    void callAfterPendingSyntheticClick(CompletionHandler<void(WebCore::SyntheticClickResult)>&&);

    void didDispatchClickEvent(const WebCore::PlatformMouseEvent&, WebCore::Node&);

    bool isClosed() const { return m_isClosed; }

#if HAVE(AUDIT_TOKEN)
    void setPresentingApplicationAuditTokenAndBundleIdentifier(CoreIPCAuditToken&&, String&& bundleIdentifier);
#endif

    void didProgrammaticallyClearTextFormControl(const WebCore::HTMLTextFormControlElement&);

#if USE(UICONTEXTMENU)
    void willBeginContextMenuInteraction();
    void didEndContextMenuInteraction();
    bool hasActiveContextMenuInteraction() const { return m_hasActiveContextMenuInteraction; }
#endif

    bool shouldSendConsoleLogsToUIProcessForTesting() const { return m_shouldSendConsoleLogsToUIProcessForTesting; }

    void setNeedsFixedContainerEdgesUpdate() { m_needsFixedContainerEdgesUpdate = true; }
    bool samplesFixedContainerEdges() const { return !m_fixedContainerEdgeSampling.isEmpty(); }
    Vector<std::pair<WebCore::FrameIdentifier, WebCore::FixedContainerEdges>> sampleFixedContainerEdges(const Vector<WebCore::FrameIdentifier>& rootsWithLayerChanges);

    RefPtr<WebCore::MediaSessionManagerInterface> mediaSessionManager() const;
    NODELETE WebCore::MediaSessionManagerInterface* mediaSessionManagerIfExists() const;

#if ENABLE(MODEL_ELEMENT)
    NODELETE bool shouldDisableModelLoadDelaysForTesting() const;
#endif

    std::unique_ptr<FrameInfoData> takeMainFrameNavigationInitiator();

#if PLATFORM(MAC)
    void setOverflowHeightForTopScrollEdgeEffect(double value) { m_overflowHeightForTopScrollEdgeEffect = value; }
#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    void setFullScreenTitlebarOverlayIsDisplayed(bool fullScreenTitlebarOverlayIsDisplayed) { m_fullScreenTitlebarOverlayIsDisplayed = fullScreenTitlebarOverlayIsDisplayed; }
#endif
#endif

    RefPtr<WebCore::ShareableBitmap> shareableBitmapSnapshotForNode(WebCore::Node&);
    RefPtr<WebCore::ShareableBitmap> shareableBitmapForNodeIncludingOffscreen(WebCore::Node&);

    void paintRemoteFrameContents(WebCore::FrameIdentifier, const WebCore::IntRect&, WebCore::GraphicsContext&);
#if ENABLE(GPU_PROCESS) && ENABLE(PDF_PLUGIN)
    bool recordPDFPageIntoRemoteSnapshot(WebCore::GraphicsContext&, PDFPluginIdentifier, NOESCAPE const Function<RefPtr<WebCore::SharedBuffer>()>& documentData, unsigned pageIndex, const WebCore::FloatRect& pageRect, WebCore::ImageBuffer& fallback);
#endif

#if ENABLE(GPU_PROCESS)
    // Frames hosted elsewhere that paint calls into record themselves into the same snapshot. The
    // root of the snapshot creates it; a frame asked to paint into one records into what exists.
    // False if another recording is already painting into this page.
    enum class RemoteSnapshotRole : bool { Frame, Root };
    // A root is drawn at rootSize, which is unused for a frame. The recording is drawn at scale: paint sees
    // it in the CTM, so that it rasterizes at the resolution of the output, but it is not recorded.
    bool recordRemoteSnapshot(RemoteSnapshotIdentifier, WebCore::FrameIdentifier, RemoteSnapshotRole, WebCore::RenderingMode, const WebCore::FloatRect& initialClip, const WebCore::FloatSize& scale, const WebCore::FloatSize& rootSize, Ref<MainRunLoopSuccessCallbackAggregator>&&, NOESCAPE const Function<void(WebCore::GraphicsContext&)>& paint);
    // For the reply to a request to record the root of a snapshot the UI process minted. The UI process
    // may be blocked waiting for the snapshot in the GPU process, where it cannot hear of the root
    // failing, so the GPU process is told directly.
    static CompletionHandler<void(bool)> failRemoteSnapshotIfRootFails(RemoteSnapshotIdentifier, CompletionHandler<void(bool)>&&);
#endif

#if ENABLE(VIDEO)
    void setCaptionDisplaySettingsPreviewProfileID(const String&);
    void showCaptionDisplaySettingsPreview(WebCore::HTMLMediaElementIdentifier);
    void hideCaptionDisplaySettingsPreview(WebCore::HTMLMediaElementIdentifier);
#endif

    bool isPopup() const { return m_isPopup; }

    RefPtr<WebCore::Element> focusedElement() const { return m_focusedElement; }

#if HAVE(SANDBOX_STATE_FLAGS)
    static void setHasLaunchedWebContentProcess();
#endif

private:
    WebPage(WebCore::PageIdentifier, WebPageCreationParameters&&);

    void constructFrameTree(WebFrame& parent, const FrameTreeCreationParameters&);
#if ENABLE(PDF_PLUGIN)
    bool frameHasPDFPlugin(WebCore::LocalFrame&) const;
    void updateFrameHasPDFPlugin(WebCore::FrameIdentifier);
#endif

    void stopLoadingInRootFrames(WebCore::AbortOngoingNavigation);

    void updateThrottleState();

    // IPC::MessageSender
    IPC::Connection* messageSenderConnection() const override;
    uint64_t messageSenderDestinationID() const override;

    void platformInitialize(const WebPageCreationParameters&);
    void platformDetach();
    void getPlatformEditorState(WebCore::LocalFrame&, EditorState&) const;
    bool requiresPostLayoutDataForEditorState(const WebCore::LocalFrame&) const;
    void platformWillPerformEditingCommand();
    void sendEditorStateUpdate();

    void getPlatformEditorStateCommon(WebCore::LocalFrame&, EditorState&) const;
    void clipAndMapSelectionClipRectsForSubframe(WebCore::LocalFrame&, EditorState&) const;

    void updateSizeForCSSDefaultViewportUnits();
    void updateSizeForCSSSmallViewportUnits();
    void updateSizeForCSSLargeViewportUnits();

    RefPtr<WebCore::LocalFrame> localRootFrame(std::optional<WebCore::FrameIdentifier>);

#if PLATFORM(IOS_FAMILY)
    std::optional<FocusedElementInformation> focusedElementInformation();
    std::optional<FocusedElementInformation> focusedElementInformationWithoutLayout(WebCore::Element&);
    void generateSyntheticEditingCommand(SyntheticEditingCommandType);
    void setSelectedRangeDispatchingSyntheticMouseEventsIfNeeded(const WebCore::SimpleRange&, WebCore::Affinity);
    void dispatchSyntheticMouseEventsForSelectionGesture(SelectionTouch, const WebCore::IntPoint&);
    void resetLastSelectedReplacementRangeIfNeeded();

    void sendPositionInformation(InteractionInformationAtPosition&&);
    WebAutocorrectionContext autocorrectionContext();
    bool applyAutocorrectionInternal(const String& correction, const String& originalText, bool isCandidate);
    void clearSelectionAfterTapIfNeeded();
    void scheduleLayoutViewportHeightExpansionUpdate();
    void computeEnclosingLayerID(EditorState&, const WebCore::VisibleSelection&) const;
    bool mainFramePlugInDefersScalingToViewport() const;
    bool mainFramePlugInRejectsZeroViewLayoutSizeUpdates() const;

    void addTextInteractionSources(OptionSet<TextInteractionSource>);
    void removeTextInteractionSources(OptionSet<TextInteractionSource>);
#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    void setLinkDecorationFilteringData(Vector<WebCore::LinkDecorationFilteringData>&&);
    void setAllowedQueryParametersForAdvancedPrivacyProtections(Vector<WebCore::LinkDecorationFilteringData>&&);
    void setDocumentURLMutationData(Vector<WebCore::DocumentURLMutationData>&&);
#endif

#if ENABLE(META_VIEWPORT)
    void resetViewportDefaultConfiguration(WebFrame* mainFrame);
    enum class ZoomToInitialScale : bool { No, Yes };
    void viewportConfigurationChanged(ZoomToInitialScale = ZoomToInitialScale::No);
    bool shouldIgnoreMetaViewport() const;
    WebCore::ViewportScaleLimits mainFrameViewportScaleLimits() const;
#endif

    void textAutoSizingAdjustmentTimerFired();
    void resetIdempotentTextAutosizingIfNeeded(double previousInitialScale);
    void updateTextAutosizingEnablementFromInitialScale(double);
    void resetTextAutosizing();
    void scheduleTextAutosizingResetAfterLayout();

#if ENABLE(VIEWPORT_RESIZING)
    void shrinkToFitContent(ZoomToInitialScale = ZoomToInitialScale::No);
#endif

#if PLATFORM(IOS_FAMILY)
    void updateLayoutViewportHeightExpansionTimerFired();
#endif

    void addReasonsToDisallowLayoutViewportHeightExpansion(OptionSet<DisallowLayoutViewportHeightExpansionReason>);
    void removeReasonsToDisallowLayoutViewportHeightExpansion(OptionSet<DisallowLayoutViewportHeightExpansionReason>);

#if PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)
    Awaitable<DragInitiationResult> requestDragStart(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint clientPosition, WebCore::IntPoint globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask);
    Awaitable<DragInitiationResult> requestAdditionalItemsForDragSession(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint clientPosition, WebCore::IntPoint globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask);
    void insertDroppedImagePlaceholders(const Vector<WebCore::IntSize>&, CompletionHandler<void(const Vector<WebCore::IntRect>&, RefPtr<WebCore::TextIndicator>)>&& reply);
    void computeAndSendEditDragSnapshot();
#endif

#if !PLATFORM(COCOA) && !PLATFORM(WPE)
    static const char* interpretKeyEvent(const WebCore::KeyboardEvent*);
#endif

    bool handleKeyEventByRelinquishingFocusToChrome(const WebCore::KeyboardEvent&);

#if PLATFORM(MAC)
    bool executeKeypressCommandsInternal(const Vector<WebCore::KeypressCommand>&, WebCore::KeyboardEvent*);
    void updateScrollerPairsForScrollbarStyleOverride();
    void sendFrameInspectorHighlights();
#endif

    void testProcessIncomingSyncMessagesWhenWaitingForSyncReply(CompletionHandler<void(bool)>&&);

    void updateDrawingAreaLayerTreeFreezeState();
    NODELETE void updateAfterDrawingAreaCreation(const WebPageCreationParameters&);

    enum class MarkLayersVolatileDontRetryReason : uint8_t { None, SuspendedUnderLock, TimedOut };
    void markLayersVolatileOrRetry(MarkLayersVolatileDontRetryReason);
    void layerVolatilityTimerFired();
    void callVolatilityCompletionHandlers(bool succeeded);

    void tryMarkLayersVolatile(CompletionHandler<void(bool)>&&);
    void tryMarkLayersVolatileCompletionHandler(MarkLayersVolatileDontRetryReason, bool didSucceed);

    String sourceForFrame(WebFrame*);

    void startTextManipulationForFrame(WebCore::Frame&);

    void loadDataImpl(std::optional<WebCore::NavigationIdentifier>, WebCore::ShouldTreatAsContinuingLoad, std::optional<WebsitePoliciesData>&&, Ref<WebCore::FragmentedSharedBuffer>&&, WebCore::ResourceRequest&&, WebCore::ResourceResponse&&, URL&& failingURL, const UserData&, std::optional<NavigatingToAppBoundDomain>, WebCore::SubstituteData::SessionHistoryVisibility, WebCore::ShouldOpenExternalURLsPolicy = WebCore::ShouldOpenExternalURLsPolicy::ShouldNotAllow);

    // Actions
    void tryClose(CompletionHandler<void(bool)>&&);
    void closeFromRemoteFrame();
    void dispatchPendingNavigateEventForProcessSwap(WebCore::FrameIdentifier, WebCore::PendingNavigateEventIdentifier, CompletionHandler<void(bool)>&&);
    void dispatchCrossOriginBeforeUnloadCheckForFrame(WebCore::FrameIdentifier, WebCore::SecurityOriginData&&);
    void platformDidReceiveLoadParameters(const LoadParameters&);
    void createProvisionalFrame(ProvisionalFrameCreationParameters&&);
    void loadDidCommitInAnotherProcess(WebCore::FrameIdentifier, WebCore::ProcessIdentifier hostingProcessID, std::optional<WebCore::LayerHostingContextIdentifier>, RefPtr<WebCore::DocumentSyncData>&&, std::optional<BackForwardItemIdentifiers>&& cacheIdentifiers, CompletionHandler<void(DidCacheOutgoingDocument)>&&);
    NODELETE [[noreturn]] void loadRequestWaitingForProcessLaunch(LoadParameters&&, URL&&, WebPageProxyIdentifier, bool);
    void loadData(LoadParameters&&);
    void loadAlternateHTML(LoadParameters&&);
    void loadSimulatedRequestAndResponse(LoadParameters&&, WebCore::ResourceResponse&&);
    void getPDFFirstPageSize(WebCore::FrameIdentifier, CompletionHandler<void(WebCore::FloatSize)>&&);
    void reload(WebCore::NavigationIdentifier, OptionSet<WebCore::ReloadOption> reloadOptions, SandboxExtensionHandle&&);
    void goToBackForwardItem(GoToBackForwardItemParameters&&, CompletionHandler<void(FrameTraversalResult)>&&);
    NODELETE [[noreturn]] void goToBackForwardItemWaitingForProcessLaunch(GoToBackForwardItemParameters&&, WebKit::WebPageProxyIdentifier);
    void tryRestoreScrollPosition();
    void setInitialFocus(bool forward, bool isKeyboardEventValid, RefPtr<WebKeyboardEvent>&&, CompletionHandler<void()>&&);
    void updateIsInWindow(bool isInitialState = false);
    void visibilityDidChange();
    void windowActivityDidChange();
    void setActivityState(OptionSet<WebCore::ActivityState>, ActivityStateChangeID, CompletionHandler<void()>&&);
    void validateCommand(const String&, CompletionHandler<void(bool, int32_t)>&&);
    void executeEditCommand(const String&, const String&);
    void setEditable(bool);

    void didChangeSelectionOrOverflowScrollPosition();
    void didChangeOrMoveSelection(WebCore::LocalFrame&);

    void increaseListLevel();
    void decreaseListLevel();
    void changeListType();
    void applyBlockPresentationIntent(const WebCore::BlockPresentationIntent&);

    void setBaseWritingDirection(WebCore::WritingDirection);

    void setNeedsFontAttributes(bool);

    void mouseEvent(WebCore::FrameIdentifier, Ref<WebMouseEvent>&&, std::optional<Vector<SandboxExtensionHandle>>&& sandboxExtensions, CompletionHandler<void(bool handled, std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void keyEvent(WebCore::FrameIdentifier, Ref<WebKeyboardEvent>&&, CompletionHandler<void(bool handled)>&&);

    void setLastKnownMousePosition(WebCore::FrameIdentifier, const WebCore::DoublePoint&, const WebCore::DoublePoint&, std::optional<WebCore::LastKnownMousePositionSource>&& = std::nullopt);
    void mousePointerDidDisappear();
    void mouseDidLeaveLocalRoot(WebCore::FrameIdentifier);
    void dispatchFakeMouseMoveEventInFrame(WebCore::FrameIdentifier, const WebCore::DoublePoint&, const WebCore::DoublePoint&);

    RefPtr<WebCore::SecurityOrigin> potentialTapSecurityOrigin(const WebCore::LocalFrame&) const;
#if ENABLE(IOS_TOUCH_EVENTS)
    void touchEventSync(const WebTouchEvent&, CompletionHandler<void(bool)>&&);
    void didBeginTouchPoint(WebCore::FloatPoint locationInRootView);
    void updatePotentialTapSecurityOrigin(WebCore::FrameIdentifier, const WebTouchEvent&, bool wasHandled);
#elif ENABLE(TOUCH_EVENTS)
    void touchEvent(Ref<WebTouchEvent>&&, CompletionHandler<void(std::optional<WebEventType>, bool)>&&);
#endif

#if ENABLE(TWO_PHASE_CLICKS)
    void dispatchDeferredSyntheticClickIfNeeded();
    void sendDidNotHandleTapAsClick(WebCore::LocalFrame* localRootFrame, WebCore::FloatPoint pointInLocalRootView);
#endif

    void cancelPointer(WebCore::PointerID, const WebCore::IntPoint&);
    void touchWithIdentifierWasRemoved(WebCore::PointerID);
    void resetPointerCapture();

#if ENABLE(CONTEXT_MENUS)
    void didDismissContextMenu();
#endif
#if ENABLE(CONTEXT_MENU_EVENT)
    void contextMenuForKeyEvent();
#endif

#if ENABLE(CONTEXT_MENUS) && HAVE(APPKIT_GESTURES_SUPPORT)
    void requestContextMenuForDrag(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint locationInRootView, WebCore::IntPoint locationInScreen, ContextMenuForDragRequestIdentifier, CompletionHandler<void()>&&);
#endif

    static bool scroll(WebCore::Page*, WebCore::ScrollDirection, WebCore::ScrollGranularity);
    static bool logicalScroll(WebCore::Page*, WebCore::ScrollLogicalDirection, WebCore::ScrollGranularity);

    void loadURLInFrame(URL&&, const String& referrer, WebCore::FrameIdentifier, WebCore::AllowFragmentNavigationToCurrentURL);
    void loadDataInFrame(std::span<const uint8_t>, String&& MIMEType, String&& encodingName, URL&& baseURL, WebCore::FrameIdentifier, const WebCore::AgentClusterAssignment&);

    void applyMonitorUnloadToIFrameElement(WebCore::FrameIdentifier, WebCore::IFrameUnloadReason);
#if ENABLE(CONTENT_EXTENSIONS)
    void addNetworkUsageToResourceMonitor(WebCore::FrameIdentifier, uint64_t bytes);
#endif

    void didRemoveBackForwardItem(WebCore::BackForwardFrameItemIdentifier);
    void invalidateBackForwardListCache();
    void setCurrentHistoryItemForReattach(Ref<FrameState>&&);

    void requestFontAttributesAtSelectionStart(CompletionHandler<void(const WebCore::FontAttributes&)>&&);

#if ENABLE(REMOTE_INSPECTOR)
    void setIndicating(bool);
#endif

    void setBackgroundColor(const std::optional<WebCore::Color>&);

#if PLATFORM(COCOA)
    void setObscuredContentInsetsFenced(const WebCore::FloatBoxExtent&, const WTF::MachSendRight&);
#endif

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
    void setScrollbarAvoidanceCornerRadii(WebCore::CornerRadii&&);
#endif

    void viewWillStartLiveResize();
    void viewWillEndLiveResize();

    void getContentsAsString(CompletionHandler<void(const String&)>&&);
    void getContentsOfAllFramesAsString(CompletionHandler<void(HashMap<WebCore::FrameIdentifier, String>&&)>&&);
#if PLATFORM(COCOA)
    void getContentsAsAttributedString(CompletionHandler<void(const WebCore::AttributedString&)>&&);
    void getSelectionAsAttributedStringForTesting(CompletionHandler<void(const WebCore::AttributedString&)>&&);
#endif
#if ENABLE(MHTML)
    void getContentsAsMHTMLData(CompletionHandler<void(const IPC::SharedBufferReference&)>&& callback);
#endif
    void getMainResourceDataOfFrame(WebCore::FrameIdentifier, CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&&);
    void getResourceDataFromFrame(WebCore::FrameIdentifier, const String& resourceURL, CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&&);
    void getRenderTreeExternalRepresentation(CompletionHandler<void(const String&)>&&);
    void getSelectionOrContentsAsString(WebCore::FrameIdentifier, CompletionHandler<void(const String&)>&&);
    void getSourceForFrame(WebCore::FrameIdentifier, CompletionHandler<void(const String&)>&&);
#if PLATFORM(COCOA)
    void getWebArchiveData(CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&&);
    void getWebArchivesForFrames(const Vector<WebCore::FrameIdentifier>& frameIdentifiers, const Vector<WebCore::MarkupExclusionRule>&, const String& mainResourceFileName, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, Ref<WebCore::LegacyWebArchive>>&&)>&&);
    void getContentsAsAttributedStringForFrames(const Vector<WebCore::FrameIdentifier>& frameIdentifiers, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, WebCore::AttributedString>&&)>&&);
#endif
    void runJavaScript(WebFrame*, RunJavaScriptParameters&&, ContentWorldIdentifier, bool, CompletionHandler<void(RunJavaScriptResult&&)>&&);
    void runJavaScriptInFrameInScriptWorld(RunJavaScriptParameters&&, std::optional<WebCore::FrameIdentifier>, const ContentWorldData&, bool, CompletionHandler<void(RunJavaScriptResult&&)>&&);
    void clearContentWorld(ContentWorldIdentifier, CompletionHandler<void()>&&);
    void getAccessibilityTreeData(CompletionHandler<void(const std::optional<IPC::SharedBufferReference>&)>&&);
    void updateRenderingWithForcedRepaint(CompletionHandler<void()>&&);
    void takeSnapshot(std::optional<WebCore::FrameIdentifier> rootFrameID, WebCore::IntRect snapshotRect, WebCore::IntSize bitmapSize, SnapshotOptions, CompletionHandler<void(std::optional<ImageBufferBackendHandle>&&, WebCore::Headroom)>&&);
    void takeRemoteSnapshot(std::optional<WebCore::FrameIdentifier> rootFrameID, WebCore::IntRect snapshotRect, WebCore::IntSize bitmapSize, SnapshotOptions, RemoteSnapshotIdentifier, CompletionHandler<void(bool)>&&);
    void postSnapshotTakedown(OptionSet<WebCore::PaintBehavior> originalPaintBehavior, OptionSet<WebCore::PaintBehavior>, std::optional<WebCore::LayoutRect> originalLayoutViewportOverrideRect, WebCore::LocalFrameView&);
    void preSnapshotSetup(WebCore::IntRect& snapshotRect, WebCore::IntSize& bitmapSize, SnapshotOptions&, OptionSet<WebCore::PaintBehavior>&, WebCore::LocalFrameView&);

    void preferencesDidChange(const WebPreferencesStore&, std::optional<uint64_t> sharedPreferencesVersion);
    void preferencesDidChangeDuringDOMPrintOperation(const WebPreferencesStore& store, std::optional<uint64_t> sharedPreferencesVersion) { preferencesDidChange(store, sharedPreferencesVersion); }
    void updatePreferences(const WebPreferencesStore&);

#if PLATFORM(IOS_FAMILY)
    bool parentProcessHasServiceWorkerEntitlement() const;
    void disableServiceWorkerEntitlement();
    void clearServiceWorkerEntitlementOverride(CompletionHandler<void()>&&);
#else
    bool parentProcessHasServiceWorkerEntitlement() const { return true; }
    void disableServiceWorkerEntitlement() { }
    void clearServiceWorkerEntitlementOverride(CompletionHandler<void()>&& completionHandler) { completionHandler(); }
#endif

    void setUserAgent(String&&);
    NODELETE void setHasCustomUserAgent(bool);
    void setCustomTextEncodingName(const String&);
    void suspendActiveDOMObjectsAndAnimations();
    void resumeActiveDOMObjectsAndAnimations();

    void suspend(CompletionHandler<void(bool)>&&);
    void resume(CompletionHandler<void(bool)>&&);

#if PLATFORM(COCOA)
    void performDictionaryLookupAtLocation(WebCore::FrameIdentifier, const WebCore::FloatPoint&, CompletionHandler<void(std::optional<WebCore::RemoteUserInputEventData>)>&&);
    void performDictionaryLookupForRange(WebCore::LocalFrame&, const WebCore::SimpleRange&, WebCore::TextIndicatorPresentationTransition);
    WebCore::DictionaryPopupInfo dictionaryPopupInfoForRange(WebCore::LocalFrame&, const WebCore::SimpleRange&, WebCore::TextIndicatorPresentationTransition);

    void windowAndViewFramesChanged(const ViewWindowCoordinates&, CompletionHandler<void()>&& = nullptr);
    void updateMouseEventTargetAfterWindowAndViewFramesChanged(const WebCore::DoublePoint&, const WebCore::DoublePoint&);

    RetainPtr<PDFDocument> pdfDocumentForPrintingFrame(WebCore::LocalFrame*);
    void computePagesForPrintingPDFDocument(WebCore::FrameIdentifier, const PrintInfo&, Vector<WebCore::IntRect>& resultPageRects);
    void drawPDFDocument(CGContextRef, PDFDocument *, const PrintInfo&, const WebCore::IntRect&);
    void drawPagesToPDFFromPDFDocument(WebCore::GraphicsContext&, PDFDocument *, const PrintInfo&, const WebCore::FloatRect&, uint32_t first, uint32_t count);
#endif

    void endPrintingImmediately();
    void updatePrintingLayerTreeFreezeState();

#if ENABLE(META_VIEWPORT)
    bool shouldEnableViewportBehaviorsForResizableWindows() const;
#endif

#if HAVE(APP_ACCENT_COLORS)
    void setAccentColor(WebCore::Color);
#if PLATFORM(MAC)
    NODELETE void setAppUsesCustomAccentColor(bool);
    bool appUsesCustomAccentColor();
#endif
#endif

    void setMainFrameIsScrollable(bool);

    void didRemoveEditCommand(WebUndoStepID commandID);

    void updateLastNodeBeforeWritingSuggestions(const WebCore::KeyboardEvent&);

    void findString(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);
    void countStringMatchesByFrame(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, uint32_t>>&&)>&&);
    void selectLastFoundRange(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, int32_t, bool)>&&);
#if ENABLE(IMAGE_ANALYSIS)
    void findStringIncludingImages(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>, Vector<WebCore::IntRect>&&, uint32_t, int32_t, bool)>&&);
#endif
    void findStringMatches(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(Vector<std::pair<WebCore::FrameIdentifier, Vector<Vector<WebCore::IntRect>>>>&&, std::optional<WebCore::FindSelectionInFrame>)>&&);
    void getImageForFindMatch(uint32_t matchIndex, CompletionHandler<void(std::optional<WebCore::ImageBufferParameters>&&, std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void selectFindMatch(uint32_t matchIndex);
    void indicateFindMatch(uint32_t matchIndex);
    void hideFindUI();
#if PLATFORM(IOS_FAMILY)
    void hideFindIndicator();
#endif
    void updateFindUIAfterFindingAllMatches(bool found, const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, bool shouldUpdateFindIndicator);
    void countStringMatches(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(uint32_t)>&&);
    void replaceMatches(const Vector<uint32_t>& matchIndices, const String& replacementText, bool selectionOnly, CompletionHandler<void(uint64_t)>&&);

    void findTextRangesForStringMatches(const String&, OptionSet<FindOptions>, uint32_t maxMatchCount, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, Vector<WebFoundTextRange>>&&)>&&);
    void replaceFoundTextRangeWithString(const WebFoundTextRange&, const String&);
    void decorateTextRangeWithStyle(const WebFoundTextRange&, WebKit::FindDecorationStyle);
    void scrollTextRangeToVisible(const WebFoundTextRange&);
    void clearAllDecoratedFoundText();
    void setTextSearchOperationIsActive(bool);

    void requestRectForFoundTextRange(const WebFoundTextRange&, CompletionHandler<void(WebCore::FloatRect)>&&);
    void addLayerForFindOverlay(CompletionHandler<void(std::optional<WebCore::PlatformLayerIdentifier>)>&&);
    void removeLayerForFindOverlay(CompletionHandler<void()>&&);

#if !PLATFORM(IOS_FAMILY)
    void didChangeSelectedIndexForActivePopupMenu(int32_t newIndex);
#endif
#if !PLATFORM(COCOA)
    void setTextForActivePopupMenu(int32_t index);
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
    void failedToShowPopupMenu();
    enum class InhibitOnScreenKeyboard : bool { No, Yes };
    void sendInputMethodState(WebCore::Element*, InhibitOnScreenKeyboard);
    void resetInputMethodStateAfterBlur(WebCore::Element&);
    void restoreInputMethodStateAfterPageFocus();
#endif

    void didChooseFilesForOpenPanel(const Vector<String>& files, const Vector<String>& replacementFiles);
    void didCancelForOpenPanel();

#if PLATFORM(IOS_FAMILY)
    void didChooseFilesForOpenPanelWithDisplayStringAndIcon(const Vector<String>&, const String& displayString, std::span<const uint8_t> iconData);
#endif

#if ENABLE(SANDBOX_EXTENSIONS)
    void extendSandboxForFilesFromOpenPanel(Vector<SandboxExtensionHandle>&&);
#endif

    void didReceiveGeolocationPermissionDecision(GeolocationIdentifier, const String& authorizationToken, WebCore::AccuracyMode);

#if ENABLE(MEDIA_STREAM)
    void userMediaAccessWasGranted(WebCore::UserMediaRequestIdentifier, WebCore::CaptureDevice&& audioDeviceUID, WebCore::CaptureDevice&& videoDeviceUID, WebCore::MediaDeviceHashSalts&& mediaDeviceIdentifierHashSalt, Vector<SandboxExtensionHandle>&&, CompletionHandler<void()>&&);
    void userMediaAccessWasDenied(WebCore::UserMediaRequestIdentifier, uint64_t reason, String&& message, WebCore::MediaConstraintType);
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    void mediaKeySystemWasGranted(WebCore::MediaKeySystemRequestIdentifier, String&& mediaKeysHashSalt);
    void mediaKeySystemWasDenied(WebCore::MediaKeySystemRequestIdentifier, String&& message);
#endif

    void requestMediaPlaybackState(CompletionHandler<void(WebKit::MediaPlaybackState)>&&);

    void pauseAllMediaPlayback(CompletionHandler<void()>&&);
    void suspendAllMediaPlayback(CompletionHandler<void()>&&);
    void resumeAllMediaPlayback(CompletionHandler<void()>&&);

    void advanceToNextMisspelling(bool startBeforeSelection);
    void changeSpellingToWord(const String& word);

#if USE(APPKIT)
    void uppercaseWord(WebCore::FrameIdentifier);
    void lowercaseWord(WebCore::FrameIdentifier);
    void capitalizeWord(WebCore::FrameIdentifier);
    void convertToTraditionalChinese(WebCore::FrameIdentifier);
    void convertToSimplifiedChinese(WebCore::FrameIdentifier);
#endif

    bool shouldDispatchSyntheticMouseEventsWhenModifyingSelection() const;
    void platformDidSelectAll();

    NODELETE void setHasResourceLoadClient(bool);
    NODELETE void setCanUseCredentialStorage(bool);

#if ENABLE(CONTEXT_MENUS)
    void didSelectItemFromActiveContextMenu(const WebContextMenuItemData&, CompletionHandler<void()>&&);
#endif

    void changeSelectedIndex(int32_t index);
    void setCanStartMediaTimerFired();

    static bool platformCanHandleRequest(const WebCore::ResourceRequest&);

    void reportUsedFeatures();

    void updateWebsitePolicies(WebsitePoliciesData&&);

    void changeFont(WebCore::FontChanges&&);
    void changeFontAttributes(WebCore::FontAttributeChanges&&);

#if PLATFORM(MAC)
    void performImmediateActionHitTestAtLocation(WebCore::FrameIdentifier, WebCore::FloatPoint, CompletionHandler<void(Variant<WebHitTestResultData, WebCore::RemoteUserInputEventData>&&, bool, UserData&&)>&&);
    std::optional<WebCore::SimpleRange> lookupTextAtLocation(WebCore::FrameIdentifier, WebCore::FloatPoint);
    void immediateActionDidUpdate(WebCore::FrameIdentifier);
    void immediateActionDidCancel(WebCore::FrameIdentifier);
    void immediateActionDidComplete(WebCore::FrameIdentifier);

    void dataDetectorsDidPresentUI(WebCore::PageOverlay::PageOverlayID);
    void dataDetectorsDidChangeUI(WebCore::PageOverlay::PageOverlayID);
    void dataDetectorsDidHideUI(WebCore::FrameIdentifier, WebCore::PageOverlay::PageOverlayID);

    void handleAcceptedCandidate(WebCore::TextCheckingResult);
#endif

    void performHitTestForModifierFlagsChangeOnMouseEvent(WebCore::FrameIdentifier, Ref<WebMouseEvent>&&, CompletionHandler<void(Variant<WebHitTestResultData, WebCore::RemoteUserInputEventData>&&, OptionSet<WebEventModifier>)>&&);

#if PLATFORM(COCOA)
    void requestActiveNowPlayingSessionInfo(CompletionHandler<void(bool, std::optional<WebCore::NowPlayingInfo>&&, WebCore::NowPlayingSelectionState&&)>&&);
    RetainPtr<NSData> accessibilityRemoteTokenData() const;
    RetainPtr<NSData> accessibilityRemoteTokenDataForFrame(WebCore::FrameIdentifier) const;
    void accessibilityTransferRemoteToken(RetainPtr<NSData>);
#endif

    void setShouldDispatchFakeMouseMoveEvents(bool dispatch) { m_shouldDispatchFakeMouseMoveEvents = dispatch; }

#if ENABLE(WIRELESS_PLAYBACK_TARGET) && !PLATFORM(IOS_FAMILY)
    void playbackTargetSelected(WebCore::PlaybackTargetClientContextIdentifier, MediaPlaybackTargetContextSerialized&&) const;
    void playbackTargetAvailabilityDidChange(WebCore::PlaybackTargetClientContextIdentifier, bool);
    void setShouldPlayToPlaybackTarget(WebCore::PlaybackTargetClientContextIdentifier, bool);
    void playbackTargetPickerWasDismissed(WebCore::PlaybackTargetClientContextIdentifier);
#endif

    void setShouldScaleViewToFitDocument(bool);

    void pageStoppedScrolling();

    void setUserInterfaceLayoutDirection(uint32_t);

    void simulateDeviceMotionChange(double xAcceleration, double yAcceleration, double zAcceleration, double xAccelerationIncludingGravity, double yAccelerationIncludingGravity, double zAccelerationIncludingGravity, double xRotationRate, double yRotationRate, double zRotationRate);
    void simulateDeviceOrientationChange(double alpha, double beta, double gamma);

#if USE(SYSTEM_PREVIEW)
    void systemPreviewActionTriggered(WebCore::SystemPreviewInfo, const String& message);
#endif

#if ENABLE(SPEECH_SYNTHESIS)
    void speakingErrorOccurred();
    void boundaryEventOccurred(bool wordBoundary, unsigned charIndex, unsigned charLength);
    void voicesDidChange();
#endif

    void registerURLSchemeHandler(WebURLSchemeHandlerIdentifier, const String& scheme);

    void urlSchemeTaskWillPerformRedirection(WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, WebCore::ResourceResponse&&, WebCore::ResourceRequest&&, CompletionHandler<void(WebCore::ResourceRequest&&)>&&);
    void urlSchemeTaskDidPerformRedirection(WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, WebCore::ResourceResponse&&, WebCore::ResourceRequest&&);
    void urlSchemeTaskDidReceiveResponse(WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, WebCore::ResourceResponse&&);
    void urlSchemeTaskDidReceiveData(WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, Ref<WebCore::SharedBuffer>&&);
    void urlSchemeTaskDidComplete(WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier taskIdentifier, const WebCore::ResourceError&);

    void setIsTakingSnapshotsForApplicationSuspension(bool);
    void setNeedsDOMWindowResizeEvent();

    void setIsSuspended(bool, CompletionHandler<void(std::optional<bool>)>&&);
    void suspendWithFrameItem(WebCore::BackForwardFrameItemIdentifier, CompletionHandler<void(bool)>&&);
    void restoreWithFrameItem(WebCore::BackForwardFrameItemIdentifier, std::optional<std::pair<URL, WebCore::SecurityOriginData>>&&, CompletionHandler<void(bool)>&&);
    void prepareToRestoreWithFrameItem(WebCore::BackForwardFrameItemIdentifier);
    void cancelRestoreWithFrameItem(WebCore::BackForwardFrameItemIdentifier);
    void detachResidualSubframesForBackForwardCacheRestore(WebCore::Page&);

    RefPtr<WebImage> snapshotAtSize(const WebCore::IntRect&, const WebCore::IntSize& bitmapSize, SnapshotOptions, WebCore::LocalFrame&, WebCore::LocalFrameView&);
    RefPtr<WebImage> snapshotNode(WebCore::Node&, SnapshotOptions, unsigned maximumPixelCount = std::numeric_limits<unsigned>::max());

    void drawMainFrameToPDF(WebCore::LocalFrame&, WebCore::GraphicsContext&, WebCore::IntRect& snapshotRect, bool allowTransparentBackground);
    void pdfSnapshotAtSize(WebCore::LocalFrame&, WebCore::GraphicsContext&, const WebCore::IntRect& snapshotRect, SnapshotOptions);

#if ENABLE(ATTACHMENT_ELEMENT)
    RefPtr<WebCore::HTMLAttachmentElement> attachmentElementWithIdentifier(const String& identifier) const;
#endif

    bool canShowMIMEType(const String&, NOESCAPE const Function<bool(const String&, WebCore::PluginData::AllowedPluginTypes)>& supportsPlugin) const;

    void cancelCurrentInteractionInformationRequest();

    NODELETE bool shouldDispatchUpdateAfterFocusingElement(const WebCore::Element&) const;

    void updateMockAccessibilityElementAfterCommittingLoad();

    void paintSnapshotAtSize(const WebCore::IntRect&, const WebCore::IntSize&, SnapshotOptions, WebCore::LocalFrame&, WebCore::LocalFrameView&, WebCore::GraphicsContext&);

#if PLATFORM(GTK) || PLATFORM(WPE)
    void sendMessageToWebProcessExtension(UserMessage&&);
    void sendMessageToWebProcessExtensionWithReply(UserMessage&&, CompletionHandler<void(UserMessage&&)>&&);

    void getRenderProcessInfo(CompletionHandler<void(RenderProcessInfo&&)>&&);
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM) && (USE(GBM) || OS(ANDROID))
    void preferredBufferFormatsDidChange(Vector<RendererBufferFormat>&&);
#endif

    NODELETE void platformDidScalePage();

    Vector<Ref<SandboxExtension>> consumeSandboxExtensions(Vector<SandboxExtensionHandle>&&);
    void revokeSandboxExtensions(Vector<Ref<SandboxExtension>>& sandboxExtensions);

    NODELETE bool hasPendingEditorStateUpdate() const;
    NODELETE bool shouldAvoidComputingPostLayoutDataForEditorState() const;

    void useRedirectionForCurrentNavigation(WebCore::ResourceResponse&&);

    void dispatchLoadEventToFrameOwnerElement(WebCore::FrameIdentifier);
    void renderFallbackContentInFrameOwnerElement(WebCore::FrameIdentifier);
    void addResourceTimingFromSubframe(WebCore::FrameIdentifier childFrameID, WebCore::ResourceTiming&&);

    void frameWasFocusedInAnotherProcess(std::optional<WebCore::FrameIdentifier>&&);
    void focusedFrameProcessDidTerminate(WebCore::FrameIdentifier);

#if ENABLE(WRITING_TOOLS)
    void willBeginWritingToolsSession(const std::optional<WebCore::WritingTools::Session>&, Vector<WebCore::JSHandleIdentifier>&& preservedNodeIdentifiers, CompletionHandler<void(const Vector<WebCore::WritingTools::Context>&)>&&);

    void didBeginWritingToolsSession(const WebCore::WritingTools::Session&, const Vector<WebCore::WritingTools::Context>&);

    void proofreadingSessionDidReceiveSuggestions(const WebCore::WritingTools::Session&, const Vector<WebCore::WritingTools::TextSuggestion>&, const WebCore::CharacterRange&, const WebCore::WritingTools::Context&, bool finished, CompletionHandler<void()>&&);

    void proofreadingSessionDidUpdateStateForSuggestion(const WebCore::WritingTools::Session&, WebCore::WritingTools::TextSuggestionState, const WebCore::WritingTools::TextSuggestion&, const WebCore::WritingTools::Context&);

    void willEndWritingToolsSession(const WebCore::WritingTools::Session&, bool accepted, CompletionHandler<void()>&&);

    void didEndWritingToolsSession(const WebCore::WritingTools::Session&, bool accepted);

    void compositionSessionDidReceiveTextWithReplacementRange(const WebCore::WritingTools::Session&, const WebCore::AttributedString&, const WebCore::CharacterRange&, const WebCore::WritingTools::Context&, bool finished, CompletionHandler<void()>&&);

    void writingToolsSessionDidReceiveAction(const WebCore::WritingTools::Session&, WebCore::WritingTools::Action);

    void proofreadingSessionSuggestionTextRectsInRootViewCoordinates(const WebCore::CharacterRange&, CompletionHandler<void(Vector<WebCore::FloatRect>&&)>&&) const;
    void updateTextVisibilityForActiveWritingToolsSession(const WebCore::CharacterRange&, bool, const WTF::UUID&, CompletionHandler<void()>&&);
    void textPreviewDataForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
    void decorateTextReplacementsForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void()>&&);
    void setSelectionForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void()>&&);

    // Old animation system methods:

    void updateUnderlyingTextVisibilityForTextAnimationID(const WTF::UUID&, bool, CompletionHandler<void()>&&);

    void intelligenceTextAnimationsDidComplete();
#endif

#if ENABLE(WRITING_TOOLS) && ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
    void updateUnderlyingTextVisibilityForTextEffectID(const WTF::UUID&, bool, CompletionHandler<void()>&&);
    void createTextIndicatorForTextEffectID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
#endif

    void remotePostMessage(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&);
    void remotePostMessageAndNotifyWhenDispatched(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&, CompletionHandler<void()>&&);
    void remotePostMessageInternal(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, std::optional<WebCore::SecurityOriginData>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&, CompletionHandlerCallingScope&& didDispatch);
    void renderTreeAsTextForTesting(WebCore::FrameIdentifier, uint64_t baseIndent, OptionSet<WebCore::RenderAsTextFlag>, CompletionHandler<void(String&&)>&&);
    void layerTreeAsTextForTesting(WebCore::FrameIdentifier, uint64_t baseIndent, OptionSet<WebCore::LayerTreeAsTextOptions>, CompletionHandler<void(String&&)>&&);
    void frameTextForTesting(WebCore::FrameIdentifier, CompletionHandler<void(String&&)>&&);
    void bindRemoteAccessibilityFrames(int processIdentifier, WebCore::FrameIdentifier, WebCore::AccessibilityRemoteToken, CompletionHandler<void(WebCore::AccessibilityRemoteToken, int)>&&);
    void rebindRemoteAccessibilityFrames(WebCore::FrameIdentifier);
    void repostAccessibilityFocusInFrame(WebCore::FrameIdentifier);
    void updateRemotePageOffsetInMainFrame(WebCore::FrameIdentifier, WebCore::IntPoint);
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void updateRemotePageAccessibilityInheritedState(WebCore::FrameIdentifier, const WebCore::InheritedFrameState&);
    void updateRemotePageAccessibilityScreenPosition(WebCore::FrameIdentifier, const WebCore::AXFrameGeometry&);
#endif
    void resolveAccessibilityHitTestForTesting(WebCore::FrameIdentifier, const WebCore::IntPoint&, CompletionHandler<void(String&&)>&&);
#if PLATFORM(MAC)
    void performAccessibilitySearchInRemoteFrame(WebCore::FrameIdentifier, WebCore::AccessibilitySearchCriteriaIPC, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&&);
    void continueAccessibilitySearchInParentFrame(WebCore::FrameIdentifier childFrameID, WebCore::AccessibilitySearchCriteriaIPC, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&&);
    void postAccessibilitySelectedTextChangeFromRemoteFrame(const WebCore::AXRemoteFrameSelectedTextChange&);
#endif

    void requestAllTextAndRects(CompletionHandler<void(Vector<std::pair<String, WebCore::FloatRect>>&&)>&&);

    void setFixedContainerEdgeSamplingSides(WebCore::FrameIdentifier, WebCore::RectEdges<bool>);

    void requestTargetedElement(WebCore::TargetedElementRequest&&, CompletionHandler<void(Vector<WebCore::TargetedElementInfo>&&)>&&);
    void requestTargetedElementsForText(WebCore::TargetedElementRequest&&, CompletionHandler<void(WebCore::TargetedTextSearchResult&&)>&&);
    void requestTargetedFrameContent(Vector<WebCore::FrameIdentifier>&&, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, WebCore::TargetedFrameContent>&&)>&&);
    void requestAllTargetableElements(float, CompletionHandler<void(Vector<Vector<WebCore::TargetedElementInfo>>&&)>&&);

    void hasTextExtractionFilterRules(CompletionHandler<void(bool)>&&);
    void updateTextExtractionFilterRules(Vector<WebCore::TextExtraction::FilterRuleData>&&);
    void applyTextExtractionFilter(const String& input, CompletionHandler<void(const String&)>&&);

    template<typename T> T contentsToRootView(WebCore::FrameIdentifier, T);
    template<typename T> T rootViewToContents(WebCore::FrameIdentifier, T);
    void contentsToMainFrameViewRect(WebCore::FrameIdentifier, WebCore::FloatRect, CompletionHandler<void(WebCore::FloatRect)>&&);

    void hitTestAtPoint(WebCore::FrameIdentifier, WebCore::FloatPoint, const ContentWorldData&, CompletionHandler<void(NodeHitTestResult)>&&);

    void resetVisibilityAdjustmentsForTargetedElements(const Vector<std::pair<WebCore::NodeIdentifier, WebCore::ScriptExecutionContextIdentifier>>&, CompletionHandler<void(bool)>&&);
    void adjustVisibilityForTargetedElements(Vector<WebCore::TargetedElementAdjustment>&&, CompletionHandler<void(bool)>&&);
    void numberOfVisibilityAdjustmentRects(CompletionHandler<void(uint64_t)>&&);

#if HAVE(SPATIAL_TRACKING_LABEL)
    void setDefaultSpatialTrackingLabel(const String&);
#endif

#if PLATFORM(COCOA)
    WebCore::BoxSideSet sidesRequiringFixedContainerEdges() const;

    std::optional<WebCore::SimpleRange> findDictatedTextRangeBeforeCursor(WebCore::LocalFrame&, const String&);
#endif

    void frameNameWasChangedInAnotherProcess(WebCore::FrameIdentifier, const String& frameName);

    CheckedRef<PageInspectorTarget> ensureInspectorTarget();

    struct Internals;
    const UniqueRef<Internals> m_internals;

    const WebCore::PageIdentifier m_identifier;
#if ENABLE(WEBDRIVER_BIDI)
    BidiPreloadScripts m_bidiPreloadScripts;
#endif

    RefPtr<WebCore::Page> m_page;

    WebCore::IntSize m_viewSize;
    RefPtr<DrawingArea> m_drawingArea;

    RefPtr<WebPageTesting> m_webPageTesting;

    const Ref<WebFrame> m_mainFrame;
    std::unique_ptr<NetworkInterceptionSink> m_networkInterceptionSink;
    std::optional<WebCore::FrameIdentifier> m_unresolvedMainFrameOpenerIdentifier;
    URL m_mainFrameOpenerURL;

    const Ref<WebPageGroupProxy> m_pageGroup;

    String m_userAgent;
    bool m_hasCustomUserAgent { false };

#if ENABLE(VIEWPORT_RESIZING)
    int m_lastShrinkToFitLayoutWidth { 0 };
#endif

    HashMap<TextCheckerRequestID, Ref<WebCore::TextCheckingRequest>> m_pendingTextCheckingRequestMap;

    WebCore::FloatSize m_defaultUnobscuredSize;
    WebCore::FloatSize m_minimumUnobscuredSize;
    WebCore::FloatSize m_maximumUnobscuredSize;

    WebCore::Color m_underlayColor;

#if ENABLE(PDF_PLUGIN)
    SingleThreadWeakHashSet<PluginView> m_pluginViews;
#endif
#if ENABLE(PDF_HUD)
    HashMap<PDFPluginIdentifier, WeakPtr<PDFPluginBase>> m_pdfPlugInsWithHUD;
#endif
#if PLATFORM(MAC)
    HashSet<WebCore::FrameIdentifier> m_frameInspectorHighlightsNeedingUpdate;
    // The highlight last built for each frame with one, which the UI process shows when it draws something.
    HashMap<WebCore::FrameIdentifier, UniqueRef<WebCore::InspectorOverlay::Highlight>> m_frameInspectorHighlights;
#endif
#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)
    std::pair<Markable<PDFPluginIdentifier>, WeakPtr<PDFPluginBase>> m_pdfPlugInWithPageNumberIndicator;
#endif

    WTF::Function<void()> m_selectionChangedHandler;

    bool m_useFixedLayout { false };
    bool m_isInRedo { false };
    bool m_isClosed { false };
    bool m_tabToLinks { false };

    bool m_mainFrameIsScrollable { true };

    bool m_alwaysShowsHorizontalScroller { false };
    bool m_alwaysShowsVerticalScroller { false };

    WeakHashSet<WebCore::Document, WebCore::WeakPtrImplWithEventTargetData> m_notifiedLoginDetectionDocuments;

#if !PLATFORM(COCOA)
    bool m_shouldRenderDOMInGPUProcess { false };
#endif
#if ENABLE(APP_BOUND_DOMAINS)
    bool m_needsInAppBrowserPrivacyQuirks { false };
#endif
    const bool m_shouldSendConsoleLogsToUIProcessForTesting { false };

#if PLATFORM(COCOA)
    bool m_pdfPluginEnabled { false };
    bool m_hasCachedWindowFrame { false };
    bool m_selectionFlippingEnabled { false };

    // The frame of the containing window in screen coordinates.
    WebCore::FloatRect m_windowFrameInScreenCoordinates;

    // The frame of the containing window in unflipped screen coordinates.
    WebCore::FloatRect m_windowFrameInUnflippedScreenCoordinates;

    // The frame of the view in window coordinates.
    WebCore::FloatRect m_viewFrameInWindowCoordinates;

    // The accessibility position of the view.
    WebCore::FloatPoint m_accessibilityPosition;

    RetainPtr<WKAccessibilityWebPageObject> m_mockAccessibilityElement;
    // Mock elements for local root frames other than the main frame, keyed by root frame ID. Each
    // gets its own remote token so the UI process can address each frame in this process separately.
    HashMap<WebCore::FrameIdentifier, RetainPtr<WKAccessibilityWebPageObject>> m_remoteFrameAccessibilityElements;
    bool m_needsAccessibilityTokenTransfer { false };

    // This frame's content origin in top-level (main-frame) coordinates, pushed from the UI process
    // (which accumulates each ancestor's origin) when this page hosts a cross-origin subframe. Used
    // to convert selection rects to main-frame coordinates in the web process, and surfaced to
    // accessibility via remoteFrameOffsetInMainFrame().
    // FIXME (bug 320410): the accumulated offset does not yet account for scrolling of intermediate
    // ancestor frames; only the innermost frame's own scroll is applied (during hit-testing).
    WebCore::IntPoint m_remoteFrameOffsetInMainFrame;
#endif

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
    WebCore::CornerRadii m_scrollbarAvoidanceCornerRadii;
#endif

#if ENABLE(PLATFORM_DRIVEN_TEXT_CHECKING)
    const UniqueRef<TextCheckingControllerProxy> m_textCheckingControllerProxy;
#endif

#if PLATFORM(COCOA) || PLATFORM(GTK)
    RefPtr<ViewGestureGeometryCollector> m_viewGestureGeometryCollector;
#endif

#if PLATFORM(COCOA)
    std::optional<double> m_dataDetectionReferenceDate;
#endif

#if USE(ATSPI)
    const RefPtr<WebCore::AccessibilityRootAtspi> m_accessibilityRootObject;
#endif

#if USE(GRAPHICS_LAYER_TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)
    float m_intrinsicDeviceScaleFactor { 1 };
    uint64_t m_nativeWindowHandle { 0 };
#endif

#if !PLATFORM(IOS_FAMILY)
    RefPtr<PageBanner> m_headerBanner;
    RefPtr<PageBanner> m_footerBanner;
#endif

    RunLoop::Timer m_setCanStartMediaTimer;
    bool m_mayStartMediaWhenInWindow { false };

    HashMap<WebUndoStepID, Ref<WebUndoStep>> m_undoStepMap;
    uint64_t m_nextUndoRedoSequenceToApply { 0 };

#if ENABLE(CONTEXT_MENUS)
    std::unique_ptr<API::InjectedBundle::PageContextMenuClient> m_contextMenuClient;
#endif
    std::unique_ptr<API::InjectedBundle::EditorClient> m_editorClient;
    std::unique_ptr<API::InjectedBundle::FormClient> m_formClient;
    std::unique_ptr<API::InjectedBundle::PageLoaderClient> m_loaderClient;
    std::unique_ptr<API::InjectedBundle::ResourceLoadClient> m_resourceLoadClient;
    std::unique_ptr<API::InjectedBundle::PageUIClient> m_uiClient;

#if PLATFORM(COCOA)
    const UniqueRef<FindMatchRectsCollector> m_findMatchRectsCollector;
#endif

    const UniqueRef<FindController> m_findController;

    const UniqueRef<WebFoundTextRangeController> m_foundTextRangeController;

    RefPtr<WebInspectorBackend> m_inspector;
    const RefPtr<WebInspectorUI> m_inspectorUI;
    const RefPtr<RemoteWebInspectorUI> m_remoteInspectorUI;
    const std::unique_ptr<PageInspectorTarget> m_inspectorTarget;

#if ENABLE(VIDEO_PRESENTATION_MODE)
    const RefPtr<PlaybackSessionManager> m_playbackSessionManager;
    const RefPtr<VideoPresentationManager> m_videoPresentationManager;
#endif

#if PLATFORM(IOS_FAMILY)
    bool m_allowsMediaDocumentInlinePlayback { false };
    std::optional<WebCore::SimpleRange> m_startingGestureRange;
#endif

#if ENABLE(FULLSCREEN_API)
    RefPtr<WebFullScreenManager> m_fullScreenManager;
    IsInFullscreenMode m_isInFullscreenMode { IsInFullscreenMode::No };
#endif

    RefPtr<WebPopupMenu> m_activePopupMenu;

#if ENABLE(CONTEXT_MENUS)
    RefPtr<WebContextMenu> m_contextMenu;
#endif

#if ENABLE(CONTEXT_MENUS) && HAVE(APPKIT_GESTURES_SUPPORT)
    std::optional<ContextMenuForDragRequestIdentifier> m_contextMenuForDragRequestID;
#endif

    WeakPtr<WebColorChooser> m_activeColorChooser;

    WeakPtr<WebDataListSuggestionPicker> m_activeDataListSuggestionPicker;

    WeakPtr<WebDateTimeChooser> m_activeDateTimeChooser;

    RefPtr<WebOpenPanelResultListener> m_activeOpenPanelResultListener;
    const RefPtr<NotificationPermissionRequestManager> m_notificationPermissionRequestManager;

    const Ref<WebUserContentController> m_userContentController;

#if ENABLE(WK_WEB_EXTENSIONS) && PLATFORM(COCOA)
    const RefPtr<WebExtensionControllerProxy> m_webExtensionController;
#endif

    const UniqueRef<WebScreenOrientationManager> m_screenOrientationManager;

#if ENABLE(GEOLOCATION)
    const UniqueRef<GeolocationPermissionRequestManager> m_geolocationPermissionRequestManager;
#endif

#if ENABLE(MEDIA_STREAM)
    const UniqueRef<UserMediaPermissionRequestManager> m_userMediaPermissionRequestManager;
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    const UniqueRef<MediaKeySystemPermissionRequestManager> m_mediaKeySystemPermissionRequestManager;
#endif

    RefPtr<WebCore::PrintContext> m_printContext;
    bool m_inActivePrintContextAccessScope { false };
    bool m_shouldEndPrintingImmediately { false };
    HashSet<WebCore::FrameIdentifier> m_printingFramesFromOtherProcesses;

    class PrintContextAccessScope {
    public:
        PrintContextAccessScope(WebPage& webPage)
            : m_webPage { webPage }
            , m_wasInActivePrintContextAccessScope { webPage.m_inActivePrintContextAccessScope }
        {
            m_webPage->m_inActivePrintContextAccessScope = true;
        }

        ~PrintContextAccessScope()
        {
            m_webPage->m_inActivePrintContextAccessScope = m_wasInActivePrintContextAccessScope;
            if (!m_wasInActivePrintContextAccessScope && m_webPage->m_shouldEndPrintingImmediately)
                m_webPage->endPrintingImmediately();
        }
    private:
        const Ref<WebPage> m_webPage;
        const bool m_wasInActivePrintContextAccessScope;
    };

    friend class PrintContextAccessScope;

#if PLATFORM(GTK)
    std::unique_ptr<WebPrintOperationGtk> m_printOperation;
#endif

    SandboxExtensionTracker m_sandboxExtensionTracker;

    std::optional<SandboxExtension::Handle> m_pendingDropSandboxExtensionHandle;
    std::optional<Vector<SandboxExtension::Handle>> m_pendingDropExtensionHandlesForFileUpload;

    PAL::HysteresisActivity m_pageScrolledHysteresis;

    bool m_canRunBeforeUnloadConfirmPanel { false };

    bool m_canRunModal { false };
    bool m_isRunningModal { false };

#if ENABLE(DRAG_SUPPORT)
    bool m_isStartingDrag { false };
    OptionSet<WebCore::DragSourceAction> m_allowedDragSourceActions { WebCore::anyDragSourceAction() };
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(DRAG_SUPPORT)
    HashSet<Ref<WebCore::HTMLImageElement>> m_pendingImageElementsForDropSnapshot;
    std::optional<WebCore::SimpleRange> m_rangeForDropSnapshot;
#endif

    WebCore::RectEdges<bool> m_cachedMainFramePinnedState { true, true, true, true };
    bool m_canShortCircuitHorizontalWheelEvents { true };
    bool m_hasWheelEventHandlers { false };

    unsigned m_cachedPageCount { 0 };

    struct DeferredDidReceiveMouseEvent {
        CompletionHandler<void(bool handled, std::optional<WebCore::RemoteUserInputEventData>)> completionHandler;
        bool handled { false };
    };
    std::optional<DeferredDidReceiveMouseEvent> m_deferredDidReceiveMouseEvent;

    HashMap<WebCore::FrameIdentifier, HashSet<WebCore::ResourceLoaderIdentifier>> m_networkResourceRequestIdentifiersForPageLoadTiming;
    HashSet<WebCore::ResourceLoaderIdentifier> m_trackedNetworkResourceRequestIdentifiers;

    WebCore::IntSize m_minimumSizeForAutoLayout;
    WebCore::IntSize m_sizeToContentAutoSizeMaximumSize;
    bool m_autoSizingShouldExpandToViewHeight { false };
    std::optional<WebCore::FloatSize> m_viewportSizeForCSSViewportUnits;

    bool m_userIsInteracting { false };
#if PLATFORM(MAC)
    bool m_wantsSelectionGeometryUpdates { false };
#endif
    uint64_t m_selectionChangeIdentifier { 0 };
#if PLATFORM(COCOA)
    enum class BidiSelectionFlippingState : uint8_t {
        NotFlipping,
        FlippingToStart,
        FlippingToEnd
    };
    BidiSelectionFlippingState m_bidiSelectionFlippingState { BidiSelectionFlippingState::NotFlipping };
#endif
    bool m_hasEverDisplayedContextMenu { false };

    enum class UserInteractionFlag : uint8_t {
        FocusedElement      = 1 << 0,
        SelectedRange       = 1 << 1,
    };
    OptionSet<UserInteractionFlag> m_userInteractionsSincePageTransition;
#if HAVE(TOUCH_BAR)
    bool m_requiresUserActionForEditingControlsManager { false };
    bool m_isTouchBarUpdateSuppressedForHiddenContentEditable { false };
    bool m_isNeverRichlyEditableForTouchBar { false };
#endif
    OptionSet<WebCore::ActivityState> m_lastActivityStateChanges;

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    bool m_isWindowResizingEnabled { false };
#endif

#if PLATFORM(MAC)
    double m_overflowHeightForTopScrollEdgeEffect { 0 };
    // Root-view origin of the in-flight selection-extend drag: captured on the first extent update and
    // cleared by `cancelAutoscroll` (which the UI process calls at gesture begin/end). Lets the edge check
    // require a minimum drag toward an edge before selection autoscroll engages, so a selection that merely
    // originates near an edge doesn't scroll. Persists across hot-zone enter/exit within a single drag.
    std::optional<WebCore::IntPoint> m_selectionAutoscrollDragOrigin;
    std::optional<WebCore::FloatPoint> m_lastTrackedPointerLocation;
#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    bool m_fullScreenTitlebarOverlayIsDisplayed { false };
#endif
#endif

    bool m_needsScrollGeometryUpdates { false };

    RefPtr<WebCore::Element> m_focusedElement;
    RefPtr<WebCore::Element> m_recentlyBlurredElement;
    bool m_hasPendingInputContextUpdateAfterBlurringAndRefocusingElement { false };
    bool m_pendingThemeColorChange { false };
    bool m_pendingPageExtendedBackgroundColorChange { false };
    bool m_pendingSampledPageTopColorChange { false };

    enum class PendingEditorStateUpdateStatus : uint8_t {
        NotScheduled,
        Scheduled,
        ScheduledDuringAccessibilitySelectionChange,
    };
    PendingEditorStateUpdateStatus m_pendingEditorStateUpdateStatus { PendingEditorStateUpdateStatus::NotScheduled };
    bool m_pendingEditorStateUpdateIsForSelectionGeometry { false };
    bool m_needsEditorStateVisualDataUpdate { false };

    struct LastSentFrameGeometry {
        std::optional<WebCore::FrameGeometrySyncData> geometry;
        std::optional<WebCore::FrameViewportInfo> viewportInfo;
    };
    WeakHashMap<WebCore::Frame, LastSentFrameGeometry> m_lastSentFrameGeometry;
    RefPtr<CallbackAggregator> m_remoteParentScrollCallbackAggregator;

    WebCore::DevicePostureType m_devicePostureType { WebCore::DevicePostureType::Continuous };

#if ENABLE(META_VIEWPORT)
    WebCore::ViewportConfiguration m_viewportConfiguration;
    double m_baseViewportLayoutSizeScaleFactor { 1 };
    bool m_useTestingViewportConfiguration { false };
    bool m_forceAlwaysUserScalable { false };
#endif

#if PLATFORM(COCOA)
    std::optional<WebCore::SimpleRange> m_currentWordRange;
    std::optional<WebCore::SimpleRange> m_initialSelection;
#endif

#if ENABLE(UI_SIDE_COMPOSITING)
    // Visible content rect update state, shared by the iOS UIScrollView zoom and the macOS unified zoom. See
    // WebPage::updateVisibleContentRects() in WebPageCocoa.mm.
    bool m_hasReceivedVisibleContentRectsAfterDidCommitLoad { false };
    bool m_scaleWasSetByUIProcess { false };
    bool m_hasStablePageScaleFactor { true };
    bool m_isInStableState { true };
    MonotonicTime m_oldestNonStableUpdateVisibleContentRectsTimestamp;
    double m_lastTransactionPageScaleFactor { 0 };
#endif

#if ENABLE(TWO_PHASE_CLICKS)
    RefPtr<WebCore::Node> m_potentialTapNode;
    WebCore::FloatPoint m_potentialTapLocation;
    RefPtr<WebCore::SecurityOrigin> m_potentialTapSecurityOrigin;
    std::optional<WebCore::FrameIdentifier> m_potentialTapSecurityOriginRootFrameID;
    WebCore::MouseEventInputSource m_potentialTapInputSource { WebCore::MouseEventInputSource::Default };

    bool m_completingSyntheticClick { false };
    bool m_hasHandledSyntheticClick { false };
    CompletionHandler<void(WebCore::SyntheticClickResult)> m_pendingSyntheticClickCallback;
    RefPtr<WebCore::Node> m_pendingSyntheticClickNode;
#if HAVE(APPKIT_GESTURES_SUPPORT)
    WeakPtr<WebCore::Element, WebCore::WeakPtrImplWithEventTargetData> m_elementHoverActivatedByClick;
#endif
    WebCore::FloatPoint m_pendingSyntheticClickLocation;
    OptionSet<WebKit::WebEventModifier> m_pendingSyntheticClickModifiers;
    WebCore::PointerID m_pendingSyntheticClickPointerId { 0 };
    Function<void()> m_deferredSyntheticClick;
    uint64_t m_deferredSyntheticClickGeneration { 0 };
#if HAVE(APPKIT_GESTURES_SUPPORT)
    bool m_lastSyntheticMousePressPreventedSelection { false };
#endif
#endif

#if PLATFORM(IOS_FAMILY)
    RefPtr<WebCore::Node> m_interactionNode;
    WebCore::DoublePoint m_lastInteractionLocation;

    bool m_isShowingInputViewForFocusedElement { false };
    bool m_wasShowingInputViewForFocusedElementDuringLastPotentialTap { false };

    enum class SelectionAnchor : bool { Start, End };
    SelectionAnchor m_selectionAnchor { SelectionAnchor::Start };


    bool m_hasRestoredExposedContentRectAfterDidCommitLoad { false };
    bool m_userHasChangedPageScaleFactor { false };
    bool m_shouldRevealCurrentSelectionAfterInsertion { true };
    bool m_screenIsBeingCaptured { false };
    std::optional<double> m_previousViewportConfigurationMinimumScale;
    Seconds m_estimatedLatency { 0 };
    WebCore::FloatSize m_screenSize;
    WebCore::FloatSize m_availableScreenSize;
    WebCore::FloatSize m_overrideScreenSize;
    WebCore::FloatSize m_overrideAvailableScreenSize;

    std::optional<WebCore::WeakSimpleRange> m_lastSelectedReplacementRange;
    WebCore::IntDegrees m_deviceOrientation { 0 };
    bool m_keyboardIsAttached { false };
    bool m_inDynamicSizeUpdate { false };
    WebCore::FloatRect m_previousExposedContentRect;
    std::optional<DynamicViewportSizeUpdateID> m_pendingDynamicViewportSizeUpdateID;

    WebCore::DeferrableOneShotTimer m_updateFocusedElementInformationTimer;

    CompletionHandler<void(InteractionInformationAtPosition&&)> m_pendingSynchronousPositionInformationReply;
    bool m_sendAutocorrectionContextAfterFocusingElement { false };
    std::unique_ptr<WebCore::IgnoreSelectionChangeForScope> m_ignoreSelectionChangeScopeForDictation;

    struct PendingFocusedElementUpdate {
        WeakPtr<WebCore::Element, WebCore::WeakPtrImplWithEventTargetData> element;
        WebCore::FocusOptions options;
        bool userIsInteracting { false };
        bool isFocusingWithValidationMessage { false };
        RefPtr<WebCore::Element> recentlyBlurredElementSnapshot;
        OptionSet<WebCore::ActivityState> activityStateChanges;
        RefPtr<API::Object> userData;
    };
    std::optional<PendingFocusedElementUpdate> m_pendingFocusedElementUpdate;

    void emitDeferredFocusedElementUpdate(PendingFocusedElementUpdate&&);

    bool m_isMobileDoctype { false };
    bool m_hasAnyActiveTouchPoints { false };
    OptionSet<TextInteractionSource> m_activeTextInteractionSources;
    std::optional<WebCore::FloatPoint> m_lastTouchLocationBeforeTap;
#endif // PLATFORM(IOS_FAMILY)

#if USE(UICONTEXTMENU)
    bool m_hasActiveContextMenuInteraction { false };
#endif

    WebCore::Timer m_layerVolatilityTimer;
    Seconds m_layerVolatilityTimerInterval;
    Vector<CompletionHandler<void(bool)>> m_markLayersAsVolatileCompletionHandlers;
    bool m_isSuspendedUnderLock { false };

    HashSet<String, ASCIICaseInsensitiveHash> m_mimeTypesWithCustomContentProviders;
    std::optional<WebCore::Color> m_backgroundColor;

    std::optional<WebCore::ScrollbarOverlayStyle> m_scrollbarOverlayStyle;

    bool m_useAsyncScrolling { false };

    OptionSet<WebCore::ActivityState> m_activityState;

    bool m_isAppNapEnabled { true };

    Markable<WebCore::NavigationIdentifier> m_pendingNavigationID;
    WebCore::ResourceResponse m_pendingRedirectResponseForInspector;
    std::optional<WebCore::RegistrableDomain> m_pendingUnpartitionedStorageSite;
    std::optional<WebCore::AgentClusterAssignment> m_pendingAgentClusterAssignment;

    bool m_shouldConsiderEnhancedSecurityForInsecureResponseForCurrentNavigation { false };
    bool m_mainFrameProgressCompleted { false };
    bool m_shouldDispatchFakeMouseMoveEvents { true };
    bool m_isSelectingTextWhileInsertingAsynchronously { false };
    bool m_isChangingSelectionForAccessibility { false };

    enum class EditorStateIsContentEditable { No, Yes, Unset };
    mutable EditorStateIsContentEditable m_lastEditorStateWasContentEditable { EditorStateIsContentEditable::Unset };

#if PLATFORM(GTK) || PLATFORM(WPE)
    std::optional<InputMethodState> m_inputMethodState;
    WeakPtr<WebCore::Element, WebCore::WeakPtrImplWithEventTargetData> m_focusedElementBeforePageBlur;
#endif

#if USE(OS_STATE)
    WallTime m_loadCommitTime;
#endif

    WebCore::UserInterfaceLayoutDirection m_userInterfaceLayoutDirection;

    const String m_overrideContentSecurityPolicy;
    const std::optional<double> m_cpuLimit;

#if USE(WPE_RENDERER)
    UnixFileDescriptor m_hostFileDescriptor;
#endif

    HashMap<String, Ref<WebURLSchemeHandlerProxy>> m_schemeToURLSchemeHandlerProxyMap;
    HashMap<WebURLSchemeHandlerIdentifier, WeakRef<WebURLSchemeHandlerProxy>> m_identifierToURLSchemeHandlerProxyMap;


    OptionSet<LayerTreeFreezeReason> m_layerTreeFreezeReasons;
    bool m_isSuspended { false };
    bool m_needsFontAttributes { false };
    bool m_needsFixedContainerEdgesUpdate { true };
#if PLATFORM(COCOA)
    WeakPtr<WebRemoteObjectRegistry> m_remoteObjectRegistry;
#endif
    WebPageProxyIdentifier m_webPageProxyIdentifier;
    std::optional<WebCore::IntSize> m_pendingIntrinsicContentSize;
    WebCore::IntSize m_lastSentIntrinsicContentSize;
#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    const std::unique_ptr<LayerHostingContext> m_contextForVisibilityPropagation;
#endif

    WebCore::Timer m_textAutoSizingAdjustmentTimer;

    AtomString m_overriddenMediaType;
    String m_processDisplayName;
    WebCore::AllowsContentJavaScript m_allowsContentJavaScriptFromMostRecentNavigation { WebCore::AllowsContentJavaScript::Yes };
#if ENABLE(GPU_PROCESS)
    struct RemoteSnapshotState {
        RemoteSnapshotIdentifier identifier;
        UniqueRef<RemoteSnapshotRecorderProxy> recorder;
        Ref<MainRunLoopSuccessCallbackAggregator> callback;
        struct PaintedFrame {
            WebCore::IntRect rectRelativeToVisibleContent;
            WebCore::FloatSize scale;
        };
        // Frames hosted elsewhere that were painted into the recording, the parts painted, relative to each
        // frame's visible content, and the largest scale they were painted at.
        HashMap<WebCore::FrameIdentifier, PaintedFrame> paintedFrames;
#if ENABLE(PDF_PLUGIN)
        HashMap<PDFPluginIdentifier, WebCore::RenderingResourceIdentifier> recordedPDFDocuments;
#endif
        // Passed on to frames hosted elsewhere, which paint their own selection.
        SelectionInSnapshot selectionInSnapshot { SelectionInSnapshot::Include };
    };
    std::optional<RemoteSnapshotState> m_remoteSnapshotState;
#endif
    struct FixedContainerEdgeSampling {
        WebCore::RectEdges<bool> sides;
        std::optional<WebCore::FixedContainerEdges> lastSent;
    };
    HashMap<WebCore::FrameIdentifier, FixedContainerEdgeSampling> m_fixedContainerEdgeSampling;
#if PLATFORM(GTK)
    WebCore::Color m_accentColor;
#endif

#if (PLATFORM(GTK) || PLATFORM(WPE)) && (USE(GBM) || OS(ANDROID))
    Vector<RendererBufferFormat> m_preferredBufferFormats;
#endif

#if ENABLE(APP_BOUND_DOMAINS)
    bool m_limitsNavigationsToAppBoundDomains { false };
    bool m_navigationHasOccured { false };
#endif

    bool m_lastNavigationWasAppInitiated { true };

    bool m_canUseCredentialStorage { true };

    bool m_didUpdateRenderingAfterCommittingLoad { false };
    bool m_isStoppingLoadingDueToProcessSwap { false };
    WebCore::URLKeepingBlobAlive m_blobURLLifetimeExtensionForNewWindowNavigation;
    bool m_skipDecidePolicyForResponseIfPossible { false };

#if HAVE(APP_ACCENT_COLORS)
    bool m_appUsesCustomAccentColor { false };
#endif

    OptionSet<DisallowLayoutViewportHeightExpansionReason> m_disallowLayoutViewportHeightExpansionReasons;
#if PLATFORM(IOS_FAMILY)
    WebCore::DeferrableOneShotTimer m_updateLayoutViewportHeightExpansionTimer;
    bool m_shouldRescheduleLayoutViewportHeightExpansionTimer { false };
#endif

    WeakPtr<WebCore::Node, WebCore::WeakPtrImplWithEventTargetData> m_lastNodeBeforeWritingSuggestions;

    bool m_textManipulationIncludesSubframes { false };

    Vector<String> m_corsDisablingPatterns;

    std::unique_ptr<WebCore::CachedPage> m_cachedPage;
    std::optional<WebCore::BackForwardFrameItemIdentifier> m_cachedPageForRestorationID;
    std::unique_ptr<WebCore::CachedPage> m_cachedPageForRestoration;

#if ENABLE(IPC_TESTING_API)
    bool m_ipcTestingAPIEnabled { false };
    VisitedLinkTableIdentifier m_visitedLinkTableID;
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    const RefPtr<WebCore::MediaSessionCoordinator> m_mediaSessionCoordinator;
#endif

#if ENABLE(GPU_PROCESS)
    const RefPtr<RemoteRenderingBackendProxy> m_remoteRenderingBackendProxy;
#endif

#if ENABLE(IMAGE_ANALYSIS)
    Vector<std::pair<WeakPtr<WebCore::HTMLElement, WebCore::WeakPtrImplWithEventTargetData>, Vector<CompletionHandler<void(RefPtr<WebCore::Element>&&)>>>> m_elementsPendingTextRecognition;
    std::optional<WebCore::HTMLMediaElementIdentifier> m_elementIsPerformingTextRecognitionInElementFullScreen;
#endif

#if ENABLE(WEBXR)
    const std::unique_ptr<PlatformXRSystemProxy> m_xrSystemProxy;
#endif

#if ENABLE(APP_HIGHLIGHTS)
    WebCore::HighlightVisibility m_appHighlightsVisible { WebCore::HighlightVisibility::Hidden };
#endif

    const Ref<WebHistoryItemClient> m_historyItemClient;

#if ENABLE(IMAGE_ANALYSIS)
    WeakHashSet<WebCore::Element, WebCore::WeakPtrImplWithEventTargetData> m_elementsToExcludeFromRemoveBackground;
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    String m_mediaPlaybackEnvironment;
    String m_mediaPlaybackEnvironmentURL;
    String m_displayCaptureEnvironment;
#endif

#if ENABLE(WRITING_TOOLS)
    const UniqueRef<TextAnimationController> m_textAnimationController;
    bool m_writingToolsAvailable { false };
#endif

    Vector<WebCore::TextExtraction::FilterRule> m_textExtractionFilterRules;
    RefPtr<WebCore::Page> m_textExtractionFilterPage;

    RefPtr<WebCore::NowPlayingMetadataObserver> m_nowPlayingMetadataObserver;
    std::unique_ptr<FrameInfoData> m_mainFrameNavigationInitiator;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    // The volume does not exist until PresentVolumetricScene has been sent, so an exit arriving before
    // then has nothing to dismiss and must cancel the request instead of racing it.
    enum class VolumetricSceneState : uint8_t { Pending, CancelledWhilePending, Presented, Dismissing };
    struct VolumetricSceneRequest {
        WeakPtr<WebCore::Element, WebCore::WeakPtrImplWithEventTargetData> element;
        VolumetricSceneState state { VolumetricSceneState::Pending };
        bool needsReconnection { false };
        Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>> interactionRegionContexts;
    };

    using VolumetricSceneMap = HashMap<WebCore::NodeIdentifier, VolumetricSceneRequest>;

    VolumetricSceneMap::const_iterator findPresentedVolumetricScene(const WebCore::ModelPlayer&) const;
    void notifyModelPlayerOfVolumetricSceneChange(const WebCore::Element&);

    // Keyed by node rather than layer: a reload changes the layer but not the node.
    VolumetricSceneMap m_volumetricSceneElements;
#endif

#if ENABLE(MODEL_PROCESS) && ENABLE(SPATIAL_PORTAL)
    HashMap<WebCore::PlatformLayerIdentifier, Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>> m_portalInteractionRegionContexts;
#endif

    mutable RefPtr<Logger> m_logger;

    bool m_backgroundTextExtractionEnabled { false };
    bool m_isPopup { false };

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    bool m_allowsImmersiveEnvironments { false };
#endif
};

#if !PLATFORM(IOS_FAMILY)
inline void WebPage::platformWillPerformEditingCommand() { }
inline bool WebPage::requiresPostLayoutDataForEditorState(const WebCore::LocalFrame&) const { return false; }
inline void WebPage::prepareToRunModalJavaScriptDialog() { }
inline void WebPage::didProgrammaticallyClearTextFormControl(const WebCore::HTMLTextFormControlElement&) { }
#endif

#if !ENABLE(IOS_TOUCH_EVENTS)
inline void WebPage::didDispatchClickEvent(const WebCore::PlatformMouseEvent&, WebCore::Node&) { }
#endif

#if !PLATFORM(MAC)
inline bool WebPage::shouldAvoidComputingPostLayoutDataForEditorState() const { return false; }
#endif

#if !PLATFORM(COCOA)
inline URL WebPage::adjustedLinkComponentsParametersForAdvancedPrivacyProtections(const URL& url, const URL&) { return url; }
inline void WebPage::setFindMatchRectsAreRequested(FindOverlayOwnerType, bool) { }
inline void WebPage::setFindMatchRectsNeedUpdate() { }
#endif

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebPage) \
    static bool isType(const API::Object& object) { return object.type() == API::Object::Type::BundlePage; } \
SPECIALIZE_TYPE_TRAITS_END()
