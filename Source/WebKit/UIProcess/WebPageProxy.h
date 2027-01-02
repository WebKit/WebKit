/**
 * Copyright (C) 2010-2026 Apple Inc. All rights reserved.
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

// Including more headers here slows down build times a lot.
// Use forward declarations and WebPageProxyInternals.h instead.
#include "APIObject.h"
#include "MessageReceiver.h"
#include "NavigationResponseProcessSwap.h"
#include "RemoteSnapshotIdentifier.h"
#include "RunJavaScriptResult.h"
#include "TextExtractionAssertionScope.h"
#include "Untrusted.h"
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/UserGestureTokenIdentifier.h>
#include <WebCore/SpeechRecognitionConnectionClientIdentifier.h>
#include <wtf/ApproximateTime.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Deque.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/OptionSet.h>
#include <wtf/ProcessID.h>
#include <wtf/RunLoop.h>
#include <wtf/SwiftBridging.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashSet.h>

#if USE(COORDINATED_GRAPHICS) && HAVE(DISPLAY_LINK)
#include "DisplayLinkObserverID.h"
#endif

#if ENABLE(BACK_FORWARD_LIST_SWIFT)
#include "WebBackForwardList.h"
#include "WebBackForwardListMessages.h"
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
#include "InputMethodState.h"
#endif

#if defined(__swift__) && OS(WINDOWS)
// The Swift C++ importer eagerly instantiates class-template members
// (including Vector<T>::span()), and MSVC's STL rejects std::span<T> when T
// is incomplete.
#include "WebFoundTextRange.h"
#include "WebPopupItem.h"
#include <WebCore/MarkupExclusionRule.h>
#include <WebCore/SearchPopupMenu.h>
#include <WebCore/TextExtractionTypes.h>
#include <WebCore/TextManipulationControllerManipulationFailure.h>
#include <WebCore/TextManipulationItem.h>
#endif

#if __has_include(<WebKitAdditions/WebPageProxyAdditionsIncludes.h>)
#include <WebKitAdditions/WebPageProxyAdditionsIncludes.h>
#endif

namespace API {
class Attachment;
class ContentWorld;
class ContextMenuClient;
class Data;
class DataTask;
class DiagnosticLoggingClient;
class Error;
class FindClient;
class FindMatchesClient;
class FormClient;
class FrameInfo;
class FullscreenClient;
class HistoryClient;
class HitTestResult;
class IconLoadingClient;
class LoaderClient;
class Navigation;
class NavigationAction;
class NavigationClient;
class NavigationResponse;
class PageConfiguration;
class PageLoadTiming;
class PolicyClient;
class ResourceLoadClient;
class TargetedElementInfo;
class TargetedElementRequest;
class TextRun;
class UIClient;
class URL;
class URLRequest;
class WebsitePolicies;
}

namespace Inspector {
enum class InspectorTargetType : uint8_t;
enum class NetworkInterceptOwner : uint8_t;
enum class NetworkInterceptionPhase : uint8_t;
struct InterceptPattern;
struct NetworkInterception;
struct NetworkInterceptionResolution;
}

namespace IPC {
struct AsyncReplyIDType;
using AsyncReplyID = AtomicObjectIdentifier<AsyncReplyIDType>;
class Decoder;
class FormDataReference;
class SharedBufferReference;
class Timeout;
enum class SendOption : uint8_t;
enum class SendSyncOption : uint8_t;
template<typename> class ConnectionSendSyncResult;
}

namespace JSC {
enum class MessageSource : uint8_t;
enum class MessageLevel : uint8_t;
};

namespace PAL {
class HysteresisActivity;
class SessionID;
enum class HysteresisState : bool;
}

namespace WTF {
template<DestructionThread> class CallbackAggregatorOnThread;
using CallbackAggregator = CallbackAggregatorOnThread<DestructionThread::Any>;
}

namespace WebCore {

class AuthenticationChallenge;
class CaptureDevice;
class CertificateInfo;
class Color;
class ColorSpace;
class ContentFilterUnblockHandler;
class CornerRadii;
class Cursor;
class DataSegment;
class DocumentSyncData;
class DoublePoint;
class DragData;
class Exception;
class FloatPoint;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
class FloatPoint3D;
#endif
class FloatQuad;
class FloatRect;
class FloatSize;
class FontAttributeChanges;
class FontChanges;
class FrameTreeSyncData;
class GraphicsLayer;
class ImageBufferBackend;
class InspectorOverlay;
class IntPoint;
class IntRect;
class IntSize;
class LayoutPoint;
class LayoutSize;
class LegacyWebArchive;
class NotificationResources;
class PlatformSpeechSynthesisUtterance;
class PlatformSpeechSynthesizer;
class PrivateClickMeasurement;
class PublicSuffix;
class QuirksData;
class Region;
class RegistrableDomain;
class ResourceError;
class ResourceLoader;
class ResourceRequest;
class ResourceResponse;
class ResourceTiming;
class RunLoopObserver;
class SecurityOrigin;
class SecurityOriginData;
class SelectionData;
class SelectionGeometry;
class SharedBuffer;
class SharedMemory;
class SharedMemoryHandle;
class SleepDisabler;
class SpeechRecognitionRequest;
class SubstituteData;
class TextCheckingRequestData;
class TextIndicator;
class ValidationBubble;

enum class LayoutMilestone : uint16_t;
enum class PaginationMode : uint8_t;
enum class ScrollDirection : uint8_t;
enum class ScrollbarOverlayStyle : uint8_t;
enum class ScrollbarStyle : uint8_t;

enum class ActivityState : uint16_t;
enum class AccessibilityMode : uint8_t;
enum class AccuracyMode : bool;
enum class AdjustViewSize : bool;
enum class AdvancedPrivacyProtections : uint16_t;
enum class AlternativeTextType : uint8_t;
enum class ArchiveError : uint8_t;
enum class AutocorrectionResponse : uint8_t;
enum class AutoplayEvent : uint8_t;
enum class AutoplayEventFlags : uint8_t;
enum class IPAddressSpace : uint8_t;
enum class BoxSide : uint8_t;
enum class BrowsingContextGroupSwitchDecision : uint8_t;
enum class CaretAnimatorType : uint8_t;
enum class CreateNewGroupForHighlight : bool;
enum class DOMPasteAccessCategory : uint8_t;
enum class DOMPasteAccessResponse : uint8_t;
enum class DataDetectorType : uint8_t;
enum class DataOwnerType : uint8_t;
enum class DeviceOrientationOrMotionPermissionState : uint8_t;
enum class DevicePostureType : uint8_t;
enum class DiagnosticLoggingDomain : uint8_t;
enum class DocumentIsolationPolicyValue : uint8_t;
enum class DragControllerAction : uint8_t;
enum class DragEventHandled : bool;
enum class DragHandlingMethod : uint8_t;
enum class DragOperation : uint8_t;
enum class DragSourceAction : uint8_t;
enum class EventMakesGamepadsVisible : bool;
enum class FocusDirection : uint8_t;
enum class FrameLoadType : uint8_t;
enum class HasActiveGeolocationRequests : bool;
enum class HasInsecureContent : bool;
enum class HighlightRequestOriginatedInApp : bool;
enum class HighlightVisibility : bool;
enum class InputMode : uint8_t;
enum class InterruptScrollAnimation : uint8_t;
enum class NavigationUpgradeToHTTPSBehavior : uint8_t;
enum class LayerTreeAsTextOptions : uint16_t;
enum class LayoutViewportConstraint : bool;
enum class LockBackForwardList : bool;
enum class MediaPlaybackTargetMockState : uint8_t;
enum class MediaProducerMediaCaptureKind : uint8_t;
enum class MediaProducerMediaState : uint32_t;
enum class MediaProducerMutedState : uint8_t;
enum class ModalContainerControlType : uint8_t;
enum class ModalContainerDecision : uint8_t;
enum class MouseEventPolicy : uint8_t;
enum class NavigationType : uint8_t;
enum class PermissionName : uint8_t;
enum class PermissionState : uint8_t;
enum class PlatformEventModifier : uint8_t;
enum class PlatformMediaSessionRemoteControlCommandType : uint8_t;
enum class PolicyAction : uint8_t;
enum class ReasonForDismissingAlternativeText : uint8_t;
enum class ReferrerPolicy : uint8_t;
enum class ReloadOption : uint8_t;
enum class RenderAsTextFlag : uint16_t;
enum class RenderingMode : uint8_t;
enum class ResourceResponseSource : uint8_t;
enum class RestoredFromBackForwardCache : bool;
enum class RouteSharingPolicy : uint8_t;
enum class RubberBandingBehavior : uint8_t;
enum class SandboxFlag : uint16_t;
enum class ScreenOrientationType : uint8_t;
enum class ScrollbarMode : uint8_t;
enum class ScrollGranularity : uint8_t;
enum class ScrollIsAnimated : bool;
enum class ScrollPinningBehavior : uint8_t;
enum class SelectionDirection : uint8_t;
enum class SessionHistoryVisibility : bool;
enum class ShouldGoToHistoryItem : uint8_t;
enum class ShouldOpenExternalURLsPolicy : uint8_t;
enum class ShouldRestoreFromBackForwardCache : uint8_t;
enum class ShouldSample : bool;
enum class ShouldTreatAsContinuingLoad : uint8_t;
enum class TextAnimationRunMode : uint8_t;
enum class TextCheckingType : uint8_t;
enum class TextGranularity : uint8_t;
enum class TextIndicatorDismissalAnimation : uint8_t;
enum class TextIndicatorLifetime : uint8_t;
enum class TouchAction : uint8_t;
enum class TrackingType : uint8_t;
enum class UserInterfaceLayoutDirection : bool;
enum class VideoFrameRotation : uint16_t;
enum class WheelEventProcessingSteps : uint8_t;
enum class WheelScrollGestureState : uint8_t;
enum class WillContinueLoading : bool;
enum class WillInternallyHandleFailure : bool;
enum class WritingDirection : uint8_t;

#if ENABLE(ATTACHMENT_ELEMENT)
enum class AttachmentAssociatedElementType : uint8_t;
#endif

struct AXDebugInfo;
struct AXRemoteFrameSelectedTextChange;
struct AccessibilityRemoteToken;
struct AccessibilitySearchCriteriaIPC;
struct AgentClusterAssignment;
struct AppHighlight;
struct ApplePayAMSUIRequest;
struct ApplicationManifest;
struct AriaNotifyData;
struct AttachmentIcon;
struct AttachmentIconRequest;
struct AttributedString;
struct BackForwardItemIdentifierType;
struct BackForwardFrameItemIdentifierType;
struct BlockPresentationIntent;
struct CaptureDeviceWithCapabilities;
struct CaptureSourceOrError;
struct CharacterRange;
struct ClientOrigin;
struct CompositionHighlight;
struct CompositionUnderline;
struct ContactInfo;
struct ContactsRequestData;
struct ContentRuleListMatchedRule;
struct ContentRuleListResults;
struct CryptoKeyData;
struct DataDetectorElementInfo;
struct DataListSuggestionInformation;
struct DateTimeChooserParameters;
struct DiagnosticLoggingDictionary;
struct DictationContextType;
struct DictionaryPopupInfo;
struct DocumentSecurityPolicy;
struct DocumentSyncSerializationData;
struct DragItem;
struct ElementContext;
struct ExceptionData;
struct ExceptionDetails;
struct FileChooserSettings;
struct FixedContainerEdges;
struct FocusOptions;
struct FontAttributes;
struct FrameGeometryUpdate;
struct FrameIdentifierType;
struct FrameTreeSyncSerializationData;
struct GrammarDetail;
struct HTMLModelElementCamera;
struct JSHandleIdentifierType;
struct ImageBufferParameters;
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
struct InheritedFrameState;
#endif
struct InspectorOverlayHighlight;
struct LayerHostingContextIdentifierType;
struct LinkIcon;
struct LinkDecorationFilteringData;
struct LiveRegionAnnouncementData;
struct MarkupExclusionRule;
struct MediaControlsContextMenuItem;
struct MediaDeviceHashSalts;
struct MediaKeySystemRequestIdentifierType;
struct MediaPlayerClientIdentifierType;
struct MediaPlayerIdentifierType;
struct MediaSessionIdentifierType;
struct MediaStreamRequest;
struct MediaUsageInfo;
struct MessageWithMessagePorts;
struct NavigationIdentifierType;
struct NotificationData;
struct NowPlayingInfo;
struct NowPlayingMetadata;
struct OrganizationStorageAccessPromptQuirk;
struct PageIdentifierType;
struct PermissionDescriptor;
struct PlatformLayerIdentifierType;
struct PlaybackTargetClientContextIdentifierType;
struct PromisedAttachmentInfo;
struct RecentSearch;
struct RemoteMessageCallFrame;
struct ResourceLoaderIdentifierType;
struct RemoteUserInputEventData;
struct ScrollUpdate;
struct ScrollingNodeIDType;
struct SerializedAttachmentData;
struct ShareDataWithParsedURL;
struct SleepDisablerIdentifierType;
struct SpeechRecognitionError;
struct SnapshotIdentifierType;
struct SystemPreviewInfo;
struct TargetedElementInfo;
struct TargetedElementRequest;
struct TextAlternativeWithRange;
struct TextCheckingResult;
struct TextEffectData;
struct TextIndicatorData;
struct TextManipulationControllerExclusionRule;
struct TextManipulationControllerManipulationFailure;
struct TextManipulationControllerManipulationResult;
struct TextManipulationItem;
struct TextRecognitionResult;
struct TranslationContextMenuInfo;
struct UserGestureTokenData;
struct UserMediaRequestIdentifierType;
struct ViewportArguments;
struct ViewportSegments;
struct WheelEventHandlingResult;
struct WindowFeatures;
struct WrappedCryptoKey;

#if ENABLE(WEB_AUTHN)
struct MockWebAuthenticationConfiguration;
struct DigitalCredentialsRequestData;

struct MobileDocumentRequest;
struct OpenID4VPMultisignedRequest;
struct OpenID4VPSignedRequest;
struct OpenID4VPUnsignedRequest;
using UnvalidatedDigitalCredentialRequest = Variant<MobileDocumentRequest, OpenID4VPSignedRequest, OpenID4VPMultisignedRequest, OpenID4VPUnsignedRequest>;
using DigitalCredentialsRawRequests = Vector<UnvalidatedDigitalCredentialRequest>;
struct DigitalCredentialsResponseData;
struct MobileDocumentRequest;
#endif

namespace TextExtraction {
struct FilterRuleData;
}

#if ENABLE(WRITING_TOOLS)
namespace WritingTools {
enum class Action : uint8_t;
enum class Behavior : uint8_t;
enum class RequestedTool : uint16_t;
enum class TextSuggestionState : uint8_t;

struct Context;
struct TextSuggestion;
struct Session;

using TextSuggestionID = WTF::UUID;
using SessionID = WTF::UUID;
}
#endif

template<typename> class ProcessQualified;
template<typename> class RectEdges;

using BackForwardItemIdentifier = ProcessQualified<ObjectIdentifier<BackForwardItemIdentifierType>>;
using BackForwardFrameItemIdentifier = ProcessQualified<ObjectIdentifier<BackForwardFrameItemIdentifierType>>;
using MarkableBackForwardItemIdentifier = WTF::Markable<BackForwardItemIdentifier>;
using MarkableBackForwardFrameItemIdentifier = WTF::Markable<BackForwardFrameItemIdentifier>;
using DictationContext = ObjectIdentifier<DictationContextType>;
using FramesPerSecond = unsigned;
using FloatBoxExtent = RectEdges<float>;
using FrameIdentifier = ObjectIdentifier<FrameIdentifierType>;
using IntDegrees = int32_t;
using HTMLMediaElementIdentifier = ObjectIdentifier<MediaPlayerClientIdentifierType>;
using JSHandleIdentifier = ProcessQualified<ObjectIdentifier<JSHandleIdentifierType>>;
using LayerHostingContextIdentifier = ObjectIdentifier<LayerHostingContextIdentifierType>;
using MediaControlsContextMenuItemID = uint64_t;
using MediaKeySystemRequestIdentifier = ObjectIdentifier<MediaKeySystemRequestIdentifierType>;
using MediaPlayerIdentifier = ObjectIdentifier<MediaPlayerIdentifierType>;
using MediaProducerMediaStateFlags = OptionSet<MediaProducerMediaState>;
using MediaProducerMutedStateFlags = OptionSet<MediaProducerMutedState>;
using MediaSessionIdentifier = ObjectIdentifier<MediaSessionIdentifierType>;
using NavigationIdentifier = ProcessQualified<ObjectIdentifier<NavigationIdentifierType>>;
using NowPlayingMetadataObserver = Observer<void(const NowPlayingMetadata&)>;
using PageIdentifier = ObjectIdentifier<PageIdentifierType>;
using PlatformDisplayID = uint32_t;
using PlatformLayerIdentifier = ProcessQualified<ObjectIdentifier<PlatformLayerIdentifierType>>;
using PlaybackTargetClientContextIdentifier = ProcessQualified<ObjectIdentifier<PlaybackTargetClientContextIdentifierType>>;
using PointerID = uint32_t;
using ResourceLoaderIdentifier = AtomicObjectIdentifier<ResourceLoaderIdentifierType>;
using ScopedResourceLoaderIdentifier = ProcessQualified<ResourceLoaderIdentifier>;
using SandboxFlags = OptionSet<SandboxFlag>;
using ScrollingNodeID = ProcessQualified<ObjectIdentifier<ScrollingNodeIDType>>;
using ScrollPosition = IntPoint;
using SleepDisablerIdentifier = ObjectIdentifier<SleepDisablerIdentifierType>;
using UserMediaRequestIdentifier = ObjectIdentifier<UserMediaRequestIdentifierType>;

} // namespace WebCore

OBJC_CLASS AMSUIEngagementTask;
OBJC_CLASS CALayer;
OBJC_CLASS NSArray;
OBJC_CLASS NSData;
OBJC_CLASS NSDictionary;
OBJC_CLASS NSEvent;
OBJC_CLASS NSFileWrapper;
OBJC_CLASS NSMenu;
OBJC_CLASS NSObject;
OBJC_CLASS NSString;
OBJC_CLASS NSView;
OBJC_CLASS NSWindow;
OBJC_CLASS QLPreviewPanel;
OBJC_CLASS STWebpageController;
OBJC_CLASS SYNotesActivationObserver;
OBJC_CLASS UIViewController;
OBJC_CLASS WebTextIndicatorLayer;
OBJC_CLASS WKQuickLookPreviewController;
OBJC_CLASS WKWebView;
OBJC_CLASS _WKRemoteObjectRegistry;

#if USE(GLIB)
typedef struct _WebKitWebView WebKitWebView;
#endif

struct WKPageInjectedBundleClientBase;
struct wpe_view_backend;

#if PLATFORM(WPE)
typedef struct _WPEView WPEView;
#endif

namespace WebCore {
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
class DynamicContentScalingDisplayList;
#endif
class ShareableBitmap;
class ShareableBitmapHandle;
class ShareableResourceHandle;
class Site;
class TransformationMatrix;
struct NodeIdentifierType;
struct ResolvedCaptionDisplaySettingsOptions;
struct TextAnimationData;
enum class ImageDecodingError : uint8_t;
enum class ExceptionCode : uint8_t;
enum class IFrameUnloadReason : bool;

using NodeIdentifier = ObjectIdentifier<NodeIdentifierType>;
}

namespace WebKit {

enum class LoginDetectionMethod : uint8_t;

class AboutSchemeHandler;
class AudioSessionRoutingArbitratorProxy;
class AuthenticationChallengeProxy;
class BrowsingContextGroup;
class BrowsingWarning;
class CallbackID;
class ContextMenuContextData;
class DownloadProxy;
class DrawingAreaProxy;
class FrameProcess;
class FrameState;
class GamepadData;
class GeolocationPermissionRequestManagerProxy;
class JavaScriptEvaluationResult;
class LayerTreeContext;
class ListDataObserver;
class MediaCapability;
class MediaKeySystemPermissionRequestManagerProxy;
class MediaSessionCoordinatorProxyPrivate;
class MediaUsageManager;
class NativeWebGestureEvent;
class NativeWebKeyboardEvent;
class NativeWebMouseEvent;
class NativeWebTouchEvent;
class NativeWebWheelEvent;
class NetworkIssueReporter;
class PageClient;
class PageLoadState;
class PageLoadStateObserverBase;
class PendingPostMessages;
class PlatformXRSystem;
class PlaybackSessionManagerProxy;
class ProcessActivityGroupContext;
class ProcessAssertion;
class ProcessThrottlerActivity;
class ProvisionalPageProxy;
class RemoteLayerTreeHost;
class RemoteLayerTreeNode;
class RemoteLayerTreeScrollingPerformanceData;
class RemoteLayerTreeTransaction;
class RemoteMediaSessionCoordinatorProxy;
class RemoteObjectRegistry;
class RemotePageProxy;
class RemoteScrollingCoordinatorProxy;
class RevealItem;
class SandboxExtensionHandle;
class SecKeyProxyStore;
class SessionHistoryTraversalQueue;
class SpeechRecognitionPermissionManager;
class SuspendedPageProxy;
class SystemPreviewController;
#if HAVE(WINDOW_CAPTURE)
class TabCaptureWindow;
#endif
class TextExtractionAssertionScope;
class TextExtractionCache;
class UserData;
class UserMediaPermissionRequestManagerProxy;
class UserMediaPermissionRequestProxy;
class VideoPresentationManagerProxy;
class ViewSnapshot;
class VisibleContentRectUpdateInfo;
class VisitedLinkStore;
class WebAuthenticatorCoordinatorProxy;
class WebAutomationSession;
class WebBackForwardCache;
class WebBackForwardCacheEntry;
#if ENABLE(BACK_FORWARD_LIST_SWIFT)
class WebBackForwardListWrapper;
#else
class WebBackForwardList;
using WebBackForwardListWrapper = WebBackForwardList;
#endif
class WebBackForwardListFrameItem;
class WebBackForwardListItem;
class WebBackForwardList;
class WebColorPickerClient;
class WebContextMenuItemData;
class WebContextMenuProxy;
class WebDateTimePicker;
class WebDeviceOrientationUpdateProviderProxy;
class WebEditCommandProxy;
class WebEvent;
class WebExtensionController;
class WebFramePolicyListenerProxy;
class WebFrameProxy;
class WebFullScreenManagerProxy;
#if ENABLE(FULLSCREEN_API)
class WebFullScreenManagerProxyClient;
#endif
class WebInspectorUIProxy;
class WebKeyboardEvent;
class WebMouseEvent;
class WebNavigationState;
class WebNotificationManagerMessageHandler;
class WebOpenPanelResultListenerProxy;
class WebPageDebuggable;
class WebPageGroup;
class WebPageInjectedBundleClient;
class WebPageInspectorController;
class WebPageLoadTiming;
class WebPageProxyMessageReceiverRegistration;
class WebPageProxyTesting;
class WebPhoneNumberPossessionCoordinatorProxy;
class WebPopupMenuProxy;
class WebPopupMenuProxyClient;
class WebPreferences;
class WebProcessProxy;
class WebScreenOrientationManagerProxy;
class WebTouchEvent;
class WebURLSchemeHandler;
class WebUserContentControllerProxy;
class WebViewDidMoveToWindowObserver;
class WebWheelEvent;
class WebWheelEventCoalescer;
class WebsiteDataStore;

#if PLATFORM(COCOA)
class MediaPermissionPromptForTesting;
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS)
class PortalPresentationManagerProxy;
#endif

struct AppPrivacyReportTestingData;
struct BackForwardItemIdentifiers;
struct ContextMenuForDragRequestIdentifierType;
struct DataDetectionResult;
struct DocumentEditingContext;
struct DocumentEditingContextRequest;
struct DownloadIDType;
struct DragEventForwardingData;
struct DynamicViewportSizeUpdate;
struct EditingRange;
struct EditorState;
struct FindOverlayGenerationType;
struct FindRequestIdentifierType;
struct FrameInfoData;
struct FrameTreeCreationParameters;
struct FrameTreeNodeData;
struct GeolocationIdentifierType;
#if PLATFORM(IOS_FAMILY)
struct FocusedElementInformation;
struct HardwareKeyboardState;
#endif
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
struct ImmersiveImageDetails;
#endif
struct InheritedSite;
struct InsertTextOptions;
struct InteractionInformationAtPosition;
struct InteractionInformationRequest;
struct JSHandleInfo;
struct KeyEventInterpretationContext;
struct LoadParameters;
struct MainFrameData;
struct MediaPermissionPromptCustomization;
struct MediaPermissionPromptResult;
struct PageData;
struct NavigationActionData;
struct NetworkResourceLoadIdentifierType;
struct PDFContextMenu;
struct PDFPluginIdentifierType;
struct PendingBackForwardIframeRestore;
struct PlatformPopupMenuData;
struct PolicyDecision;
struct PolicyDecisionConsoleMessage;
struct PrintInfo;
struct PrintPageInfo;
struct ResourceLoadInfo;
struct RemotePageParameters;
struct RunJavaScriptParameters;
struct SelectWithGestureResult;
struct SessionState;
struct SharedPreferencesForWebProcess;
struct TapIdentifierType;
struct TextCheckerRequestType;
struct TextExtractionRevisionType;
struct TransactionIDType;
struct URLSchemeTaskParameters;
struct UserMessage;
struct ViewWindowCoordinates;
struct WebAutocorrectionContext;
struct WebAutocorrectionData;
struct WebExtensionContentRuleListBlockedLoadInfo;
struct WebFoundTextRange;
struct WebHitTestResultData;
struct WebNavigationDataStore;
struct WebPageCreationParameters;
struct WebPageProxyIdentifierType;
struct WebPopupItem;
struct WebPreferencesStore;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
struct VolumetricSceneContentContext;
#endif
struct WebSpeechSynthesisVoice;
struct WebURLSchemeHandlerIdentifierType;
struct WebUndoStepIDType;
struct WebsitePoliciesData;

#if (PLATFORM(GTK) || PLATFORM(WPE)) && (USE(GBM) || OS(ANDROID))
struct RendererBufferFormat;
#endif

enum class ColorControlSupportsAlpha : bool;
enum class CompletesDoubleClick : bool;
enum class ContentAsStringIncludesChildFrames : bool;
enum class ContentInversion : uint8_t;
enum class DragControllerAction : uint8_t;
enum class EnhancedSecurity : uint8_t;
enum class FindDecorationStyle : uint8_t;
enum class FindOptions : uint16_t;
enum class ForceSoftwareCapturingViewportSnapshot : bool;
enum class GeolocationUsageState : uint8_t { None, Active, Recent };
enum class GestureRecognizerState : uint8_t;
enum class GestureType : uint8_t;
enum class HitTestAtPointError : uint8_t;
enum class InputType : uint8_t;
enum class LoadedWebArchive : bool;
enum class LockdownMode : bool;
enum class TextRecognitionUpdateResult : uint8_t;
enum class MediaPlaybackState : uint8_t;
enum class NavigatingToAppBoundDomain : bool;
enum class NegotiatedLegacyTLS : bool;
#if ENABLE(PDF_HUD)
enum class PDFAccessibilityDisplayModeState : uint8_t;
#endif
#if ENABLE(UNIFIED_PDF)
enum class PDFPluginDisplayMode : uint8_t;
#endif
enum class PasteboardAccessIntent : bool;
enum class ProcessSwapRequestedByClient : bool;
enum class ProcessTerminationReason : uint8_t;
enum class ProcessTerminationScope : uint8_t;
enum class ProcessThrottlerActivityType : bool;
enum class ProvisionalLoadIsReplaced : bool;
enum class ProvisionalURLIsRejected : bool;
enum class QuickLookPreviewActivity : uint8_t;
enum class RespectSelectionAnchor : bool;
enum class RotationMonitoringReason : uint8_t;
enum class SOAuthorizationLoadPolicy : bool;
enum class SameDocumentNavigationType : uint8_t;
enum class SelectionExtentAnchor : bool;
enum class SelectionFlags : uint8_t;
enum class SelectionTouch : uint8_t;
enum class ShouldExpectAppBoundDomainResult : bool;
enum class ShouldExpectSafeBrowsingResult : bool;
enum class ShouldWaitForInitialLinkDecorationFilteringData : bool;
enum class SnapshotOption : uint16_t;
enum class SyntheticEditingCommandType : uint8_t;
enum class TextAnimationType : uint8_t;
enum class TextInteractionSource : uint8_t;
enum class TextRecognitionUpdateResult : uint8_t;
enum class UndoOrRedo : bool;
enum class UserMediaDisplayCapturePromptType : uint8_t;
enum class WasNavigationIntercepted : bool;
enum class WebContentMode : uint8_t;
enum class WebEventModifier : uint8_t;
enum class WebEventPhase : uint8_t;
enum class WebEventType : uint32_t;
enum class WebEventInputSource : uint8_t;
enum class WebMouseEventSyntheticClickType : uint8_t;
enum class WindowKind : uint8_t;

using ActivityStateChangeID = uint64_t;
using ContextMenuForDragRequestIdentifier = ObjectIdentifier<ContextMenuForDragRequestIdentifierType>;
using DownloadID = ObjectIdentifier<DownloadIDType>;
using FindOverlayGeneration = MonotonicObjectIdentifier<FindOverlayGenerationType>;
using FindRequestIdentifier = ObjectIdentifier<FindRequestIdentifierType>;
using GeolocationIdentifier = ObjectIdentifier<GeolocationIdentifierType>;
using ImageBufferBackendHandle = Variant<
    WebCore::ShareableBitmapHandle
#if PLATFORM(COCOA)
    , MachSendRight
#endif
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    , WebCore::DynamicContentScalingDisplayList
#endif
>;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
using ImmersiveElementDetails = Variant<
    WebCore::LayerHostingContextIdentifier
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    , ImmersiveImageDetails
#endif
>;
#endif
using LayerHostingContextID = uint32_t;
using NetworkResourceLoadIdentifier = ObjectIdentifier<NetworkResourceLoadIdentifierType>;
using PDFPluginIdentifier = ObjectIdentifier<PDFPluginIdentifierType>;
using PlaybackSessionContextIdentifier = WebCore::ProcessQualified<WebCore::HTMLMediaElementIdentifier>;
using SnapshotOptions = OptionSet<SnapshotOption>;
using SpeechRecognitionPermissionRequestCallback = CompletionHandler<void(std::optional<WebCore::SpeechRecognitionError>&&)>;
using SpellDocumentTag = int64_t;
using TapIdentifier = ObjectIdentifier<TapIdentifierType>;
using TextCheckerRequestID = ObjectIdentifier<TextCheckerRequestType>;
using TextExtractionRevision = MonotonicObjectIdentifier<TextExtractionRevisionType>;
using TransactionIdentifier = MonotonicObjectIdentifier<TransactionIDType>;
using TransactionID = WebCore::ProcessQualified<TransactionIdentifier>;
using WebPageProxyIdentifier = ObjectIdentifier<WebPageProxyIdentifierType>;
using WebURLSchemeHandlerIdentifier = ObjectIdentifier<WebURLSchemeHandlerIdentifierType>;
using WebUndoStepID = ObjectIdentifier<WebUndoStepIDType>;

template<typename> struct ReplyWithConnectionType;
template<typename... Arguments> struct ReplyWithConnectionType<CompletionHandler<void(Arguments...)>> {
    using Type = CompletionHandler<void(IPC::Connection*, Arguments...)>;
};
template<typename Message> using ReplyWithConnection = typename ReplyWithConnectionType<typename Message::Reply>::Type;

class WebPageProxy final : public API::ObjectImpl<API::Object::Type::Page>, public IPC::MessageReceiver {
public:
    static Ref<WebPageProxy> create(PageClient&, WebProcessProxy&, Ref<API::PageConfiguration>&&);
    virtual ~WebPageProxy();

    void ref() const final { API::ObjectImpl<API::Object::Type::Page>::ref(); }
    void deref() const final { API::ObjectImpl<API::Object::Type::Page>::deref(); }

    USING_CAN_MAKE_WEAKPTR(IPC::MessageReceiver);

    static void forMostVisibleWebPageIfAny(PAL::SessionID, const WebCore::SecurityOriginData&, CompletionHandler<void(WebPageProxy*)>&&);

    const API::PageConfiguration& configuration() const LIFETIME_BOUND { return m_configuration.get(); }

    using Identifier = WebPageProxyIdentifier;

    Identifier identifier() const { return m_identifier; }
    NODELETE static WebPageProxy* fromIdentifier(std::optional<Identifier>);
    WebCore::PageIdentifier webPageIDInMainFrameProcess() const { return m_webPageID; }
    WebCore::PageIdentifier identifierInSiteIsolatedProcess() const { return webPageIDInMainFrameProcess(); }
    WebCore::PageIdentifier webPageIDInProcess(const WebProcessProxy&) const;
    void addDomainWithPageLevelStorageAccess(const WebCore::RegistrableDomain& topLevelDomain, const WebCore::RegistrableDomain& resourceDomain);
    void sendPageLevelStorageAccessToProcess(WebProcessProxy&, WebCore::PageIdentifier);
    void sendCORSDisablingPatternsToNetworkProcessIfNecessary(WebProcessProxy&, WebCore::PageIdentifier);
    void clearPageLevelStorageAccess() { m_domainsWithPageLevelStorageAccess.clear(); }
    bool hasWebPageInProcess(const WebProcessProxy&, WebCore::PageIdentifier);
    bool isTerminatedSubframeProcess(const WebProcessProxy&) const;
#if HAVE(IOSURFACE)
    void completeDisplayOnlyImage(RemoteSnapshotIdentifier, WebCore::FrameIdentifier rootFrameIdentifier, float scale, const WebCore::ColorSpace&, CompletionHandler<void(bool)>&&);
    void releaseDisplayOnlyImage(RemoteSnapshotIdentifier);
#endif
    RefPtr<WebProcessProxy> processForElementContext(const WebCore::ElementContext&);
    WebCore::PageIdentifier webPageIDInProcessForFrame(std::optional<WebCore::FrameIdentifier>);

    NODELETE PAL::SessionID sessionID() const;

    WebFrameProxy* mainFrame() const { return m_mainFrame.get(); }
    void setTopDocumentSyncData(Ref<WebCore::DocumentSyncData>&&);
    Ref<WebCore::DocumentSyncData> topDocumentSyncData() const;
    WebFrameProxy* focusedFrame() const LIFETIME_BOUND { return m_focusedFrame.get(); }
    WebFrameProxy* focusedOrMainFrame() const LIFETIME_BOUND { return m_focusedFrame ? m_focusedFrame.get() : m_mainFrame.get(); }
    void resetFocusedFrameIfInProcess(const WebProcessProxy&);
    void crossProcessFocusSearchWillStart();
    void crossProcessFocusSearchDidFinish(WebFrameProxy* frameToFocus);

    DrawingAreaProxy* drawingArea() const LIFETIME_BOUND { return m_drawingArea.get(); }
    NODELETE DrawingAreaProxy* provisionalDrawingArea() const;

    WebNavigationState& navigationState() LIFETIME_BOUND { return m_navigationState; }

    NODELETE WebsiteDataStore& websiteDataStore() LIFETIME_BOUND_EXCEPT_FOR_SWIFT;

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess(IPC::Connection&) const;

    void addPreviouslyVisitedPath(const String&);

    bool isLockdownModeExplicitlySet() const { return m_isLockdownModeExplicitlySet; }
    bool shouldEnableLockdownMode() const;

    EnhancedSecurity currentEnhancedSecurityState(const API::WebsitePolicies* = nullptr) const;

    bool hasSameGPUAndNetworkProcessPreferencesAs(const API::PageConfiguration&) const;
    bool hasSameGPUAndNetworkProcessPreferencesAs(const WebPageProxy&) const;

    void processIsNoLongerAssociatedWithPage(WebProcessProxy&);

    void isNoLongerAssociatedWithRemotePage(RemotePageProxy&);

#if ENABLE(DATA_DETECTION)
    NSArray *dataDetectionResults() LIFETIME_BOUND { return m_dataDetectionResults.get(); }
    void detectDataInAllFrames(OptionSet<WebCore::DataDetectorType>, CompletionHandler<void(DataDetectionResult&&)>&&);
    void removeDataDetectedLinks(CompletionHandler<void(DataDetectionResult&&)>&&);
#endif
        
#if PLATFORM(COCOA)
    RemoteScrollingCoordinatorProxy* scrollingCoordinatorProxy() const LIFETIME_BOUND { return m_scrollingCoordinatorProxy.get(); }
#endif

    WebBackForwardListWrapper& backForwardListWrapper() LIFETIME_BOUND { return m_backForwardList; }
#if ENABLE(BACK_FORWARD_LIST_SWIFT)
    WebBackForwardList& backForwardList() const LIFETIME_BOUND { return m_backForwardList->getImpl(); }
    WebBackForwardListMessageForwarder& backForwardListMessageReceiver() const LIFETIME_BOUND;
#else
    WebBackForwardList& backForwardList() const LIFETIME_BOUND { return m_backForwardList; }
    WebBackForwardList& backForwardListMessageReceiver() const LIFETIME_BOUND { return m_backForwardList; }
#endif

    bool addsVisitedLinks() const { return m_addsVisitedLinks; }
    void setAddsVisitedLinks(bool addsVisitedLinks) { m_addsVisitedLinks = addsVisitedLinks; }
    VisitedLinkStore& visitedLinkStore() LIFETIME_BOUND { return m_visitedLinkStore; }

    void exitFullscreenImmediately();
    void fullscreenMayReturnToInline();

    void suspend(CompletionHandler<void(bool)>&&);
    void resume(CompletionHandler<void(bool)>&&);
    bool isSuspended() const { return m_isSuspended; }

    NODELETE WebInspectorUIProxy* inspector() const;

    NODELETE GeolocationPermissionRequestManagerProxy& geolocationPermissionRequestManager() LIFETIME_BOUND;

    void resourceLoadDidSendRequest(ResourceLoadInfo&&, WebCore::ResourceRequest&&);
    void resourceLoadDidPerformHTTPRedirection(ResourceLoadInfo&&, WebCore::ResourceResponse&&, WebCore::ResourceRequest&&);
    void resourceLoadDidReceiveChallenge(ResourceLoadInfo&&, WebCore::AuthenticationChallenge&&);
    void resourceLoadDidReceiveResponse(ResourceLoadInfo&&, WebCore::ResourceResponse&&);
    void resourceLoadDidCompleteWithError(ResourceLoadInfo&&, WebCore::ResourceResponse&&, WebCore::ResourceError&&);

    void didChangeInspectorFrontendCount(uint32_t count) { m_inspectorFrontendCount = count; }
    unsigned inspectorFrontendCount() const { return m_inspectorFrontendCount; }
    bool hasInspectorFrontend() const { return m_inspectorFrontendCount > 0; }

    bool isControlledByAutomation() const { return m_controlledByAutomation; }
    void setControlledByAutomation(bool);
    void setResourceCachingDisabledByAutomation(bool);

    RefPtr<WebAutomationSession> activeAutomationSession() const;
    RefPtr<WebAutomationSession> automationSessionToNotify() const;

    WebPageInspectorController& inspectorController() LIFETIME_BOUND { return m_inspectorController.get(); }

#if PLATFORM(IOS_FAMILY)
    void showInspectorIndication();
    void hideInspectorIndication();
#endif

    void sendMessageToInspectorFrontend(IPC::Connection&, const String& targetId, RefPtr<StringImpl>&& message);
#if PLATFORM(COCOA)
    void takeConsoleScreenshot(IPC::Connection&, WebCore::FrameIdentifier, String&& identifier, std::optional<WebCore::IntRect>&&);
#if ENABLE(GPU_PROCESS)
    void takeConsoleScreenshotOfNode(IPC::Connection&, WebCore::FrameIdentifier, String&& identifier, WebCore::FrameIdentifier rootFrameID, RemoteSnapshotIdentifier);
#endif
    void discardConsoleScreenshot(IPC::Connection&, const String& identifier);
    bool canTakeConsoleScreenshotForFrame(const WebProcessProxy&, WebCore::FrameIdentifier);
#endif
    void frameDidPauseForDebugger(IPC::Connection&, WebCore::FrameIdentifier);
    void frameDidContinueForDebugger(IPC::Connection&, WebCore::FrameIdentifier);
    void debuggerDidPause(IPC::Connection&);
#if PLATFORM(MAC)
    void showFrameInspectorHighlight(IPC::Connection&, WebCore::FrameIdentifier, WebCore::InspectorOverlayHighlight&&);
    void hideFrameInspectorHighlight(IPC::Connection&, WebCore::FrameIdentifier);
    RetainPtr<NSDictionary> frameInspectorHighlightsForTesting() const;
#endif

    void getAllFrames(CompletionHandler<void(std::optional<FrameTreeNodeData>&&)>&&);
    void getAllFrameTreesForSiteIsolationTesting(CompletionHandler<void(Vector<FrameTreeNodeData>&&)>&&);
    void getBackForwardCacheEntryTopDocumentURLsForTesting(int relativeIndex, CompletionHandler<void(Vector<URL>&&)>&&);
    void getFrameTreesForBackForwardItem(int relativeIndex, CompletionHandler<void(Vector<FrameTreeNodeData>&&)>&&);
    void logFrameTree();

#if ENABLE(REMOTE_INSPECTOR)
    void setIndicating(bool);
    bool inspectable() const;
    void setInspectable(bool);
    String remoteInspectionNameOverride() const;
    void setRemoteInspectionNameOverride(const String&);
    void remoteInspectorInformationDidChange();
#endif

    void loadServiceWorker(const URL&, bool usingModules, CompletionHandler<void(bool success)>&&);

    WebUserContentControllerProxy& userContentController() LIFETIME_BOUND { return m_userContentController.get(); }

#if ENABLE(WK_WEB_EXTENSIONS)
    WebExtensionController* webExtensionController();
#endif

    NODELETE bool hasSleepDisabler() const;

#if ENABLE(FULLSCREEN_API)
    NODELETE WebFullScreenManagerProxy* fullScreenManager();
    void setFullScreenClientForTesting(std::unique_ptr<WebKit::WebFullScreenManagerProxyClient>&&);

    API::FullscreenClient& fullscreenClient() const LIFETIME_BOUND { return *m_fullscreenClient; }
    void setFullscreenClient(std::unique_ptr<API::FullscreenClient>&&);
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    PlaybackSessionManagerProxy* playbackSessionManager() LIFETIME_BOUND { return m_playbackSessionManager.get(); }
    NODELETE VideoPresentationManagerProxy* videoPresentationManager();
    void setMockVideoPresentationModeEnabled(bool);
#endif

    WebScreenOrientationManagerProxy* screenOrientationManager() LIFETIME_BOUND { return m_screenOrientationManager.get(); }

#if PLATFORM(IOS_FAMILY)
    bool allowsMediaDocumentInlinePlayback() const;
    void setAllowsMediaDocumentInlinePlayback(bool);

    void willOpenAppLink();
#endif

#if USE(SYSTEM_PREVIEW)
    SystemPreviewController* systemPreviewController() LIFETIME_BOUND { return m_systemPreviewController.get(); }
    void systemPreviewActionTriggered(WebProcessProxy&, const WebCore::SystemPreviewInfo&, const String&);
#endif

#if ENABLE(APPLE_PAY)
    void didCompleteApplePayPayment();
#endif

#if ENABLE(APPLE_PAY_AMS_UI)
    void startApplePayAMSUISession(IPC::Untrusted<URL>&&, WebCore::ApplePayAMSUIRequest&&, CompletionHandler<void(std::optional<bool>&&)>&&);
    void abortApplePayAMSUISession();
#endif

#if ENABLE(CONTEXT_MENUS)
    API::ContextMenuClient& contextMenuClient() LIFETIME_BOUND { return *m_contextMenuClient; }
    void setContextMenuClient(std::unique_ptr<API::ContextMenuClient>&&);
#endif

    API::FindClient& findClient() LIFETIME_BOUND { return *m_findClient; }
    void setFindClient(std::unique_ptr<API::FindClient>&&);
    API::FindMatchesClient& findMatchesClient() LIFETIME_BOUND { return *m_findMatchesClient; }
    void setFindMatchesClient(std::unique_ptr<API::FindMatchesClient>&&);
    API::DiagnosticLoggingClient* diagnosticLoggingClient() LIFETIME_BOUND { return m_diagnosticLoggingClient.get(); }
    void setDiagnosticLoggingClient(std::unique_ptr<API::DiagnosticLoggingClient>&&);
    void setFormClient(std::unique_ptr<API::FormClient>&&);
    void setNavigationClient(UniqueRef<API::NavigationClient>&&);
    void setHistoryClient(UniqueRef<API::HistoryClient>&&);
    void setLoaderClient(std::unique_ptr<API::LoaderClient>&&);
    void setPolicyClient(std::unique_ptr<API::PolicyClient>&&);
    void setInjectedBundleClient(const WKPageInjectedBundleClientBase*);
    void setResourceLoadClient(std::unique_ptr<API::ResourceLoadClient>&&);

    API::UIClient& uiClient() LIFETIME_BOUND { return *m_uiClient; }
    void setUIClient(std::unique_ptr<API::UIClient>&&);

#if PLATFORM(VISION)
    void dispatchWillPresentModalUI();
#endif

    API::IconLoadingClient& iconLoadingClient() LIFETIME_BOUND { return *m_iconLoadingClient; }
    void setIconLoadingClient(std::unique_ptr<API::IconLoadingClient>&&);

    void setPageLoadStateObserver(RefPtr<PageLoadStateObserverBase>&&);

    void initializeWebPage(const WebCore::Site&, WebCore::SandboxFlags, WebCore::ReferrerPolicy);
    void setDrawingArea(RefPtr<DrawingAreaProxy>&&);

    WeakPtr<SecKeyProxyStore> secKeyProxyStore(const WebCore::AuthenticationChallenge&);

    void makeViewBlankIfUnpaintedSinceLastLoadCommit();
        
    void close();
    bool tryClose();
    bool isClosed() const { return m_isClosed; }

    void setOpenedByDOM() { m_openedByDOM = true; }
    bool openedByDOM() const { return m_openedByDOM; }

#if ENABLE(DOCUMENT_PIP)
    bool isDocumentPictureInPicture() const;
#endif

    bool hasCommittedAnyProvisionalLoads() const { return m_hasCommittedAnyProvisionalLoads; }

    void setAlwaysUseRelatedPageProcess() { m_alwaysUseRelatedPageProcess = true; }
    bool alwaysUseRelatedPageProcess() const { return m_alwaysUseRelatedPageProcess; }

    bool preferFasterClickOverDoubleTap() const { return m_preferFasterClickOverDoubleTap; }

    void askClientToClose();

    void addPlatformLoadParameters(WebProcessProxy&, LoadParameters&);

    // Default values are in cpp file to avoid including headers from this header.
    RefPtr<API::Navigation> loadRequest(WebCore::ResourceRequest&&);
    RefPtr<API::Navigation> loadRequest(WebCore::ResourceRequest&&, WebCore::ShouldOpenExternalURLsPolicy);
    RefPtr<API::Navigation> loadRequest(WebCore::ResourceRequest&&, WebCore::ShouldOpenExternalURLsPolicy, WebCore::NavigationUpgradeToHTTPSBehavior);
    RefPtr<API::Navigation> loadRequest(WebCore::ResourceRequest&&, WebCore::ShouldOpenExternalURLsPolicy, WebCore::NavigationUpgradeToHTTPSBehavior, std::unique_ptr<NavigationActionData>&&, API::Object* userData = nullptr, bool isRequestFromClientOrUserInput = true, WebCore::AllowFragmentNavigationToCurrentURL = WebCore::AllowFragmentNavigationToCurrentURL::No);

    RefPtr<API::Navigation> loadFile(const String& fileURL, const String& resourceDirectoryURL, bool isAppInitiated = true, API::Object* userData = nullptr);
    RefPtr<API::Navigation> loadData(Ref<WebCore::SharedBuffer>&&, const String& MIMEType, const String& encoding, const String& baseURL, API::Object* userData = nullptr);
    RefPtr<API::Navigation> loadData(Ref<WebCore::SharedBuffer>&&, const String& MIMEType, const String& encoding, const String& baseURL, API::Object* userData, WebCore::ShouldOpenExternalURLsPolicy);
    RefPtr<API::Navigation> loadSimulatedRequest(WebCore::ResourceRequest&&, WebCore::ResourceResponse&&, Ref<WebCore::SharedBuffer>&&);
    void loadAlternateHTML(Ref<WebCore::DataSegment>&&, const String& encoding, const URL& baseURL, const URL& unreachableURL, RefPtr<API::WebsitePolicies>);

    void loadAndDecodeImage(WebCore::ResourceRequest&&, std::optional<WebCore::FloatSize>, size_t, CompletionHandler<void(std::expected<Ref<WebCore::ShareableBitmap>, WebCore::ResourceError>&&)>&&);
#if PLATFORM(COCOA)
    void getInformationFromImageData(Vector<uint8_t>&& data, CompletionHandler<void(std::expected<std::pair<String, Vector<WebCore::IntSize>>, WebCore::ImageDecodingError>&&)>&&);
    void getImageMetadata(Vector<uint8_t>&& data, CompletionHandler<void(std::expected<Vector<std::pair<String, float>>, WebCore::ImageDecodingError>&&)>&&);
    void createIconDataFromImageData(Ref<WebCore::SharedBuffer>&&, const Vector<unsigned>&, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void decodeImageData(Ref<WebCore::SharedBuffer>&&, std::optional<WebCore::FloatSize>, CompletionHandler<void(RefPtr<WebCore::ShareableBitmap>&&)>&&);
#endif

    void simulateDeviceMotionChange(double xAcceleration, double yAcceleration, double zAcceleration, double xAccelerationIncludingGravity, double yAccelerationIncludingGravity, double zAccelerationIncludingGravity, double xRotationRate, double yRotationRate, double zRotationRate);
    void simulateDeviceOrientationChange(double alpha, double beta, double gamma);

    void stopLoading();
    RefPtr<API::Navigation> reload(OptionSet<WebCore::ReloadOption>);

    RefPtr<API::Navigation> goForward();
    RefPtr<API::Navigation> goBack();

    enum class IsSessionRestoreNavigation : bool { No, Yes };
    RefPtr<API::Navigation> goToBackForwardItem(WebBackForwardListItem&, IsSessionRestoreNavigation = IsSessionRestoreNavigation::No);
    void tryRestoreScrollPosition();
    void didChangeBackForwardList(WebBackForwardListItem* addedItem, Vector<Ref<WebBackForwardListItem>>&& removed);
    void shouldGoToBackForwardListItem(WebCore::BackForwardItemIdentifier, bool inBackForwardCache, CompletionHandler<void(WebCore::ShouldGoToHistoryItem)>&&);
    void shouldGoToBackForwardListItemSync(WebCore::BackForwardItemIdentifier, CompletionHandler<void(WebCore::ShouldGoToHistoryItem)>&&);
    // IPC entry point: the reply-less message discards the navigation, so keep it void to avoid
    // instantiating RefPtr<API::Navigation>'s destructor in the generated receiver (which lacks the
    // complete API::Navigation type). The traversal queue uses the RefPtr-returning variant below.
    void goToBackForwardItemAtIndex(int32_t steps);
    RefPtr<API::Navigation> goToBackForwardItemAtIndexForTraversal(int32_t steps, CompletionHandler<void()>&&, WebBackForwardListItem* committedItem = nullptr);
    void enqueueHistoryTraversalDelta(int32_t delta);
    void enqueueHistoryTraversalToItem(WebCore::BackForwardFrameItemIdentifier, CompletionHandler<void(bool)>&&);
    int32_t inFlightTraversalDirection() const;

    // Whether a cursor move to itemID from the connection's process answers a main frame traversal that
    // goToBackForwardItem() dispatched to that process, and is the first to; marks the traversal answered if so.
    bool takeCursorMoveForDispatchedTraversal(const IPC::Connection&, WebCore::BackForwardItemIdentifier);

    bool shouldKeepCurrentBackForwardListItemInList(WebBackForwardListItem&);

    NODELETE bool willHandleHorizontalScrollEvents() const;

    void updateWebsitePolicies(const API::WebsitePolicies&);

    bool canShowMIMEType(const String& mimeType);

    String currentURL() const;

    NODELETE const WebCore::FloatBoxExtent& obscuredContentInsets() const LIFETIME_BOUND;
    NODELETE WebCore::FloatBoxExtent obscuredContentInsetsCopy() const;
    void setObscuredContentInsets(const WebCore::FloatBoxExtent&);

#if HAVE(NSREFRESHCONTROLLER)
    void setHasRefreshController(bool);
#endif

#if PLATFORM(MAC)
    void setObscuredContentInsetsAsync(const WebCore::FloatBoxExtent&);
    NODELETE WebCore::FloatBoxExtent pendingOrActualObscuredContentInsets() const;

    void scheduleSetObscuredContentInsetsDispatch();
    void dispatchSetObscuredContentInsets();

    void setAutomaticallyAdjustsContentInsets(bool);
    bool automaticallyAdjustsContentInsets() const { return m_automaticallyAdjustsContentInsets; }
    void updateContentInsetsIfAutomatic();

    double overflowHeightForTopScrollEdgeEffect() const { return m_overflowHeightForTopScrollEdgeEffect; }
    void setOverflowHeightForTopScrollEdgeEffect(double);

#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    enum class WindowIsInNativeFullScreen : bool { No, Yes };
    void setWindowIsInNativeFullScreen(WindowIsInNativeFullScreen);
    void setFullScreenTitlebarOverlayIsRevealed(bool);

    bool fullScreenTitlebarOverlayIsDisplayed() const { return m_windowIsInNativeFullScreen && m_fullScreenTitlebarOverlayIsRevealed; }
#endif

#if HAVE(NSVIEW_CORNER_CONFIGURATION)
    void setScrollbarAvoidanceCornerRadii(WebCore::CornerRadii&&);
#endif

#endif // PLATFORM(MAC)

    // Corresponds to the web content's `<meta name="theme-color">` or application manifest's `"theme_color"`.
    NODELETE WebCore::Color themeColor() const;

    void setShouldSuppressHDR(bool);

    NODELETE WebCore::Color underlayColor() const;
    void setUnderlayColor(const WebCore::Color&);

    void triggerBrowsingContextGroupSwitchForNavigation(WebCore::NavigationIdentifier, WebCore::BrowsingContextGroupSwitchDecision, const NavigationResponseForProcessSwap&, WebCore::ProcessIdentifier loadingWebProcess, NetworkResourceLoadIdentifier existingNetworkResourceLoadIdentifierToResume, MonotonicTime originalNavigationStartTime, CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&&);
    void triggerProcessSwapForEnhancedSecurity(WebCore::NavigationIdentifier, const WebCore::Site& responseSite, WebCore::ProcessIdentifier loadingWebProcess, NetworkResourceLoadIdentifier existingNetworkResourceLoadIdentifierToResume, MonotonicTime originalNavigationStartTime, CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&&);
    bool needsDocumentIsolationPolicyProcess(const URL&, WebCore::DocumentIsolationPolicyValue headerPolicy, bool isMainFrame) const;
    void triggerProcessSwapForDocumentIsolationPolicy(WebCore::NavigationIdentifier, const NavigationResponseForProcessSwap&, WebCore::ProcessIdentifier loadingWebProcess, NetworkResourceLoadIdentifier existingNetworkResourceLoadIdentifierToResume, MonotonicTime originalNavigationStartTime, CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&&);

    NODELETE WebCore::Color pageExtendedBackgroundColor() const;

    // Whether the page as currently displayed is light or dark. Without more specific information, based on the page
    // extended background color, and Unknown when that color isn't opaque, including when it is invalid because the
    // web view is transparent or its background doesn't extend beyond the page.
    enum class EffectivePageAppearance : uint8_t { Unknown, Light, Dark };
    NODELETE EffectivePageAppearance effectivePageAppearance() const;

    NODELETE WebCore::Color sampledPageTopColor() const;

#if __has_include(<WebKitAdditions/WebPageProxyAdditions.h>)
#include <WebKitAdditions/WebPageProxyAdditions.h>
#endif

    WebCore::Color underPageBackgroundColor() const;
    NODELETE WebCore::Color underPageBackgroundColorIgnoringPlatformColor() const;
    NODELETE WebCore::Color underPageBackgroundColorOverride() const;
    void setUnderPageBackgroundColorOverride(WebCore::Color&&);

    void viewWillStartLiveResize();
    void viewWillEndLiveResize();

    void setInitialFocus(bool forward, bool isKeyboardEventValid, RefPtr<WebKeyboardEvent>&&, CompletionHandler<void()>&&);
    
    void clearSelection(std::optional<WebCore::FrameIdentifier> = std::nullopt);
    void restoreSelectionInFocusedEditableElement();

    NODELETE PageClient* pageClient() const;

    void setViewNeedsDisplay(const WebCore::Region&);
    void requestScroll(const WebCore::FloatPoint& scrollPosition, const WebCore::IntPoint& scrollOrigin, WebCore::ScrollIsAnimated, WebCore::InterruptScrollAnimation);

    // FIXME: This is a scroll offset, unadjusted for content insets.
    WebCore::FloatPoint viewScrollPosition() const;

    void setNeedsScrollGeometryUpdates(bool);

    void setHasActiveAnimatedScrolls(bool isRunning);
#if USE(COORDINATED_GRAPHICS) && HAVE(DISPLAY_LINK)
    void setHasActiveAnimatedScrollsForAsyncScrolling(DisplayLinkObserverID, bool isRunning);
#endif

#if ENABLE(MODEL_PROCESS)
    bool hasModelElement() const;
    void setHasModelElement(bool);
#endif

    void setPrivateClickMeasurement(std::nullopt_t);
    void setPrivateClickMeasurement(WebCore::PrivateClickMeasurement&&);
    void setPrivateClickMeasurement(WebCore::PrivateClickMeasurement&&, String&& sourceDescription, String&& purchaser);
    void setPrivateClickMeasurementImmediately(WebCore::PrivateClickMeasurement&&);
    void simulatePrivateClickMeasurementConversion(int priority, int triggerData, const URL& sourceURL, const URL& destinationURL);

    struct EventAttribution {
        uint8_t sourceID;
        String destinationDomain;
        String sourceDescription;
        String purchaser;
    };
    NODELETE std::optional<EventAttribution> privateClickMeasurementEventAttribution() const;

    enum class ActivityStateChangeDispatchMode : bool { Deferrable, Immediate };
    enum class ActivityStateChangeReplyMode : bool { Asynchronous, Synchronous };
    void activityStateDidChange(OptionSet<WebCore::ActivityState> mayHaveChanged, ActivityStateChangeDispatchMode = ActivityStateChangeDispatchMode::Deferrable, ActivityStateChangeReplyMode = ActivityStateChangeReplyMode::Asynchronous);
    NODELETE bool isInWindow() const;
    void waitForDidUpdateActivityState(ActivityStateChangeID);
    void didUpdateActivityState() { m_waitingForDidUpdateActivityState = false; }

    WebCore::IntSize viewSize() const;
    NODELETE bool isViewVisible() const;
    NODELETE bool isViewFocused() const;
    NODELETE bool isViewWindowActive() const;

    NODELETE WindowKind windowKind() const;

    void selectAll();
    void executeEditCommand(const String& commandName, const String& argument = String());
    void executeEditCommand(const String& commandName, const String& argument, CompletionHandler<void()>&&);
    void validateCommand(const String& commandName, CompletionHandler<void(bool, int32_t)>&&);

    const EditorState& editorState() const LIFETIME_BOUND;
    bool canDelete() const { return hasSelectedRange() && isContentEditable(); }
    bool hasSelectedRange() const;
    bool isContentEditable() const;

    void increaseListLevel();
    void decreaseListLevel();
    void changeListType();
    void applyBlockPresentationIntent(const WebCore::BlockPresentationIntent&);

    void setBaseWritingDirection(WebCore::WritingDirection);

    NODELETE bool maintainsInactiveSelection() const;
    NODELETE void setMaintainsInactiveSelection(bool);
    void setEditable(bool);
    bool isEditable() const { return m_isEditable; }

    void activateMediaStreamCaptureInPage();
    NODELETE bool isMediaStreamCaptureMuted() const;
    void setMediaStreamCaptureMuted(bool);
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    void isConnectedToHardwareConsoleDidChange();
#endif
    NODELETE bool isAllowedToChangeMuteState() const;

    void requestFontAttributesAtSelectionStart(CompletionHandler<void(const WebCore::FontAttributes&)>&&);

    void setCanShowPlaceholder(const WebCore::ElementContext&, bool);

#if ENABLE(UI_SIDE_COMPOSITING)
    void updateVisibleContentRects(const VisibleContentRectUpdateInfo&, bool sendEvenIfUnchanged);
    void updateVisibleContentRectsLocally(const VisibleContentRectUpdateInfo&);
#if PLATFORM(MAC)
    bool isRedundantUnstableVisibleContentRectUpdate(const VisibleContentRectUpdateInfo&) const;
#endif

    WebCore::FloatRect updateVisibleContentRectsAndAdjustLayers(const VisibleContentRectUpdateInfo&, bool sendEvenIfUnchanged);
#endif
        
    void adjustLayersForLayoutViewport(const WebCore::FloatPoint& scrollPosition, const WebCore::FloatRect& layoutViewport, double scale);

    void stickyScrollingTreeNodeBeganSticking();

#if PLATFORM(COCOA)
    void scrollingNodeScrollViewDidScroll(WebCore::ScrollingNodeID);
    WebCore::FloatRect selectionBoundingRectInRootViewCoordinates() const;
#endif

#if PLATFORM(COCOA)
    using SelectWithGestureCompletionHandler = CompletionHandler<void(SelectWithGestureResult)>;
    void selectWithGesture(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, GestureType, GestureRecognizerState, bool isInteractingWithFocusedElement, SelectWithGestureCompletionHandler&&);

    void didReceivePositionInformation(const InteractionInformationAtPosition&, std::optional<WebCore::FrameIdentifier>);
    void requestPositionInformation(const InteractionInformationRequest&);
    void requestPositionInformationInFrame(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint pointInFrameRootViewCoordinates, const InteractionInformationRequest&);

    std::optional<std::pair<IPC::AsyncReplyID, Ref<IPC::Connection>>> takeOutstandingPositionInformationReply();

    void selectPositionAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, bool isInteractingWithFocusedElement, CompletionHandler<void()>&&);
    void updateSelectionWithExtentPoint(WebCore::IntPoint, bool isInteractingWithFocusedElement, RespectSelectionAnchor, CompletionHandler<void(bool)>&&);
    void updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint, WebCore::TextGranularity, bool isInteractingWithFocusedElement, TextInteractionSource, SelectionExtentAnchor, CompletionHandler<void(bool)>&&);
    void updateSelectionWithExtentPointAndBoundary(WebCore::IntPoint, WebCore::TextGranularity, bool isInteractingWithFocusedElement, TextInteractionSource, CompletionHandler<void(bool)>&&);
    void selectTextWithGranularityAtPoint(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, WebCore::TextGranularity, bool isInteractingWithFocusedElement, CompletionHandler<void(bool preventedByPage)>&&);
    void updateSelectionWithTouches(WebCore::IntPoint, SelectionTouch, bool baseIsStart, CompletionHandler<void(const WebCore::IntPoint&, SelectionTouch, OptionSet<SelectionFlags>)>&&);
    void updateSelectionWithTouch(WebCore::IntPoint, SelectionTouch, bool baseIsStart, CompletionHandler<void(bool selectionFlipped)>&&);
#endif

#if PLATFORM(MAC)
    void setWantsSelectionGeometryUpdates(bool);
#endif

#if ENABLE(UI_SIDE_COMPOSITING)
    double displayedContentScale() const;
    WebCore::FloatRect exposedContentRect() const;
    WebCore::FloatRect unobscuredContentRect() const;
    bool inStableState() const;
    WebCore::FloatRect unobscuredContentRectRespectingInputViewBounds() const;
    // When visual viewports are enabled, this is the layout viewport rect.
    WebCore::FloatRect layoutViewportRect() const;

    void resendLastVisibleContentRects();

    WebCore::FloatRect computeLayoutViewportRect(const WebCore::FloatRect& unobscuredContentRect, const WebCore::FloatRect& unobscuredContentRectRespectingInputViewBounds, const WebCore::FloatRect& currentLayoutViewportRect, double displayedContentScale, WebCore::LayoutViewportConstraint) const;
    WebCore::FloatRect unconstrainedLayoutViewportRect() const;
#endif

#if PLATFORM(IOS_FAMILY)
    void textInputContextsInRect(WebCore::FloatRect, CompletionHandler<void(const Vector<WebCore::ElementContext>&)>&&);
    void focusTextInputContextAndPlaceCaret(const WebCore::ElementContext&, const WebCore::IntPoint&, CompletionHandler<void(bool)>&&);

    void setShouldRevealCurrentSelectionAfterInsertion(bool);

    void setScreenIsBeingCaptured(bool);

    WebCore::FloatBoxExtent computedObscuredInset() const;

    void scrollingNodeScrollViewWillStartPanGesture(WebCore::ScrollingNodeID);
    void scrollingNodeScrollWillStartScroll(std::optional<WebCore::ScrollingNodeID>);
    void scrollingNodeScrollDidEndScroll(std::optional<WebCore::ScrollingNodeID>);

    WebCore::FloatSize overrideScreenSize();
    WebCore::FloatSize overrideAvailableScreenSize();

    void dynamicViewportSizeUpdate(const DynamicViewportSizeUpdate&);

    void setViewportConfigurationViewLayoutSize(const WebCore::FloatSize&, double scaleFactor, double minimumEffectiveDeviceWidth);
    void setSceneIdentifier(String&&);
    void setDeviceOrientation(WebCore::IntDegrees);
    WebCore::IntDegrees deviceOrientation() const { return m_deviceOrientation; }
    void setOverrideViewportArguments(const std::optional<WebCore::ViewportArguments>&);
    void willCommitLayerTree(TransactionID);

    void selectWithTwoTouches(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint from, WebCore::IntPoint to, GestureType, GestureRecognizerState, CompletionHandler<void(const WebCore::IntPoint&, GestureType, GestureRecognizerState, OptionSet<SelectionFlags>)>&&);
    void extendSelection(WebCore::TextGranularity, CompletionHandler<void()>&&);
    void extendSelection(WebCore::TextGranularity);
    void selectWordBackward();
    void extendSelectionForReplacement(CompletionHandler<void()>&&);
    void moveSelectionByOffset(int32_t offset, CompletionHandler<void()>&&);
    void selectPositionAtBoundaryWithDirection(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, WebCore::TextGranularity, WebCore::SelectionDirection, bool isInteractingWithFocusedElement, CompletionHandler<void()>&&);
    void moveSelectionAtBoundaryWithDirection(WebCore::TextGranularity, WebCore::SelectionDirection, CompletionHandler<void()>&&);
    void beginSelectionInDirection(WebCore::SelectionDirection, CompletionHandler<void(bool)>&&);
    void requestAutocorrectionData(const String& textForAutocorrection, CompletionHandler<void(WebAutocorrectionData)>&&);
    void applyAutocorrection(const String& correction, const String& originalText, bool isCandidate, CompletionHandler<void(String&&)>&&);
    bool applyAutocorrection(const String& correction, const String& originalText, bool isCandidate);
    void requestAutocorrectionContext();
    bool requestAutocorrectionContextAndWaitForReply(Seconds timeout);
    void handleAutocorrectionContext(const WebAutocorrectionContext&);
    void clearSelectionAfterTappingSelectionHighlightIfNeeded(WebCore::FloatPoint);
#if ENABLE(REVEAL)
    void requestRVItemInCurrentSelectedRange(CompletionHandler<void(const RevealItem&)>&&);
    void prepareSelectionForContextMenuWithLocationInView(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint, CompletionHandler<void(bool, const RevealItem&)>&&);
#endif
    void willInsertFinalDictationResult();
    void didInsertFinalDictationResult();
    void replaceDictatedText(const String& oldText, const String& newText);
    void replaceSelectedText(const String& oldText, const String& newText);
    void startInteractionWithPositionInformation(std::optional<WebCore::FrameIdentifier>, const InteractionInformationAtPosition&);
    void stopInteraction();
    void performActionOnElement(uint32_t action);
    void performActionOnElements(uint32_t action, Vector<WebCore::ElementContext>&&);
    void saveImageToLibrary(IPC::Connection&, WebCore::SharedMemoryHandle&& imageHandle, const String& authorizationToken);
    void focusNextFocusedElement(std::optional<WebCore::FrameIdentifier>, bool isForward, CompletionHandler<void()>&&);
    void setFocusedElementValue(std::optional<WebCore::FrameIdentifier>, const WebCore::ElementContext&, const String&);
    void setFocusedElementSelectedIndex(std::optional<WebCore::FrameIdentifier>, const WebCore::ElementContext&, uint32_t index, bool allowMultipleSelection = false);
    void setSelectElementIsOpen(std::optional<WebCore::FrameIdentifier>, const WebCore::ElementContext&, bool isOpen);
    void applicationDidEnterBackground();
    void applicationDidFinishSnapshottingAfterEnteringBackground();
    void applicationWillEnterForeground();
    bool lastObservedStateWasBackground() const { return m_lastObservedStateWasBackground; }
    void applicationWillResignActive();
    void applicationDidBecomeActive();
    void applicationDidEnterBackgroundForMedia();
    void applicationWillEnterForegroundForMedia();
    void contentSizeCategoryDidChange(const String& contentSizeCategory);
    void getSelectionContext(CompletionHandler<void(const String&, const String&, const String&)>&&);
    void handleTwoFingerTapAtPoint(const WebCore::IntPoint&, OptionSet<WebEventModifier>, TapIdentifier requestID);
    void handleTwoFingerTapAtPointInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, OptionSet<WebEventModifier>, TapIdentifier requestID);
    void setForceAlwaysUserScalable(bool);
    bool forceAlwaysUserScalable() const { return m_forceAlwaysUserScalable; }
    double layoutSizeScaleFactorFromClient() const { return m_viewportConfigurationLayoutSizeScaleFactorFromClient; }
    WebCore::FloatSize viewLayoutSize() const;
    double minimumEffectiveDeviceWidth() const { return m_viewportConfigurationMinimumEffectiveDeviceWidth; }
    void setMinimumEffectiveDeviceWidthWithoutViewportConfigurationUpdate(double minimumEffectiveDeviceWidth) { m_viewportConfigurationMinimumEffectiveDeviceWidth = minimumEffectiveDeviceWidth; }
    void setIsScrollingOrZooming(bool);
    void requestRectsForGranularityWithSelectionOffset(WebCore::TextGranularity, uint32_t offset, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&&);
    void requestRectsAtSelectionOffsetWithText(int32_t offset, const String&, CompletionHandler<void(const Vector<WebCore::SelectionGeometry>&)>&&);
    void autofillLoginCredentials(std::optional<WebCore::FrameIdentifier>, const String& username, const String& password);
    void storeSelectionForAccessibility(bool);
    void hardwareKeyboardAvailabilityChanged(HardwareKeyboardState);
    bool isScrollingOrZooming() const { return m_isScrollingOrZooming; }
    void requestEvasionRectsAboveSelection(CompletionHandler<void(const Vector<WebCore::FloatRect>&)>&&);
    void updateSelectionWithDelta(int64_t locationDelta, int64_t lengthDelta, CompletionHandler<void()>&&);
    void requestDocumentEditingContext(DocumentEditingContextRequest&&, CompletionHandler<void(DocumentEditingContext&&)>&&);
    void generateSyntheticEditingCommand(SyntheticEditingCommandType);
    void showDataDetectorsUIForPositionInformation(const InteractionInformationAtPosition&);

    void insertionPointColorDidChange();

    void shouldDismissKeyboardAfterTapAtPoint(WebCore::FloatPoint, CompletionHandler<void(bool)>&&);
    void shouldDismissKeyboardAfterTapAtPointInFrame(std::optional<WebCore::FrameIdentifier>, WebCore::FloatPoint, CompletionHandler<void(bool)>&&);

#if ENABLE(DRAG_SUPPORT)
    void requestDragStart(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask, CompletionHandler<void(bool)>&&);
    void requestAdditionalItemsForDragSession(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragSourceAction> allowedActionsMask, CompletionHandler<void(bool)>&&);
    void insertDroppedImagePlaceholders(const Vector<WebCore::IntSize>&, CompletionHandler<void(const Vector<WebCore::IntRect>&, RefPtr<WebCore::TextIndicator>)>&& reply);
    void willReceiveEditDragSnapshot();
    void didReceiveEditDragSnapshot(RefPtr<WebCore::TextIndicator>&&);
    void didConcludeDrop();
#endif
#endif // PLATFORM(IOS_FAMILY)

#if ENABLE(MODEL_PROCESS)
    void requestInteractiveModelElementAtPoint(WebCore::IntPoint);
    void didReceiveInteractiveModelElement(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::NodeIdentifier>);
    void stageModeSessionDidBegin(std::optional<WebCore::FrameIdentifier>, WebCore::NodeIdentifier, const WebCore::TransformationMatrix&);
    void stageModeSessionDidUpdate(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::NodeIdentifier>, const WebCore::TransformationMatrix&);
    void stageModeSessionDidEnd(std::optional<WebCore::FrameIdentifier>, std::optional<WebCore::NodeIdentifier>);
#endif

#if PLATFORM(COCOA)
    void insertTextPlaceholder(const WebCore::IntSize&, CompletionHandler<void(const std::optional<WebCore::ElementContext>&)>&&);
    void removeTextPlaceholder(const WebCore::ElementContext&, CompletionHandler<void()>&&);

    void startAutoscrollAtPosition(const WebCore::FloatPoint& positionInWindow);
    void cancelAutoscroll();
    bool isAutoscrolling() const { return m_autoscrollState == AutoscrollState::Active; }
#endif

#if ENABLE(DATA_DETECTION)
    void setDataDetectionResult(DataDetectionResult&&);
    void handleClickForDataDetectionResult(const WebCore::DataDetectorElementInfo&, const WebCore::IntPoint&);
#endif
    void didCommitLayerTree(const RemoteLayerTreeTransaction&, const std::optional<MainFrameData>&, const PageData&, const TransactionID&);
    void didCommitMainFrameData(const MainFrameData&, const TransactionID&);
#if PLATFORM(COCOA)
    void didReceiveFixedContainerEdges(IPC::Connection&, WebCore::FrameIdentifier, const WebCore::FixedContainerEdges&);
    void resendFixedContainerEdgeSamplingSides(WebCore::FrameIdentifier);
#endif
    void layerTreeCommitComplete();

#if ENABLE(UI_SIDE_COMPOSITING)
    // Takes the layout viewport parameters the web process sends with each main frame commit.
    // computeLayoutViewportRect() needs them all, or the layout viewport loses its minimum size and gets clamped
    // to the document origin, misplacing fixed and sticky layers.
    bool updateLayoutViewportParameters(const MainFrameData&);
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
    void cancelComposition(const String& compositionString);
    void deleteSurrounding(int64_t offset, unsigned characterCount);

    void setInputMethodState(std::optional<InputMethodState>&&);
#endif
        
    void requestScrollToRect(const WebCore::FloatRect& targetRect, const WebCore::FloatPoint& origin);
    void scrollToRect(const WebCore::FloatRect& targetRect, const WebCore::FloatPoint& origin);
    void setContentOffset(std::optional<int> x, std::optional<int> y, WebCore::ScrollIsAnimated);
    void scrollToEdge(WebCore::RectEdges<bool>, WebCore::ScrollIsAnimated);

#if PLATFORM(COCOA)
    _WKRemoteObjectRegistry* remoteObjectRegistry();
    RemoteObjectRegistry* uiRemoteObjectRegistry();

    void windowAndViewFramesChanged(const WebCore::FloatRect& viewFrameInWindowCoordinates, const WebCore::FloatPoint& accessibilityViewCoordinates);
    void setMainFrameIsScrollable(bool);
    bool shouldDelayWindowOrderingForEvent(Ref<WebMouseEvent>&&);
    void setRemoteLayerTreeRootNode(RemoteLayerTreeNode*);

#if PLATFORM(MAC)
    CALayer *acceleratedCompositingRootLayer() const;

    CALayer *headerBannerLayer() const;
    CALayer *footerBannerLayer() const;
    int headerBannerHeight() const;
    int footerBannerHeight() const;
#endif

    void setTextAsync(const String&);

    void insertTextAsync(const String&, const EditingRange& replacementRange, InsertTextOptions&&);
    void insertDictatedTextAsync(const String&, const EditingRange& replacementRange, const Vector<WebCore::TextAlternativeWithRange>&, InsertTextOptions&&);

    void addDictationAlternative(WebCore::TextAlternativeWithRange&&);
    void dictationAlternativesAtSelection(CompletionHandler<void(Vector<WebCore::DictationContext>&&)>&&);
    void clearDictationAlternatives(Vector<WebCore::DictationContext>&&);
    void setDictationStreamingOpacity(const String& hypothesisText, WebCore::CharacterRange streamingRangeInHypothesis, float opacity);
    void clearDictationStreamingOpacity();

    void hasMarkedText(CompletionHandler<void(bool)>&&);
    void isMarkedTextRequiredForComposition(CompletionHandler<void(bool)>&&);
    void getMarkedRangeAsync(CompletionHandler<void(const EditingRange&)>&&);
    void getSelectedRangeAsync(CompletionHandler<void(const EditingRange& selectedRange, const EditingRange& compositionRange)>&&);
    void characterIndexForPointAsync(const WebCore::IntPoint&, CompletionHandler<void(uint64_t)>&&);
    void firstRectForCharacterRangeAsync(const EditingRange&, CompletionHandler<void(const WebCore::IntRect&, const EditingRange&)>&&);
    void setCompositionAsync(const String& text, const Vector<WebCore::CompositionUnderline>&, const Vector<WebCore::CompositionHighlight>&, const HashMap<String, Vector<WebCore::CharacterRange>>&, const EditingRange& selectionRange, const EditingRange& replacementRange);
    void setWritingSuggestion(const String& text, const EditingRange& selectionRange);
    void confirmCompositionAsync();

    void setScrollPerformanceDataCollectionEnabled(bool);
    bool scrollPerformanceDataCollectionEnabled() const { return m_scrollPerformanceDataCollectionEnabled; }
    RemoteLayerTreeScrollingPerformanceData* scrollingPerformanceData() LIFETIME_BOUND { return m_scrollingPerformanceData.get(); }

    void addActivityStateUpdateCompletionHandler(CompletionHandler<void()>&&);
#endif // PLATFORM(COCOA)

#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    void scheduleActivityStateUpdate();
#endif

    void changeFontAttributes(WebCore::FontAttributeChanges&&);
    void changeFont(WebCore::FontChanges&&);

#if PLATFORM(MAC)
    void setCaretAnimatorType(WebCore::CaretAnimatorType);
    void setCaretBlinkingSuspended(bool);
    void attributedSubstringForCharacterRangeAsync(const EditingRange&, CompletionHandler<void(const WebCore::AttributedString&, const EditingRange&)>&&);

    void startWindowDrag();
#if ENABLE(DOCUMENT_PIP)
    void startDocumentPictureInPictureWindowDrag(IPC::Connection&);
#endif
    NSWindow *platformWindow();
    void rootViewToWindow(const WebCore::IntRect& viewRect, WebCore::IntRect& windowRect);

    RetainPtr<NSView> inspectorAttachmentView();

    CGRect boundsOfLayerInLayerBackedWindowCoordinates(CALayer *) const;
#endif // PLATFORM(MAC)

#if PLATFORM(GTK)
    GtkWidget* viewWidget();
#endif

#if PLATFORM(GTK) && HAVE(APP_ACCENT_COLORS)
    void accentColorDidChange();
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
    WPEView* wpeView() const;
#endif

    NODELETE const std::optional<WebCore::Color>& backgroundColor() const LIFETIME_BOUND;
    void setBackgroundColor(const std::optional<WebCore::Color>&);

#if USE(GRAPHICS_LAYER_TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)
    uint64_t viewWidget();
#endif

#if USE(LIBWPE)
    struct wpe_view_backend* viewBackend();
#endif

    void startDeferringResizeEvents();
    void flushDeferredResizeEvents();

    void startDeferringScrollEvents();
    void flushDeferredScrollEvents();

    void startDeferringIntersectionObservations();
    void flushDeferredIntersectionObservations();

    NODELETE bool isProcessingMouseEvents() const;
    void processNextQueuedMouseEvent();
    enum class UpdateProcessAwaitingMouseEventReply : bool { No, Yes };
    void sendMouseEvent(WebCore::FrameIdentifier, Ref<NativeWebMouseEvent>&&, std::optional<Vector<SandboxExtensionHandle>>&&, UpdateProcessAwaitingMouseEventReply = UpdateProcessAwaitingMouseEventReply::Yes);
    void handleMouseEvent(Ref<NativeWebMouseEvent>&&);
    void recordUIProcessUserActivation(const WebEvent&);
    void dispatchMouseDidMoveOverElementForModifierFlagsChange(Ref<NativeWebMouseEvent>&&);

    void doAfterProcessingAllPendingMouseEvents(CompletionHandler<void()>&&);
    void didFinishProcessingAllPendingMouseEvents();
    void flushPendingMouseEventCallbacks();

    void doAfterProcessingAllPendingKeyEvents(CompletionHandler<void()>&&);
    void didFinishProcessingAllPendingKeyEvents();
    void flushPendingKeyEventCallbacks();

#if ENABLE(TOUCH_EVENTS) && !ENABLE(IOS_TOUCH_EVENTS)
    void doAfterProcessingAllPendingWheelEvents(CompletionHandler<void()>&&);
    void didFinishProcessingAllPendingWheelEvents();
    void flushPendingWheelEventCallbacks();

    bool isProcessingTouchEvents() const;
    void doAfterProcessingAllPendingTouchEvents(CompletionHandler<void()>&&);
    void didFinishProcessingAllPendingTouchEvents();
    void flushPendingTouchEventCallbacks();
#endif

    NODELETE bool isProcessingWheelEvents() const;
    void handleNativeWheelEvent(Ref<NativeWebWheelEvent>&&);
    void interruptSyntheticMomentumScrolling();
    void continueWheelEventHandling(Ref<WebWheelEvent>&&, const WebCore::WheelEventHandlingResult&, std::optional<bool> willStartSwipe);
    void wheelEventHandlingCompleted(bool wasHandled);

#if PLATFORM(MAC)
    void dispatchTrackedPointerEvent(std::optional<WebCore::FrameIdentifier>, WebEventPhase, const WebCore::FloatPoint& locationInRootView, OptionSet<WebEventModifier>, CompletionHandler<void(bool wasCanceled)>&&);
#endif

    NODELETE bool isProcessingKeyboardEvents() const;
    void sendKeyEvent(Ref<NativeWebKeyboardEvent>&&);
    bool handleKeyboardEvent(Ref<NativeWebKeyboardEvent>&&);
#if PLATFORM(WIN)
    void dispatchPendingCharEvents(const NativeWebKeyboardEvent&);
#endif

#if ENABLE(MAC_GESTURE_EVENTS)
    void sendGestureEvent(WebCore::FrameIdentifier, Ref<NativeWebGestureEvent>&&);
    void handleGestureEvent(Ref<NativeWebGestureEvent>&&);
    void processNextQueuedGestureEvent();
#endif

#if ENABLE(IOS_TOUCH_EVENTS)
    void didBeginTouchPoint(WebCore::FloatPoint locationInRootView);
    void handlePreventableTouchEvent(NativeWebTouchEvent&);
    void handleUnpreventableTouchEvent(NativeWebTouchEvent&);

#elif ENABLE(TOUCH_EVENTS)
    void handleTouchEvent(IPC::Connection*, Ref<NativeWebTouchEvent>&&);
#endif
#if ENABLE(COORDINATED_TOUCH_EVENTS)
    OptionSet<WebCore::TouchAction> touchActionsForCurrentTouches() const;
#endif

#if PLATFORM(MAC)
    void showFontPanel();
    void showStylesPanel();
    void showColorPanel();
#endif

    void cancelPointer(WebCore::PointerID, const WebCore::IntPoint&);
    void touchWithIdentifierWasRemoved(WebCore::PointerID);
    void resetPointerCapture();

    void scrollBy(WebCore::ScrollDirection, WebCore::ScrollGranularity);
    void centerSelectionInVisibleArea();

    const String& toolTip() const LIFETIME_BOUND { return m_toolTip; }

    const String& userAgent() const LIFETIME_BOUND { return m_userAgent; }
    NODELETE String userAgentForURL(const URL&);
    void setApplicationNameForUserAgent(const String&);
    const String& applicationNameForUserAgent() const LIFETIME_BOUND { return m_applicationNameForUserAgent; }
    void setApplicationNameForDesktopUserAgent(const String& applicationName) { m_applicationNameForDesktopUserAgent = applicationName; }
    const String& applicationNameForDesktopUserAgent() const LIFETIME_BOUND { return m_applicationNameForDesktopUserAgent; }
    void setCustomUserAgent(String&&);
    const String& customUserAgent() const LIFETIME_BOUND { return m_customUserAgent; }
    static String standardUserAgent(const String& applicationName = String());
#if PLATFORM(IOS_FAMILY)
    String predictedUserAgentForRequest(const WebCore::ResourceRequest&) const;
#else
    String predictedUserAgentForRequest(const WebCore::ResourceRequest&) const { return userAgent(); }
#endif

    bool supportsTextEncoding() const;
    void setCustomTextEncodingName(const String&);
    String customTextEncodingName() const { return m_customTextEncodingName; }

    bool areActiveDOMObjectsAndAnimationsSuspended() const { return m_areActiveDOMObjectsAndAnimationsSuspended; }
    void resumeActiveDOMObjectsAndAnimations();
    void suspendActiveDOMObjectsAndAnimations();

    NODELETE double estimatedProgress() const;

    SessionState sessionState(Function<bool(WebBackForwardListItem&)>&& = nullptr) const;
    RefPtr<API::Navigation> restoreFromSessionState(SessionState, bool navigate);

    bool supportsTextZoom() const;
    double textZoomFactor() const { return m_textZoomFactor; }
    void setTextZoomFactor(double);

    NODELETE double pageZoomFactor() const;
    void setPageZoomFactor(double);

    void setPageAndTextZoomFactors(double pageZoomFactor, double textZoomFactor);

    NODELETE double minPageZoomFactor() const;
    NODELETE double maxPageZoomFactor() const;

    void scalePage(double scale, const WebCore::IntPoint& origin, CompletionHandler<void()>&&);
    void scalePageInViewCoordinates(double scale, const WebCore::IntPoint& centerInViewCoordinates);
    void scalePageRelativeToScrollPosition(double scale, const WebCore::IntPoint& origin);
    NODELETE double pageScaleFactor() const;
    void pageScaleFactorDidChange();

    // True when the UI process owns the page scale and applies it above the render tree. Always the case on iOS,
    // where it's UIScrollView's zoomScale, and on macOS with unified zoom enabled. This is the UI-process side
    // of Page::delegatesScaling().
    bool delegatesScalingToUIProcess() const;

    double viewScaleFactor() const { return m_viewScaleFactor; }
    void scaleView(double scale);
    void setShouldScaleViewToFitDocument(bool);
    
    NODELETE float deviceScaleFactor() const;
#if USE(GRAPHICS_LAYER_WC) || USE(GRAPHICS_LAYER_TEXTURE_MAPPER)
    float intrinsicDeviceScaleFactor() const { return m_intrinsicDeviceScaleFactor; }
#endif
    void setIntrinsicDeviceScaleFactor(float);
    std::optional<float> customDeviceScaleFactor() const { return m_customDeviceScaleFactor; }
    void setCustomDeviceScaleFactor(float, CompletionHandler<void()>&&);

    void accessibilitySettingsDidChange();
    NODELETE ContentInversion contentInversion() const;
    void setContentInversion(ContentInversion);
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void updateAccessibilityFrameGeometry();
    void scheduleAccessibilityFrameGeometryUpdate();
#endif

#if PLATFORM(MAC)
    NSDictionary *getAccessibilityWebProcessDebugInfo();
    NSArray *getAccessibilityWebProcessDebugInfoForAllProcesses();
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    void clearAccessibilityIsolatedTree();
#endif
#endif

    void windowScreenDidChange(WebCore::PlatformDisplayID);
#if PLATFORM(MAC)
    void displayNominalFramesPerSecondDidChange();
#endif
    std::optional<WebCore::PlatformDisplayID> displayID() const { return m_displayID; }

    void setUseFixedLayout(bool);
    void setFixedLayoutSize(const WebCore::IntSize&);
    bool useFixedLayout() const { return m_useFixedLayout; };
    NODELETE const WebCore::IntSize& fixedLayoutSize() const LIFETIME_BOUND;

    void setDefaultUnobscuredSize(const WebCore::FloatSize&);
    NODELETE WebCore::FloatSize defaultUnobscuredSize() const;
    void setMinimumUnobscuredSize(const WebCore::FloatSize&);
    NODELETE WebCore::FloatSize minimumUnobscuredSize() const;
    void setMaximumUnobscuredSize(const WebCore::FloatSize&);
    NODELETE WebCore::FloatSize maximumUnobscuredSize() const;

    void setViewExposedRect(std::optional<WebCore::FloatRect>);
    NODELETE std::optional<WebCore::FloatRect> viewExposedRect() const;

    void setAlwaysShowsHorizontalScroller(bool);
    void setAlwaysShowsVerticalScroller(bool);
    bool alwaysShowsHorizontalScroller() const { return m_alwaysShowsHorizontalScroller; }
    bool alwaysShowsVerticalScroller() const { return m_alwaysShowsVerticalScroller; }

    void listenForLayoutMilestones(OptionSet<WebCore::LayoutMilestone>);

    bool hasHorizontalScrollbar() const { return m_mainFrameHasHorizontalScrollbar; }
    bool hasVerticalScrollbar() const { return m_mainFrameHasVerticalScrollbar; }

    void setSuppressScrollbarAnimations(bool);
    bool areScrollbarAnimationsSuppressed() const { return m_suppressScrollbarAnimations; }

    void setScrollbarStyleOverride(std::optional<WebCore::ScrollbarStyle>);
    std::optional<WebCore::ScrollbarStyle> scrollbarStyleOverride() const { return m_scrollbarStyleOverride; }

    NODELETE WebCore::RectEdges<bool> pinnedState() const;
    WebCore::RectEdges<bool> pinnedStateIncludingAncestorsAtPoint(WebCore::FloatPoint);

    WebCore::RectEdges<bool> rubberBandableEdgesRespectingHistorySwipe(const WebWheelEvent&) const;
    NODELETE WebCore::RectEdges<bool> rubberBandableEdges() const;
    NODELETE void setRubberBandableEdges(WebCore::RectEdges<bool>);
    NODELETE void setRubberBandsAtLeft(bool);
    NODELETE void setRubberBandsAtRight(bool);
    NODELETE void setRubberBandsAtTop(bool);
    NODELETE void setRubberBandsAtBottom(bool);

    NODELETE bool alwaysBounceVertical() const;
    NODELETE void setAlwaysBounceVertical(bool);
    NODELETE bool alwaysBounceHorizontal() const;
    NODELETE void setAlwaysBounceHorizontal(bool);

    void setShouldUseImplicitRubberBandControl(bool shouldUseImplicitRubberBandControl) { m_shouldUseImplicitRubberBandControl = shouldUseImplicitRubberBandControl; }
    bool shouldUseImplicitRubberBandControl() const { return m_shouldUseImplicitRubberBandControl; }
        
    void setEnableVerticalRubberBanding(bool);
    NODELETE bool verticalRubberBandingIsEnabled() const;
    void setEnableHorizontalRubberBanding(bool);
    NODELETE bool horizontalRubberBandingIsEnabled() const;
        
    void setBackgroundExtendsBeyondPage(bool);
    NODELETE bool backgroundExtendsBeyondPage() const;

    void setPaginationMode(WebCore::PaginationMode);
    WebCore::PaginationMode paginationMode() const { return m_paginationMode; }
    void setPaginationBehavesLikeColumns(bool);
    bool paginationBehavesLikeColumns() const { return m_paginationBehavesLikeColumns; }
    void setPageLength(double);
    double pageLength() const { return m_pageLength; }
    void setGapBetweenPages(double);
    double gapBetweenPages() const { return m_gapBetweenPages; }
    unsigned pageCount() const { return m_pageCount; }

    void isJITEnabled(CompletionHandler<void(bool)>&&);
    void isEnhancedSecurityEnabled(CompletionHandler<void(bool)>&&);

#if PLATFORM(MAC)
    bool useFormSemanticContext() const;
    void semanticContextDidChange();
#endif

    void effectiveAppearanceDidChange();
    bool useDarkAppearance() const;
    bool useElevatedUserInterfaceLevel() const;
    void setUseColorAppearance(bool useDarkAppearance, bool useElevatedUserInterfaceLevel);
    void setUseDarkAppearanceForTesting(bool);
    void setCursorDidChangeCallbackForTesting(Function<void(const WebCore::Cursor&)>&& callback) { m_cursorDidChangeCallbackForTesting = WTF::move(callback); }
#if PLATFORM(MAC)
    void setDidPerformDictionaryLookupCallbackForTesting(Function<void(const WebCore::DictionaryPopupInfo&)>&& callback) { m_didPerformDictionaryLookupCallbackForTesting = WTF::move(callback); }
#endif

    WebCore::DataOwnerType dataOwnerForPasteboard(PasteboardAccessIntent) const;

#if PLATFORM(COCOA)
    // Called by the web process through a message.
    void registerWebProcessAccessibilityToken(std::span<const uint8_t>);
    // Called by the UI process when it is ready to send its tokens to the web process.
    void registerUIProcessAccessibilityTokens(WebCore::AccessibilityRemoteToken elementToken, WebCore::AccessibilityRemoteToken windowToken);
    using PasteboardTypeNames = Vector<String>;
    void replaceSelectionWithPasteboardData(const PasteboardTypeNames&, NOESCAPE std::span<const uint8_t>);
    bool readSelectionFromPasteboard(const String& pasteboardName);
    String stringSelectionForPasteboard();
    RefPtr<WebCore::SharedBuffer> dataSelectionForPasteboard(const String& pasteboardType);
    void makeFirstResponder();
    void assistiveTechnologyMakeFirstResponder();

    WebCore::ColorSpace colorSpace() const;

#if ENABLE(MULTI_REPRESENTATION_HEIC)
    void insertMultiRepresentationHEIC(NSData *, NSString *);
#endif
#endif

    void didSetPageScaleFactor(IPC::Connection&, double);
    void viewScaleFactorDidChange(IPC::Connection&, double);
    void pluginScaleFactorDidChange(IPC::Connection&, double);
    void pluginZoomFactorDidChange(IPC::Connection&, double);

    // Find.
    void findString(const String&, OptionSet<FindOptions>, unsigned maxMatchCount);
    void findString(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(bool)>&&);
    void findStringMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount);
    void getImageForFindMatch(int32_t matchIndex);
    void selectFindMatch(int32_t matchIndex);
    void indicateFindMatch(int32_t matchIndex);
    void hideFindUI();
    bool isCurrentFindRequest(FindRequestIdentifier) const;
    void didSendFindSelection(FindRequestIdentifier);
    void countStringMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount);
    void replaceMatches(Vector<uint32_t>&& matchIndices, const String& replacementText, bool selectionOnly, CompletionHandler<void(uint64_t)>&&);
    void setTextIndicator(RefPtr<WebCore::TextIndicator>&&, WebCore::TextIndicatorLifetime);
    void updateTextIndicator(RefPtr<WebCore::TextIndicator>&&);
    void setTextIndicatorAnimationProgress(float);
    void clearTextIndicator();
    void clearTextIndicatorWithAnimation(WebCore::TextIndicatorDismissalAnimation);
    void teardownTextIndicatorLayer();
    void startTextIndicatorFadeOut();
#if PLATFORM(COCOA)
    WebCore::TextIndicator* textIndicator() const LIFETIME_BOUND { return m_textIndicator.get(); }
    void setIsTextIndicatorFadeSuspendedForTesting(bool suspended) { m_isTextIndicatorFadeSuspendedForTesting = suspended; }
#endif

    void findTextRangesForStringMatches(const String&, OptionSet<FindOptions>, unsigned maxMatchCount, CompletionHandler<void(Vector<WebFoundTextRange>&&)>&&);
    void replaceFoundTextRangeWithString(const WebFoundTextRange&, const String&);
    void decorateTextRangeWithStyle(const WebFoundTextRange&, FindDecorationStyle);
    void scrollTextRangeToVisible(const WebFoundTextRange&);
    void clearAllDecoratedFoundText();
    void didBeginTextSearchOperation();
    void didEndTextSearchOperation();

    void requestRectForFoundTextRange(const WebFoundTextRange&, CompletionHandler<void(WebCore::FloatRect)>&&);
    void addLayerForFindOverlay(CompletionHandler<void(std::optional<WebCore::PlatformLayerIdentifier>)>&&);
    void removeLayerForFindOverlay(CompletionHandler<void()>&&);

    void getContentsAsString(ContentAsStringIncludesChildFrames, CompletionHandler<void(const String&)>&&);
#if PLATFORM(COCOA)
    void getContentsAsAttributedString(CompletionHandler<void(const WebCore::AttributedString&)>&&);
    void getSelectionAsAttributedStringForTesting(CompletionHandler<void(const WebCore::AttributedString&)>&&);
    void getAttributedStringsForRemoteFrames(IPC::Connection&, WebCore::FrameIdentifier rootFrameIdentifier, const Vector<WebCore::FrameIdentifier>&, CompletionHandler<void(HashMap<WebCore::FrameIdentifier, WebCore::AttributedString>&&)>&&);
#endif
    void getBytecodeProfile(CompletionHandler<void(const String&)>&&);
    void getSamplingProfilerOutput(CompletionHandler<void(const String&)>&&);

#if ENABLE(MHTML)
    void getContentsAsMHTMLData(CompletionHandler<void(API::Data*)>&&);
#endif
    void saveResources(WebFrameProxy*, const Vector<WebCore::MarkupExclusionRule>&, const String& directory, const String& suggestedMainResourceName, const String& originalURLsFileName, CompletionHandler<void(std::expected<void, WebCore::ArchiveError>)>&&);
    void getMainResourceDataOfFrame(WebFrameProxy*, CompletionHandler<void(API::Data*)>&&);
    void getResourceDataFromFrame(WebFrameProxy&, API::URL*, CompletionHandler<void(API::Data*)>&&);
    void getRenderTreeExternalRepresentation(CompletionHandler<void(const String&)>&&);
    void getSelectionOrContentsAsString(CompletionHandler<void(const String&)>&&);
    void getSelectionOrContentsAsString(WebCore::FrameIdentifier, CompletionHandler<void(const String&)>&&);
    void getSourceForFrame(WebFrameProxy*, CompletionHandler<void(const String&)>&&);
#if PLATFORM(COCOA)
    void getWebArchiveData(CompletionHandler<void(API::Data*)>&&);
    void getWebArchiveDataWithFrame(WebFrameProxy&, CompletionHandler<void(API::Data*)>&&);
    void getWebArchiveDataWithSelectedFrames(WebFrameProxy&, const std::optional<HashSet<WebCore::FrameIdentifier>>&, CompletionHandler<void(API::Data*)>&&);
#endif
    using RunJavaScriptInFrameCompletionHandler = CompletionHandler<void(RunJavaScriptResult&&)>;
    void runJavaScriptInMainFrame(RunJavaScriptParameters&&, bool, RunJavaScriptInFrameCompletionHandler&&);
    void runJavaScriptInFrameInScriptWorld(RunJavaScriptParameters&&, std::optional<WebCore::FrameIdentifier>, API::ContentWorld&, bool, RunJavaScriptInFrameCompletionHandler&&);
    void clearContentWorld(API::ContentWorld&, CompletionHandler<void()>&&);
    void getAccessibilityTreeData(CompletionHandler<void(API::Data*)>&&);
    void updateRenderingWithForcedRepaint(CompletionHandler<void()>&&);

#if HAVE(WINDOW_CAPTURE)
    RefPtr<TabCaptureWindow> tabCaptureWindow();
    void updateTabCaptureWindowSize();
    void updateTabCaptureWindowCursor();
    std::optional<WebCore::FloatPoint> tabCaptureWindowCursorLocationForTesting() const;
    void tabCaptureWindowStateDidChange();
#endif

    float headerHeightForPrinting(WebFrameProxy&);
    float footerHeightForPrinting(WebFrameProxy&);
    void drawHeaderForPrinting(WebFrameProxy&, WebCore::FloatRect&&);
    void drawFooterForPrinting(WebFrameProxy&, WebCore::FloatRect&&);
    void drawPageBorderForPrinting(WebFrameProxy&, WebCore::FloatSize&&);

#if PLATFORM(COCOA)
    void performDictionaryLookupAtLocation(const WebCore::FloatPoint&);
    void performDictionaryLookupAtLocationInFrame(WebCore::FrameIdentifier, const WebCore::FloatPoint&);
#endif

    enum class WillContinueLoadInNewProcess : bool { No, Yes };
    void receivedPolicyDecision(WebProcessProxy& processReceivingPolicyDecision, WebCore::PolicyAction, API::Navigation*, std::optional<std::pair<Ref<API::WebsitePolicies>, Ref<WebProcessProxy>>>&&, Ref<API::NavigationAction>&&, WillContinueLoadInNewProcess, std::optional<SandboxExtensionHandle>, std::optional<PolicyDecisionConsoleMessage>&&, CompletionHandler<void(PolicyDecision&&)>&&);
    void receivedNavigationResponsePolicyDecision(WebProcessProxy& processReceivingPolicyDecision, WebCore::PolicyAction, API::Navigation*, const WebCore::ResourceRequest&, Ref<API::NavigationResponse>&&, CompletionHandler<void(PolicyDecision&&)>&&);
    URL topLevelCreationURL(const URL&, bool isMainFrame) const;
    bool topLevelIsSecureContext(const URL&, bool isMainFrame) const;
    void recordAgentClusterKeying(const API::Navigation&);
    void updateAgentClusterAssignmentForContinuingLoad(API::Navigation&, BrowsingContextGroup&, bool isMainFrame);
    void receivedNavigationActionPolicyDecision(WebProcessProxy&, WebCore::PolicyAction, API::Navigation&, Ref<API::NavigationAction>&&, ProcessSwapRequestedByClient, WebFrameProxy&, const FrameInfoData&, WasNavigationIntercepted, std::optional<PolicyDecisionConsoleMessage>&&, CompletionHandler<void(PolicyDecision&&)>&&);

    void authorizeDownloadForProcess(WebProcessProxy&, DownloadID, CompletionHandler<void()>&&);

    void backForwardRemovedItem(WebCore::BackForwardFrameItemIdentifier);

#if ENABLE(DRAG_SUPPORT)    
    // Drag and drop support.
    void dragEntered(WebCore::DragData&, const String& dragStorageName = String());
    void dragUpdated(WebCore::DragData&, const String& dragStorageName = String());
    void dragExited(WebCore::DragData&);
    void performDragOperation(WebCore::DragData&, const String& dragStorageName, SandboxExtensionHandle&&, Vector<SandboxExtensionHandle>&&);

    void didPerformDragControllerAction(std::optional<WebCore::DragOperation>, WebCore::DragHandlingMethod, bool mouseIsOverFileInput, unsigned numberOfItemsToBeAccepted, const WebCore::IntRect& insertionRect, const WebCore::IntRect& editableElementRect);
    void doAfterProcessingAllPendingDragUpdates(CompletionHandler<void()>&&);
    void dragEnded(const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragOperation>);
    void didStartDrag(const std::optional<WebCore::FrameIdentifier>& = std::nullopt);
    void dragCancelled(const std::optional<WebCore::FrameIdentifier>& = std::nullopt);
    void setDragCaretRect(const WebCore::IntRect&);
#if PLATFORM(COCOA)
    void propagateDragAndDrop(DragEventForwardingData&&, const String&, WebCore::DragData&&);
    void startDrag(IPC::Connection&, const WebCore::DragItem&, OptionSet<WebCore::DragOperation> dragSourceOperationMask, WebCore::ShareableBitmapHandle&& dragImageHandle, const std::optional<WebCore::NodeIdentifier>&, const std::optional<WebCore::FrameIdentifier>&);
    void setPromisedDataForImage(IPC::Connection&, const String& pasteboardName, Ref<WebCore::SharedBuffer>&& imageData, const String& imageUTI, RefPtr<WebCore::SharedBuffer>&& tiffData, const String& filename, const String& extension,
        const String& title, const String& url, const String& visibleURL, RefPtr<WebCore::SharedBuffer>&& archiveData, const String& originIdentifier);
#endif
#if PLATFORM(GTK) || PLATFORM(WPE)
    void startDrag(WebCore::SelectionData&&, OptionSet<WebCore::DragOperation>, std::optional<WebCore::ShareableBitmapHandle>&& dragImage, WebCore::IntPoint&& dragImageHotspot);
    const Deque<Ref<NativeWebMouseEvent>>& mouseEventQueue() const LIFETIME_BOUND;
#endif
#if ENABLE(MODEL_PROCESS)
    void modelDragEnded(const WebCore::NodeIdentifier);
#endif
#endif

    void processDidBecomeUnresponsive(WebProcessProxy&);
    void processDidBecomeResponsive(WebProcessProxy&);
    void resetStateAfterProcessTermination(ProcessTerminationReason);
    void provisionalProcessDidTerminate();
    void provisionalLoadWasCancelledBeforeStarting(WebCore::NavigationIdentifier);
    void markProcessesIneligibleForWebProcessCache();
    void mainFrameProcessDidTerminate(WebProcessProxy&);
    void nonMainFrameProcessDidTerminate(WebProcessProxy&);
    void dispatchProcessDidTerminate(ProcessID, ProcessTerminationScope, ProcessTerminationReason);
    bool hasCommittedFrameInProcess(const WebProcessProxy&) const;
    void willChangeProcessIsResponsive();
    void didChangeProcessIsResponsive();

#if PLATFORM(IOS_FAMILY)
    void processWillBecomeSuspended(WebProcessProxy&);
    void processWillBecomeForeground(WebProcessProxy&);
#endif

    void processDidUpdateThrottleState();

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    void didCreateContextInWebProcessForVisibilityPropagation(LayerHostingContextID);
    LayerHostingContextID contextIDForVisibilityPropagationInWebProcess() const { return m_contextIDForVisibilityPropagationInWebProcess; }
#if ENABLE(GPU_PROCESS)
    void didCreateContextInGPUProcessForVisibilityPropagation(LayerHostingContextID);
    LayerHostingContextID contextIDForVisibilityPropagationInGPUProcess() const { return m_contextIDForVisibilityPropagationInGPUProcess; }
#endif
#if ENABLE(MODEL_PROCESS)
    void didCreateContextInModelProcessForVisibilityPropagation(LayerHostingContextID);
    LayerHostingContextID contextIDForVisibilityPropagationInModelProcess() const { return m_contextIDForVisibilityPropagationInModelProcess; }
#endif
#endif

#if ENABLE(GPU_PROCESS)
    void gpuProcessDidFinishLaunching();
    void gpuProcessExited(ProcessTerminationReason);
#endif

#if ENABLE(MODEL_PROCESS)
    void modelProcessDidFinishLaunching();
    void modelProcessExited(ProcessTerminationReason);
#endif

#if !PLATFORM(COCOA)
    void enterAcceleratedCompositingMode(const LayerTreeContext&);
    void exitAcceleratedCompositingMode();
    void updateAcceleratedCompositingMode(const LayerTreeContext&);
#endif

    void addEditCommand(WebEditCommandProxy&);
    void removeEditCommand(WebEditCommandProxy&);
    void registerEditCommand(Ref<WebEditCommandProxy>&&, UndoOrRedo);

    bool canUndo();
    bool canRedo();
    uint64_t addPendingUndoRedo(WebUndoStepID, UndoOrRedo, WebCore::ProcessIdentifier);
    void removePendingUndoRedo(WebUndoStepID, WebCore::ProcessIdentifier);

#if PLATFORM(COCOA)
    void registerKeypressCommandName(const String& name) { m_knownKeypressCommandNames.add(name); }
    bool isValidKeypressCommandName(const String& name) const { return m_knownKeypressCommandNames.contains(name); }
#endif

    WebProcessProxy& ensureRunningProcess() LIFETIME_BOUND;
    WebProcessProxy& siteIsolatedProcess() const LIFETIME_BOUND { return m_legacyMainFrameProcess; }

    static RefPtr<WebPageProxy> leastRecentlyVisiblePageToUnload();

    // rdar://168057355
    WebProcessProxy* WTF_NONNULL legacyMainFrameProcessPtrForSwift() const SWIFT_NAME(legacyMainFrameProcess()) { return &legacyMainFrameProcess(); }
    WebProcessProxy& legacyMainFrameProcess() const SWIFT_NAME(__legacyMainFrameProcessUnsafe()) { return m_legacyMainFrameProcess; }

    NODELETE ProcessID legacyMainFrameProcessID() const;

    // Grants a process this page's first-party cookie access and records that the process may reference this
    // page's WebPageProxyIdentifier over IPC. Call this for any process that begins hosting a frame of the page.
    void addAllowedFirstPartyForCookies(WebProcessProxy&, const WebCore::Site&, LoadedWebArchive, CompletionHandler<void()>&&);

    ProcessID gpuProcessID() const;
    NODELETE ProcessID modelProcessID() const;

    // rdar://168057355
    WebBackForwardCache* WTF_NONNULL backForwardCachePtrForSwift() const SWIFT_NAME(backForwardCache()) { return &backForwardCache(); }
    WebBackForwardCache& backForwardCache() const SWIFT_NAME(__backForwardCacheUnsafe());

    // rdar://168057355
    const WebPreferences* WTF_NONNULL preferencesPtrForSwift() const SWIFT_NAME(preferences()) { return &preferences(); }
    const WebPreferences& preferences() const SWIFT_NAME(__preferencesUnsafe()) { return m_preferences; }
    WebPreferences& preferences() SWIFT_NAME(__preferencesUnsafe()) { return m_preferences; }

    void setPreferences(WebPreferences&);

    WebPageGroup& pageGroup() LIFETIME_BOUND { return m_pageGroup; }

    NODELETE bool hasRunningProcess() const;
    void launchInitialProcessIfNecessary();

#if ENABLE(DRAG_SUPPORT)
    std::optional<WebCore::DragOperation> currentDragOperation() const { return m_currentDragOperation; }
    OptionSet<WebCore::DragOperation> dragSourceOperationMask() const { return m_dragSourceOperationMask; }
    NODELETE WebCore::DragHandlingMethod currentDragHandlingMethod() const;
    bool currentDragIsOverFileInput() const { return m_currentDragIsOverFileInput; }
    unsigned currentDragNumberOfFilesToBeAccepted() const { return m_currentDragNumberOfFilesToBeAccepted; }
    NODELETE WebCore::IntRect currentDragCaretRect() const;
    NODELETE WebCore::IntRect currentDragCaretEditableElementRect() const;
    void resetCurrentDragInformation();
#endif

    void preferencesDidChange();

#if ENABLE(CONTEXT_MENUS)
    // Called by the WebContextMenuProxy.
    void didShowContextMenu();
    void didDismissContextMenu(const FrameInfoData&);
    void contextMenuItemSelected(const WebContextMenuItemData&, const FrameInfoData&);
    void handleContextMenuKeyEvent();
#endif

#if USE(UICONTEXTMENU)
    void willBeginContextMenuInteraction();
    void didEndContextMenuInteraction();
#endif

#if ENABLE(CONTEXT_MENU_EVENT)
    void dispatchAfterCurrentContextMenuEvent(CompletionHandler<void(bool)>&&);
#endif

    // Called by the WebOpenPanelResultListenerProxy.
#if PLATFORM(IOS_FAMILY)
    void didChooseFilesForOpenPanelWithDisplayStringAndIcon(const Vector<String>&, const String& displayString, const API::Data* iconData);
#endif
    void didChooseFilesForOpenPanel(const Vector<String>& fileURLs, const Vector<String>& allowedMIMETypes);
    void didCancelForOpenPanel();

    WebPageCreationParameters creationParameters(WebProcessProxy&, DrawingAreaProxy&, WebCore::FrameIdentifier mainFrameIdentifier, std::optional<RemotePageParameters>&&, bool isProcessSwap = false);
    WebPageCreationParameters creationParametersForProvisionalPage(WebProcessProxy&, DrawingAreaProxy&, WebCore::FrameIdentifier mainFrameIdentifier);
    WebPageCreationParameters creationParametersForRemotePage(WebProcessProxy&, DrawingAreaProxy&, RemotePageParameters&&);

    void resumeDownload(const API::Data& resumeData, const String& path, CompletionHandler<void(DownloadProxy*)>&&);
    void downloadRequest(WebCore::ResourceRequest&&, CompletionHandler<void(DownloadProxy*)>&&);
    void dataTaskWithRequest(WebCore::ResourceRequest&&, const std::optional<WebCore::SecurityOriginData>& topOrigin, bool shouldRunAtForegroundPriority, CompletionHandler<void(API::DataTask&)>&&);

    void advanceToNextMisspelling(bool startBeforeSelection);
    void changeSpellingToWord(const String& word);
#if USE(APPKIT)
    void uppercaseWord();
    void lowercaseWord();
    void capitalizeWord();
    void convertToTraditionalChinese();
    void convertToSimplifiedChinese();
#endif

#if PLATFORM(COCOA)
    bool isSmartInsertDeleteEnabled() const { return m_isSmartInsertDeleteEnabled; }
    void setSmartInsertDeleteEnabled(bool);
#endif

    void setCanRunModal(bool);
    NODELETE bool canRunModal();

    void beginPrinting(WebFrameProxy*, const PrintInfo&);
    void endPrinting(CompletionHandler<void()>&& = [] { });
    std::optional<IPC::AsyncReplyID> computePagesForPrinting(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(const Vector<WebCore::IntRect>&, double, const WebCore::FloatBoxExtent&)>&&);
    void getPDFFirstPageSize(WebCore::FrameIdentifier, CompletionHandler<void(WebCore::FloatSize)>&&);
#if PLATFORM(COCOA)
    std::optional<IPC::AsyncReplyID> drawRectToImage(WebFrameProxy&, const PrintInfo&, const WebCore::IntRect&, const WebCore::IntSize&, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    std::optional<IPC::AsyncReplyID> drawPagesToPDF(WebFrameProxy&, const PrintInfo&, uint32_t first, uint32_t count, CompletionHandler<void(API::Data*)>&&);
    void drawToPDF(const std::optional<WebCore::FloatRect>&, bool allowTransparentBackground, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void setAlwaysUsePrintProcessForRemoteSnapshottingForTesting(bool alwaysUse) { m_alwaysUsePrintProcessForRemoteSnapshottingForTesting = alwaysUse; }
#if PLATFORM(IOS_FAMILY)
    PrintPageInfo computePageInfoForPrintingiOS(WebCore::FrameIdentifier, const PrintInfo&);
    std::optional<IPC::AsyncReplyID> drawToImage(WebCore::FrameIdentifier, const PrintInfo&, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    std::optional<IPC::AsyncReplyID> drawToPDFiOS(WebCore::FrameIdentifier, const PrintInfo&, size_t pageCount, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    void drawToPDFWhenPrintProcessIsReady(WebCore::FrameIdentifier, const PrintInfo&, size_t pageCount, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
#endif
#elif PLATFORM(GTK)
    void drawPagesForPrinting(WebFrameProxy&, const PrintInfo&, CompletionHandler<void(std::optional<WebCore::SharedMemoryHandle>&&, WebCore::ResourceError&&)>&&);
#endif

    NODELETE const PageLoadState& pageLoadState() const LIFETIME_BOUND;
    NODELETE PageLoadState& pageLoadState() LIFETIME_BOUND;
    // FIXME: (rdar://193738426) Remove once Swift can call pageLoadState(), which returns a reference, without unsafe.
    URL activeURLCopy() const;

#if PLATFORM(COCOA)
    void handleAlternativeTextUIResult(const String& result);
#endif

    void saveDataToFileInDownloadsFolder(String&& suggestedFilename, String&& mimeType, URL&& originatingURL, API::Data&);
    void savePDFToFileInDownloadsFolder(String&& suggestedFilename, URL&& originatingURL, std::span<const uint8_t>);

#if ENABLE(PDF_PLUGIN) && PLATFORM(MAC)
    void savePDFToTemporaryFolderAndOpenWithNativeApplication(const String& suggestedFilename, FrameInfoData&&, std::span<const uint8_t>);
    void showPDFContextMenu(const PDFContextMenu&, PDFPluginIdentifier, WebCore::FrameIdentifier, CompletionHandler<void(std::optional<int32_t>&&)>&&);

    void pdfZoomIn(PDFPluginIdentifier, WebCore::FrameIdentifier);
    void pdfZoomOut(PDFPluginIdentifier, WebCore::FrameIdentifier);
#if ENABLE(AX_PDF_SUPPORT)
    void pdfToggleAccessibilityDisplayMode(PDFPluginIdentifier, WebCore::FrameIdentifier);
#endif
    void pdfSaveToPDF(PDFPluginIdentifier, WebCore::FrameIdentifier);
    void pdfOpenWithPreview(PDFPluginIdentifier, WebCore::FrameIdentifier);
#endif

    NODELETE WebCore::IntRect visibleScrollerThumbRect() const;

    uint64_t renderTreeSize() const { return m_renderTreeSize; }

    void setMediaVolume(float);

    enum class FromApplication : bool { No, Yes };
    void setMuted(WebCore::MediaProducerMutedStateFlags, FromApplication = FromApplication::No, CompletionHandler<void()>&& = [] { }, WebCore::MediaProducerMutedStateFlags kindsSetByApplication = { });
#if ENABLE(MEDIA_STREAM)
    void beginCapturePreviewPause();
    Ref<GenericPromise> pauseCaptureForCapturePreview(WebCore::MediaProducerMutedStateFlags captureKinds);
    void endCapturePreviewPause();
#endif
    NODELETE bool isAudioMuted() const;
    void setMayStartMediaWhenInWindow(bool);
    bool mayStartMediaWhenInWindow() const { return m_mayStartMediaWhenInWindow; }
    void setMediaCaptureEnabled(bool);
    bool mediaCaptureEnabled() const { return m_mediaCaptureEnabled; }
    void stopMediaCapture(WebCore::MediaProducerMediaCaptureKind);
    void stopMediaCapture(WebCore::MediaProducerMediaCaptureKind, CompletionHandler<void()>&&);

    void pauseAllMediaPlayback(CompletionHandler<void()>&&);
    void suspendAllMediaPlayback(CompletionHandler<void()>&&);
    void resumeAllMediaPlayback(CompletionHandler<void()>&&);
    void requestMediaPlaybackState(CompletionHandler<void(MediaPlaybackState)>&&);

    void setSuppressVisibilityUpdates(bool flag);
    bool suppressVisibilityUpdates() { return m_suppressVisibilityUpdates; }

#if ENABLE(TWO_PHASE_CLICKS)
    void potentialTapAtPosition(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&, bool shouldRequestMagnificationInformation, TapIdentifier requestID, WebEventInputSource);
    void commitPotentialTap(std::optional<WebCore::FrameIdentifier>, OptionSet<WebEventModifier>, TransactionID layerTreeTransactionIdAtLastTouchStart, WebCore::PointerID, CompletesDoubleClick);
    void cancelPotentialTap();
    void commitPotentialTapFailed();
    void didNotHandleTapAsClick(const WebCore::IntPoint&);
    void didHandleTapAsHover();
#if HAVE(APPKIT_GESTURES_SUPPORT)
    void setHoverActivatedByClickBounds(std::optional<WebCore::IntRect>&&);
    std::optional<WebCore::IntRect> hoverActivatedByClickBounds() const { return m_hoverActivatedByClickBounds; }
#endif
    void didCompleteSyntheticClick();
    void disableDoubleTapGesturesDuringTapIfNecessary(TapIdentifier);
    void handleSmartMagnificationInformationForPotentialTap(TapIdentifier, const WebCore::FloatRect& renderRect, bool fitEntireRect, double viewportMinimumScale, double viewportMaximumScale, bool nodeIsRootLevel, bool nodeIsPluginElement);
    void isPotentialTapInProgress(CompletionHandler<void(bool)>&&);
    void didGetTapHighlightGeometries(TapIdentifier requestID, const WebCore::Color&, const Vector<WebCore::FloatQuad>& geometries, WebCore::CornerRadii&&, bool nodeHasBuiltInClickHandling);
    void handleDoubleTapForDoubleClickAtPoint(const WebCore::IntPoint&, OptionSet<WebEventModifier>, TransactionID layerTreeTransactionIdAtLastInteractionStart, WebEventInputSource, WebMouseEventSyntheticClickType);
    void handleDoubleTapForDoubleClickAtPointInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, OptionSet<WebEventModifier>, TransactionID layerTreeTransactionIdAtLastInteractionStart, WebEventInputSource, WebMouseEventSyntheticClickType);
#endif

#if PLATFORM(IOS_FAMILY)
    void willStartUserTriggeredZooming();
    void didEndUserTriggeredZooming();
    bool mainFramePluginHandlesPageScaleGesture() const { return m_mainFramePluginHandlesPageScaleGesture; }

    void tapHighlightAtPosition(const WebCore::FloatPoint&, TapIdentifier requestID);
    void tapHighlightAtPositionInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&, TapIdentifier requestID);
    void attemptSyntheticClick(const WebCore::FloatPoint&, OptionSet<WebEventModifier>, TransactionID layerTreeTransactionIdAtLastTouchStart);
    void attemptSyntheticClickInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::IntPoint&, OptionSet<WebEventModifier>, TransactionID layerTreeTransactionIdAtLastTouchStart);
    void didRecognizeLongPress();

    void inspectorNodeSearchMovedToPosition(const WebCore::FloatPoint&);
    void inspectorNodeSearchMovedToPositionInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&);
    void inspectorNodeSearchEndedAtPosition(const WebCore::FloatPoint&);
    void inspectorNodeSearchEndedAtPositionInFrame(std::optional<WebCore::FrameIdentifier>, const WebCore::FloatPoint&);

    void blurFocusedElement(std::optional<WebCore::FrameIdentifier>);
    void setIsShowingInputViewForFocusedElement(std::optional<WebCore::FrameIdentifier>, bool);

    void requestFocusedElementInformation(CompletionHandler<void(const std::optional<FocusedElementInformation>&)>&&);
#endif

    void postMessageToInjectedBundle(const String& messageName, API::Object* messageBody);

    void setColorPickerColor(const WebCore::Color&);
    void endColorPicker();

    bool isLayerTreeFrozenDueToSwipeAnimation() const { return m_isLayerTreeFrozenDueToSwipeAnimation; }

    NODELETE WebCore::IntSize minimumSizeForAutoLayout() const;
    void setMinimumSizeForAutoLayout(const WebCore::IntSize&);

    NODELETE WebCore::IntSize sizeToContentAutoSizeMaximumSize() const;
    void setSizeToContentAutoSizeMaximumSize(const WebCore::IntSize&);

    bool autoSizingShouldExpandToViewHeight() const { return m_autoSizingShouldExpandToViewHeight; }
    void setAutoSizingShouldExpandToViewHeight(bool);

    void setViewportSizeForCSSViewportUnits(const WebCore::FloatSize&);
    NODELETE WebCore::FloatSize viewportSizeForCSSViewportUnits() const;

    void setViewportSegments(const WebCore::ViewportSegments&);

    void didReceiveAuthenticationChallengeProxy(Ref<AuthenticationChallengeProxy>&&, NegotiatedLegacyTLS);
    bool canShowLocalNetworkAccessPrompt(const WebCore::ClientOrigin&) const;
    void requestLocalNetworkAccessPermission(const WebCore::ClientOrigin&, WebCore::IPAddressSpace, CompletionHandler<void(bool)>&&);
    void queryLocalNetworkAccessPermission(const WebCore::SecurityOriginData& topOrigin, WebCore::IPAddressSpace, CompletionHandler<void(std::optional<WebCore::PermissionState>)>&&);
    void negotiatedLegacyTLS();
    void didNegotiateModernTLS(const URL&);

    void didBlockLoadToKnownTracker(const URL&);
    void didApplyLinkDecorationFiltering(IPC::Untrusted<URL>&&, IPC::Untrusted<URL>&&);

    SpellDocumentTag spellDocumentTag();
        
    void setScrollPinningBehavior(WebCore::ScrollPinningBehavior);
    NODELETE WebCore::ScrollPinningBehavior scrollPinningBehavior() const;

    void setOverlayScrollbarStyle(std::optional<WebCore::ScrollbarOverlayStyle>);
    std::optional<WebCore::ScrollbarOverlayStyle> overlayScrollbarStyle() const { return m_scrollbarOverlayStyle; }

    // When the state of the window changes such that the WebPage needs immediate update, the UIProcess sends a new
    // ActivityStateChangeID to the WebProcess through the SetActivityState message. The UIProcess will wait till it
    // receives a CommitLayerTree which has an ActivityStateChangeID equal to or greater than the one it sent.
    ActivityStateChangeID takeNextActivityStateChangeID() { return ++m_currentActivityStateChangeID; }

    bool shouldRecordNavigationSnapshots() const { return m_shouldRecordNavigationSnapshots; }
    void setShouldRecordNavigationSnapshots(bool shouldRecordSnapshots) { m_shouldRecordNavigationSnapshots = shouldRecordSnapshots; }
    void recordAutomaticNavigationSnapshot();
    void suppressNextAutomaticNavigationSnapshot() { m_shouldSuppressNextAutomaticNavigationSnapshot = true; }
    void recordNavigationSnapshot(WebBackForwardListItem&);

#if PLATFORM(COCOA) || PLATFORM(GTK) || PLATFORM(WPE)
    // TODO Replace RefPtr with Expected for error reporting https://webkit.org/b/300271
    RefPtr<ViewSnapshot> takeViewSnapshot(std::optional<WebCore::IntRect>&&);
    RefPtr<ViewSnapshot> takeViewSnapshot(std::optional<WebCore::IntRect>&&, ForceSoftwareCapturingViewportSnapshot);
#endif

    void serializeAndWrapCryptoKey(IPC::Connection&, WebCore::CryptoKeyData&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);
    void unwrapCryptoKey(WebCore::WrappedCryptoKey&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);

    // These paint the document of the main frame, or of the frame given as the root, with its subframes. The rect is in the contents coordinates of that frame's view.
    void takeSnapshotLegacy(const WebCore::IntRect&, const WebCore::IntSize& bitmapSize, SnapshotOptions, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void takeSnapshotLegacy(std::optional<WebCore::FrameIdentifier> rootFrameID, const WebCore::IntRect&, const WebCore::IntSize& bitmapSize, SnapshotOptions, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
#if PLATFORM(COCOA)
    void takeSnapshot(const WebCore::IntRect&, const WebCore::IntSize& bitmapSize, SnapshotOptions, CompletionHandler<void(CGImageRef)>&&);
    void takeSnapshot(std::optional<WebCore::FrameIdentifier> rootFrameID, const WebCore::IntRect&, const WebCore::IntSize& bitmapSize, SnapshotOptions, CompletionHandler<void(CGImageRef)>&&);
    bool shouldUseRemoteSnapshotting(const WebFrameProxy* rootFrame);
#endif

    void navigationGestureDidBegin();
    void navigationGestureWillEnd(bool willNavigate, WebBackForwardListItem&);
    void navigationGestureDidEnd(bool willNavigate, WebBackForwardListItem&);
    void navigationGestureDidEnd();
    void navigationGestureSnapshotWasRemoved();
    void willRecordNavigationSnapshot(WebBackForwardListItem&);

    bool isShowingNavigationGestureSnapshot() const { return m_isShowingNavigationGestureSnapshot; }

    void willBeginViewGesture();
    void didEndViewGesture();

    NODELETE bool isPlayingAudio() const;
    NODELETE WebCore::MediaProducerMediaStateFlags mainFrameMediaState() const;
    NODELETE bool hasMediaStreaming() const;
    NODELETE bool hasProtectedMedia() const;

    void isPlayingMediaDidChange(WebCore::MediaProducerMediaStateFlags);
    void updateReportedMediaCaptureState();
    void setIsPromptingForGetDisplayMedia(WebCore::MediaProducerMediaStateFlags);

    enum class CanDelayNotification : bool { No, Yes };
    void updatePlayingMediaDidChange(CanDelayNotification = CanDelayNotification::No);
    void remotePageWasRemovedTimerFired();
    void updateMainFrameProcessMediaActivities();
    NODELETE bool isCapturingAudio() const;
    NODELETE bool isCapturingVideo() const;
    NODELETE bool hasActiveAudioStream() const;
    NODELETE bool hasActiveVideoStream() const;
    NODELETE WebCore::MediaProducerMediaStateFlags reportedMediaState() const;
    NODELETE WebCore::MediaProducerMutedStateFlags mutedStateFlags() const;

    void handleAutoplayEvent(WebCore::AutoplayEvent, OptionSet<WebCore::AutoplayEventFlags>);

    void videoControlsManagerDidChange();
    void videosInElementFullscreenChanged();
    bool hasActiveVideoForControlsManager() const;
    void requestControlledElementID() const;
    void handleControlledElementIDResponse(const String&) const;
    bool isPlayingVideoInPictureInPicture() const;

#if PLATFORM(COCOA)
    void requestActiveNowPlayingSessionInfo(CompletionHandler<void(bool, WebCore::NowPlayingInfo&&)>&&);
#endif

#if PLATFORM(MAC)
    API::HitTestResult* lastMouseMoveHitTestResult() const LIFETIME_BOUND { return m_lastMouseMoveHitTestResult.get(); }
    std::optional<WebCore::FrameIdentifier> immediateActionHitTestFrameID() const { return m_immediateActionHitTestFrameID; }
    void performImmediateActionHitTestAtLocation(WebCore::FrameIdentifier, WebCore::FloatPoint, CompletionHandler<void(const WebHitTestResultData&, bool contentPreventsDefault, API::Object*)>&&);
    std::optional<std::pair<IPC::AsyncReplyID, Ref<IPC::Connection>>> takeOutstandingImmediateActionHitTestReply();

    void immediateActionDidUpdate();
    void immediateActionDidCancel();
    void immediateActionDidComplete();

    NSObject *immediateActionAnimationControllerForHitTestResult(RefPtr<API::HitTestResult>, uint64_t, RefPtr<API::Object>);

    void handleAcceptedCandidate(WebCore::TextCheckingResult);

    void setHeaderBannerHeight(int);
    void setFooterBannerHeight(int);

    void didBeginMagnificationGesture();
    void didEndMagnificationGesture();
#endif

    bool scrollingUpdatesDisabledForTesting();

    void installActivityStateChangeCompletionHandler(CompletionHandler<void()>&&);

#if USE(UNIFIED_TEXT_CHECKING)
    void checkTextOfParagraph(const String& text, OptionSet<WebCore::TextCheckingType> checkingTypes, int32_t insertionPoint, CompletionHandler<void(Vector<WebCore::TextCheckingResult>&&)>&&);
#endif
    void getGuessesForWord(const String& word, const String& context, int32_t insertionPoint, CompletionHandler<void(Vector<String>&&)>&&);

    void setShouldDispatchFakeMouseMoveEvents(bool);

    // Diagnostic messages logging.
    void logDiagnosticMessage(const String& message, const String& description, WebCore::ShouldSample);
    void logDiagnosticMessageWithResult(const String& message, const String& description, uint32_t result, WebCore::ShouldSample);
    void logDiagnosticMessageWithValue(const String& message, const String& description, double value, unsigned significantFigures, WebCore::ShouldSample);
    void logDiagnosticMessageWithEnhancedPrivacy(const String& message, const String& description, WebCore::ShouldSample);
    void logDiagnosticMessageWithValueDictionary(const String& message, const String& description, const WebCore::DiagnosticLoggingDictionary&, WebCore::ShouldSample);
    void logDiagnosticMessageWithDomain(const String& message, WebCore::DiagnosticLoggingDomain);

    void logDiagnosticMessageFromWebProcess(IPC::Connection&, const String& message, const String& description, WebCore::ShouldSample);
    void logDiagnosticMessageWithResultFromWebProcess(IPC::Connection&, const String& message, const String& description, uint32_t result, WebCore::ShouldSample);
    void logDiagnosticMessageWithValueFromWebProcess(IPC::Connection&, const String& message, const String& description, double value, unsigned significantFigures, WebCore::ShouldSample);
    void logDiagnosticMessageWithEnhancedPrivacyFromWebProcess(IPC::Connection&, const String& message, const String& description, WebCore::ShouldSample);
    void logDiagnosticMessageWithValueDictionaryFromWebProcess(IPC::Connection&, const String& message, const String& description, const WebCore::DiagnosticLoggingDictionary&, WebCore::ShouldSample);
    void logDiagnosticMessageWithDomainFromWebProcess(IPC::Connection&, const String& message, WebCore::DiagnosticLoggingDomain);
    void setSiteIsolationPageLoadTelemetryDelayForTesting(Seconds);
    bool isSiteIsolationPageLoadTelemetryScheduledForTesting() const;

    // Performance logging.
    void logScrollingEvent(uint32_t eventType, MonotonicTime, uint64_t);

    void reportPossibleLogin(const WebCore::Site&, LoginDetectionMethod);

    // Form validation messages.
    void showValidationMessage(const WebCore::IntRect& anchorClientRect, String&& message);
    void hideValidationMessage();
#if PLATFORM(COCOA) || PLATFORM(GTK)
    void showValidationMessageWithMainFrameRect(const WebCore::IntRect& mainFrameAnchorRect);
    WebCore::ValidationBubble* validationBubble() const LIFETIME_BOUND { return m_validationBubble.get(); } // For testing.
#endif

#if PLATFORM(IOS_FAMILY)
    void setIsKeyboardAnimatingIn(bool isKeyboardAnimatingIn) { m_isKeyboardAnimatingIn = isKeyboardAnimatingIn; }
    bool isKeyboardAnimatingIn() const { return m_isKeyboardAnimatingIn; }

    void setWaitingForPostLayoutEditorStateUpdateAfterFocusingElement(bool waitingForPostLayoutEditorStateUpdateAfterFocusingElement) { m_waitingForPostLayoutEditorStateUpdateAfterFocusingElement = waitingForPostLayoutEditorStateUpdateAfterFocusingElement; }
    bool waitingForPostLayoutEditorStateUpdateAfterFocusingElement() const { return m_waitingForPostLayoutEditorStateUpdateAfterFocusingElement; }

    const Function<bool()>& deviceOrientationUserPermissionHandlerForTesting() const LIFETIME_BOUND { return m_deviceOrientationUserPermissionHandlerForTesting; };
    void setDeviceOrientationUserPermissionHandlerForTesting(Function<bool()>&& handler) { m_deviceOrientationUserPermissionHandlerForTesting = WTF::move(handler); }

    void statusBarWasTapped();
#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET) && !PLATFORM(IOS_FAMILY)
    void addPlaybackTargetPickerClient(WebCore::PlaybackTargetClientContextIdentifier);
    void removePlaybackTargetPickerClient(WebCore::PlaybackTargetClientContextIdentifier);
    void showPlaybackTargetPicker(WebCore::PlaybackTargetClientContextIdentifier, const WebCore::FloatRect& rectInMainFrameView, bool hasVideo);
    void playbackTargetPickerClientStateDidChange(WebCore::PlaybackTargetClientContextIdentifier, WebCore::MediaProducerMediaStateFlags);
    void setMockMediaPlaybackTargetPickerEnabled(bool);
    void setMockMediaPlaybackTargetPickerState(const String&, WebCore::MediaPlaybackTargetMockState);
    void mockMediaPlaybackTargetPickerDismissPopup();
    void mockMediaPlaybackTargetPickerRect(CompletionHandler<void(WebCore::FloatRect)>&&);
#endif

    void didChangeBackgroundColor();
    void didLayoutForCustomContentProvider();

    void callAfterNextPresentationUpdate(CompletionHandler<void()>&&);
#if PLATFORM(IOS_FAMILY)
    void callAfterRemoteFrameProcessesPresentForAnimatedResize(Function<bool()>&& shouldContinue, CompletionHandler<void()>&&);
#endif
    Awaitable<void> nextPresentationUpdate();

    void didReachLayoutMilestone(OptionSet<WebCore::LayoutMilestone>, WallTime timestamp);

    void didRestoreScrollPosition();

    void getLoadDecisionForIcons(IPC::Connection&, const Vector<std::pair<WebKit::CallbackID, WebCore::LinkIcon>>&);

    void focusFromServiceWorker(CompletionHandler<void()>&&);
    void setFocus(bool focused, std::optional<WebCore::UserGestureTokenIdentifier> = std::nullopt);
    void setWindowFrameIPC(IPC::Connection&, const WebCore::FloatRect&);
    void setWindowFrame(const WebCore::FloatRect&);
    void getWindowFrame(CompletionHandler<void(const WebCore::FloatRect&)>&&);
    void getWindowFrameWithCallback(Function<void(WebCore::FloatRect)>&&);
    static WebCore::FloatRect windowFrameRespectingHostingWindow(const PageClient&, std::optional<WebCore::FloatRect> frameFromUIClient);

    WebCore::UserInterfaceLayoutDirection userInterfaceLayoutDirection();
    void setUserInterfaceLayoutDirection(WebCore::UserInterfaceLayoutDirection);

    bool hasFocusedElementWithUserInteraction() const { return m_hasFocusedElementWithUserInteraction; }

#if HAVE(TOUCH_BAR)
    bool isTouchBarUpdateSuppressedForHiddenContentEditable() const { return m_isTouchBarUpdateSuppressedForHiddenContentEditable; }
    bool isNeverRichlyEditableForTouchBar() const { return m_isNeverRichlyEditableForTouchBar; }
#endif

#if ENABLE(GAMEPAD)
    static constexpr Seconds gamepadsRecentlyAccessedThreshold { 1500_ms };

    void gamepadActivity(const Vector<std::optional<GamepadData>>&, WebCore::EventMakesGamepadsVisible);
    void gamepadsRecentlyAccessed();
#if PLATFORM(VISION)
    bool gamepadsConnected() const { return m_gamepadsConnected; }
    void setGamepadsConnected(bool);
    void allowGamepadAccess();
#endif
#endif

    void isLoadingChanged();

    void clearUserMediaState();

    void setShouldSkipWaitingForPaintAfterNextViewDidMoveToWindow(bool shouldSkip) { m_shouldSkipWaitingForPaintAfterNextViewDidMoveToWindow = shouldSkip; }

    void setURLSchemeHandlerForScheme(Ref<WebURLSchemeHandler>&&, const String& scheme);
    WebURLSchemeHandler* urlSchemeHandlerForScheme(StringView scheme);

#if PLATFORM(COCOA)
    void createSandboxExtensionsIfNeeded(const Vector<String>& files, SandboxExtensionHandle& fileReadHandle, Vector<SandboxExtensionHandle>& fileUploadHandles);
    static void createSandboxExtensionsForUpload(const WebProcessProxy&, const Vector<String>& files, Vector<SandboxExtensionHandle>& fileUploadHandles);
#endif
    void editorStateChanged(IPC::Connection&, EditorState&&);
    enum class ShouldMergeVisualEditorState : uint8_t { No, Yes, Default };
    bool updateEditorState(IPC::Connection&, EditorState&& newEditorState, ShouldMergeVisualEditorState = ShouldMergeVisualEditorState::Default);
    void scheduleFullEditorStateUpdate();
    void dispatchDidUpdateEditorState();
#if ENABLE(WRITING_TOOLS)
    void updateWritingToolsAvailability();
    void sendWritingToolsAvailabilityToProcess(WebProcessProxy&, WebCore::PageIdentifier);
#endif // ENABLE(WRITING_TOOLS)

    void requestStorageAccessConfirm(const WebCore::RegistrableDomain& subFrameDomain, const WebCore::RegistrableDomain& topFrameDomain, WebCore::FrameIdentifier, std::optional<WebCore::OrganizationStorageAccessPromptQuirk>&&, CompletionHandler<void(bool)>&&);
    void didCommitCrossSiteLoadWithDataTransferFromPrevalentResource();
    void getLoadedSubresourceDomains(CompletionHandler<void(Vector<WebCore::RegistrableDomain>&&)>&&);
    void clearLoadedSubresourceDomains();

#if ENABLE(DEVICE_ORIENTATION)
    void shouldAllowDeviceOrientationAndMotionAccess(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, bool mayPrompt, CompletionHandler<void(WebCore::DeviceOrientationOrMotionPermissionState)>&&);
#endif

#if ENABLE(IMAGE_ANALYSIS)
    void requestTextRecognition(IPC::Untrusted<URL>&& imageURL, WebCore::ShareableBitmapHandle&& imageData, const String& sourceLanguageIdentifier, const String& targetLanguageIdentifier, CompletionHandler<void(WebCore::TextRecognitionResult&&)>&&);
    void updateWithTextRecognitionResult(WebCore::TextRecognitionResult&&, const WebCore::ElementContext&, const WebCore::FloatPoint& location, CompletionHandler<void(TextRecognitionUpdateResult)>&&);
    void computeHasVisualSearchResults(const URL& imageURL, WebCore::ShareableBitmap& imageBitmap, CompletionHandler<void(bool)>&&);
    void startVisualTranslation(const String& sourceLanguageIdentifier, const String& targetLanguageIdentifier);
#endif

    // Non-empty while the client has told us it is presenting this page as a machine translation.
    const String& displayedTranslationLocaleIdentifier() const LIFETIME_BOUND;
    void setDisplayedTranslationLocaleIdentifier(const String&);

    void translateAccessibilityAnnouncementStrings(Vector<String>&&, String&&, CompletionHandler<void(Vector<String>&&)>&&);

#if ENABLE(MEDIA_CONTROLS_CONTEXT_MENUS) && USE(UICONTEXTMENU)
    void showMediaControlsContextMenu(WebCore::FloatRect&&, Vector<WebCore::MediaControlsContextMenuItem>&&, const FrameInfoData&,  WebCore::HTMLMediaElementIdentifier, CompletionHandler<void(WebCore::MediaControlsContextMenuItemID)>&&);
#endif

    static RefPtr<WebPageProxy> nonEphemeralWebPageProxy();

#if ENABLE(ATTACHMENT_ELEMENT)
    RefPtr<API::Attachment> attachmentForIdentifier(const String& identifier) const;
    void insertAttachment(Ref<API::Attachment>&&, CompletionHandler<void()>&&);
    void updateAttachmentAttributes(const API::Attachment&, CompletionHandler<void()>&&);
    void serializedAttachmentDataForIdentifiers(const Vector<String>&, CompletionHandler<void(Vector<WebCore::SerializedAttachmentData>&&)>&&);
    void registerAttachmentIdentifier(IPC::Connection&, const String&);
    void didInvalidateDataForAttachment(API::Attachment&);
    enum class ShouldUpdateAttachmentAttributes : bool { No, Yes };
    NODELETE ShouldUpdateAttachmentAttributes willUpdateAttachmentAttributes(const API::Attachment&);
#endif

#if ENABLE(APPLICATION_MANIFEST)
    void getApplicationManifest(CompletionHandler<void(const std::optional<WebCore::ApplicationManifest>&)>&&);
#endif

    void getTextFragmentMatch(CompletionHandler<void(const String&)>&&);

    NODELETE const WebPreferencesStore& preferencesStore() const LIFETIME_BOUND;

    NODELETE bool isPageOpenedByDOMShowingInitialEmptyDocument() const;

    WebCore::IntRect syncRootViewToScreen(const WebCore::IntRect& viewRect);

    void didSelectOption(const String&, std::optional<WebCore::FrameIdentifier>);
    void didCloseSuggestions(std::optional<WebCore::FrameIdentifier>);

    void didChooseDate(StringView);
    void didEndDateTimePicker();

    void updateCurrentModifierState();

    ProvisionalPageProxy* provisionalPageProxy() const LIFETIME_BOUND { return m_provisionalPage.get(); }
    void commitProvisionalPage(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedReportedOrigin, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, String&& mimeType, bool frameHasCustomContentProvider, WebCore::FrameLoadType, bool hasCertificateInfo, bool usedLegacyTLS, bool privateRelayed, String&& proxyName, WebCore::ResourceResponseSource, bool containsPluginDocument, WebCore::HasInsecureContent, WebCore::MouseEventPolicy, WebCore::DocumentSecurityPolicy&&, HashSet<WebCore::SecurityOriginData>&& cspOriginsThatUpgradeInsecureNavigations, const UserData&, WebCore::RestoredFromBackForwardCache, RefPtr<FrameState>&& redirectReplaceFrameState);
    void destroyProvisionalPage();
    void cancelPendingBackForwardIframeRestore(WebCore::NavigationIdentifier, WebCore::ProcessIdentifier mainFrameProcessIdentifier);

    // Logic shared between the WebPageProxy and the ProvisionalPageProxy.
    void didStartProvisionalLoadForFrameShared(Ref<WebProcessProxy>&&, WebCore::FrameIdentifier, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, URL&&, ProvisionalURLIsRejected, URL&& unreachableURL, const UserData&, WallTime);
    void didFailProvisionalLoadForFrameShared(Ref<WebProcessProxy>&&, WebFrameProxy&, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, String&& provisionalURL, WebCore::ResourceError&&, WebCore::WillContinueLoading, const UserData&, WebCore::WillInternallyHandleFailure, ProvisionalLoadIsReplaced);
    void didReceiveServerRedirectForProvisionalLoadForFrameShared(Ref<WebProcessProxy>&&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, WebCore::ResourceRequest&&, const UserData&);
    void didPerformServerRedirectShared(Ref<WebProcessProxy>&&, String&& sourceURLString, String&& destinationURLString, WebCore::FrameIdentifier);
    void didPerformClientRedirectShared(Ref<WebProcessProxy>&&, String&& sourceURLString, String&& destinationURLString, WebCore::FrameIdentifier);
    void didNavigateWithNavigationDataShared(Ref<WebProcessProxy>&&, const WebNavigationDataStore&, WebCore::FrameIdentifier);
    void didChangeProvisionalURLForFrameShared(Ref<WebProcessProxy>&&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, URL&&);
    void decidePolicyForNavigationActionAsync(IPC::Connection&, NavigationActionData&&, CompletionHandler<void(PolicyDecision&&)>&&);
    void decidePolicyForNavigationActionSync(IPC::Connection&, NavigationActionData&&, CompletionHandler<void(PolicyDecision&&)>&&);
    void decidePolicyForResponseShared(Ref<WebProcessProxy>&&, WebCore::PageIdentifier, FrameInfoData&&, std::optional<WebCore::NavigationIdentifier>, const WebCore::ResourceResponse&, const WebCore::ResourceRequest&, bool canShowMIMEType, String&& downloadAttribute, CompletionHandler<void(PolicyDecision&&)>&&);
    void startURLSchemeTaskShared(IPC::Connection&, Ref<WebProcessProxy>&&, WebCore::PageIdentifier, URLSchemeTaskParameters&&);
    void loadSynchronousURLSchemeTaskShared(IPC::Connection&, Ref<WebProcessProxy>&&, WebCore::PageIdentifier, URLSchemeTaskParameters&&, CompletionHandler<void(const WebCore::ResourceResponse&, const WebCore::ResourceError&, Vector<uint8_t>&&)>&&);
    void loadDataWithNavigationShared(Ref<WebProcessProxy>&&, WebCore::PageIdentifier, API::Navigation&, Ref<WebCore::SharedBuffer>&&, const String& MIMEType, const String& encoding, const String& baseURL, API::Object* userData, WebCore::ShouldTreatAsContinuingLoad, std::optional<NavigatingToAppBoundDomain>, RefPtr<API::WebsitePolicies>&&, WebCore::ShouldOpenExternalURLsPolicy, WebCore::SessionHistoryVisibility);
    void loadAlternateHTMLWithNavigationShared(Ref<WebProcessProxy>&&, WebCore::PageIdentifier, API::Navigation&, BrowsingContextGroup&);
    void loadRequestWithNavigationShared(Ref<WebProcessProxy>&&, WebCore::PageIdentifier, API::Navigation&, WebCore::ResourceRequest&&, WebCore::ShouldOpenExternalURLsPolicy, WebCore::NavigationUpgradeToHTTPSBehavior, API::Object* userData, WebCore::ShouldTreatAsContinuingLoad, std::optional<NavigatingToAppBoundDomain>, RefPtr<API::WebsitePolicies>&&, std::optional<NetworkResourceLoadIdentifier> existingNetworkResourceLoadIdentifierToResume, MonotonicTime originalNavigationStartTime);
    void backForwardAddItemShared(IPC::Connection&, Ref<FrameState>&&, BrowsingContextGroup&);
    void backForwardGoToItemShared(IPC::Connection&, WebCore::BackForwardItemIdentifier);
    void didDestroyNavigationShared(Ref<WebProcessProxy>&&, WebCore::NavigationIdentifier);
#if USE(QUICK_LOOK)
    void requestPasswordForQuickLookDocumentInMainFrameShared(const String& fileName, CompletionHandler<void(const String&)>&&);
#endif
#if ENABLE(CONTENT_FILTERING)
    void contentFilterDidBlockLoadForFrameShared(IPC::Connection&, const WebCore::ContentFilterUnblockHandler&, WebCore::FrameIdentifier);
#endif

#if ENABLE(SPEECH_SYNTHESIS)
    void speechSynthesisVoiceList(CompletionHandler<void(Vector<WebSpeechSynthesisVoice>&&)>&&);
    void speechSynthesisSpeak(IPC::Connection&, const String&, const String&, float volume, float rate, float pitch, MonotonicTime startTime, const String& voiceURI, const String& voiceName, const String& voiceLang, bool localService, bool defaultVoice, CompletionHandler<void()>&&);
    void speechSynthesisSetFinishedCallback(CompletionHandler<void()>&&);
    void speechSynthesisCancel();
    void speechSynthesisPause(CompletionHandler<void()>&&);
    void speechSynthesisResume(CompletionHandler<void()>&&);
    void speechSynthesisResetState();
#endif

    void configureLoggingChannel(const String&, WTFLogChannelState, WTFLogLevel);

    void addDidMoveToWindowObserver(WebViewDidMoveToWindowObserver&);
    void removeDidMoveToWindowObserver(WebViewDidMoveToWindowObserver&);
    void webViewDidMoveToWindow();

#if HAVE(APP_SSO)
    void setShouldSuppressSOAuthorizationInNextNavigationPolicyDecision() { m_shouldSuppressSOAuthorizationInNextNavigationPolicyDecision = true; }
    void decidePolicyForSOAuthorizationLoad(const String&, CompletionHandler<void(SOAuthorizationLoadPolicy)>&&);
#endif

    Logger& logger();
    NODELETE uint64_t logIdentifier() const;

    // IPC::MessageReceiver
    // Implemented in generated WebPageProxyMessageReceiver.cpp
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&) final;

    void requestStorageSpace(WebCore::FrameIdentifier, const String& originIdentifier, const String& databaseName, const String& displayName, uint64_t currentQuota, uint64_t currentOriginUsage, uint64_t currentDatabaseUsage, uint64_t expectedUsage, WTF::CompletionHandler<void(uint64_t)>&&);

    URL currentResourceDirectoryURL() const;

#if ENABLE(MEDIA_STREAM)
    void setMockCaptureDevicesEnabledOverride(std::optional<bool>);
    void willStartCapture(UserMediaPermissionRequestProxy&, CompletionHandler<void()>&&);
    NODELETE void startMonitoringCaptureDeviceRotation(const String&, RotationMonitoringReason);
    NODELETE void stopMonitoringCaptureDeviceRotation(const String&, RotationMonitoringReason);
    void stopMonitoringCaptureDeviceRotationForCapturePreview();
    NODELETE void rotationAngleForCaptureDeviceChanged(const String&, WebCore::VideoFrameRotation);
    void microphoneMuteStatusChanged(bool isMuting);
#if PLATFORM(COCOA)
    void showMediaCapturePermissionPrompt(MediaPermissionPromptCustomization&&, CompletionHandler<void(MediaPermissionPromptResult&&)>&&);
    void showScreenCapturePermissionPrompt(CompletionHandler<void(std::optional<UserMediaDisplayCapturePromptType>)>&&);
    using MediaPermissionPromptHandlerForTesting = Function<void(Ref<MediaPermissionPromptForTesting>&&)>;
    const MediaPermissionPromptHandlerForTesting& mediaPermissionPromptHandlerForTesting() const LIFETIME_BOUND { return m_mediaPermissionPromptHandlerForTesting; }
    bool mediaPermissionPromptRunsPreviewForTesting() const { return m_mediaPermissionPromptRunsPreviewForTesting; }
    void setMediaPermissionPromptHandlerForTesting(MediaPermissionPromptHandlerForTesting&& handler, bool runsPreview)
    {
        m_mediaPermissionPromptHandlerForTesting = WTF::move(handler);
        m_mediaPermissionPromptRunsPreviewForTesting = runsPreview;
    }
#endif
#endif

    void maybeInitializeSandboxExtensionHandle(WebProcessProxy&, const URL&, const URL& resourceDirectoryURL, bool checkAssumedReadAccessToResourceURL, CompletionHandler<void(std::optional<SandboxExtensionHandle>&&)>&&);

#if ENABLE(WEB_AUTHN)
    // Web Authentication API
    void setMockWebAuthenticationConfiguration(WebCore::MockWebAuthenticationConfiguration&&);
    WebAuthenticatorCoordinatorProxy* webAuthenticatorCoordinatorProxy() const LIFETIME_BOUND { return m_webAuthnCredentialsMessenger.get(); }

#if ENABLE(PHONE_NUMBER_POSSESSION)
    // Phone Number Possession API
    WebPhoneNumberPossessionCoordinatorProxy* phoneNumberPossessionCoordinatorProxy() const LIFETIME_BOUND { return m_phoneNumberPossessionCoordinatorProxy.get(); }
#endif

    // Digital Credentials API
    void dismissDigitalCredentialsChooser(IPC::Connection&, CompletionHandler<void(bool)>&&);
    void fetchRawDigitalCredentialRequests(CompletionHandler<void(WebCore::DigitalCredentialsRawRequests)>&&);
    void showDigitalCredentialsChooser(IPC::Connection&, std::optional<WebCore::FrameIdentifier>&&, const WebCore::DigitalCredentialsRequestData&, CompletionHandler<void(std::expected<WebCore::DigitalCredentialsResponseData, WebCore::ExceptionData>&&)>&&);
    void hasVirtualWalletForDigitalCredentials(std::optional<WebCore::FrameIdentifier>&&, CompletionHandler<void(bool)>&&);
#if ENABLE(WEBDRIVER_BIDI)
    String digitalCredentialsAutomationContextID(WebAutomationSession&, const std::optional<WebCore::FrameIdentifier>&);
    // Test-only wallet actuation for run-webkit-tests (no automation session); webkit.org/b/306292.
    void setVirtualWalletBehaviorForTesting(const String& action, const String& protocol, const String& responseJSON);
    void settlePendingTestingDigitalCredentialHandler(ASCIILiteral rejectionMessage);
    void abortPendingDigitalCredentialWaitHandlers(ASCIILiteral rejectionMessage);
#endif
#endif

    using TextManipulationItemCallback = Function<void(const Vector<WebCore::TextManipulationItem>&)>;
    void startTextManipulations(const Vector<WebCore::TextManipulationControllerExclusionRule>&, bool includeSubframes, TextManipulationItemCallback&&, WTF::CompletionHandler<void()>&&);
    void didFindTextManipulationItems(const Vector<WebCore::TextManipulationItem>&);
    void completeTextManipulation(const Vector<WebCore::TextManipulationItem>&, CompletionHandler<void(Vector<WebCore::TextManipulationControllerManipulationFailure>&&)>&&);

    const String& overriddenMediaType() const LIFETIME_BOUND { return m_overriddenMediaType; }
    void setOverriddenMediaType(const String&);

    void setCORSDisablingPatterns(Vector<String>&&);
    const Vector<String>& corsDisablingPatterns() const LIFETIME_BOUND { return m_corsDisablingPatterns; }

    void getProcessDisplayName(CompletionHandler<void(String&&)>&&);

    void setOrientationForMediaCapture(WebCore::IntDegrees);
    WebCore::IntDegrees orientationForMediaCapture() const { return m_orientationForMediaCapture; }
    void setMediaCaptureRotationForTesting(WebCore::IntDegrees, const String&);

#if ENABLE(MEDIA_STREAM) && USE(GSTREAMER)
    void setMockCaptureDevicesInterrupted(bool isCameraInterrupted, bool isMicrophoneInterrupted);
    void triggerMockCaptureConfigurationChange(bool forCamera, bool forMicrophone, bool forDisplay);
#endif

    bool isHandlingPreventableTouchStart() const { return m_handlingPreventableTouchStartCount; }
    bool isHandlingPreventableTouchMove() const { return m_touchMovePreventionState == EventPreventionState::Waiting; }
    bool isHandlingPreventableTouchEnd() const { return m_handlingPreventableTouchEndCount; }

    NODELETE bool hasQueuedKeyEvent() const;
    NODELETE const NativeWebKeyboardEvent& firstQueuedKeyEvent() const LIFETIME_BOUND;

    void grantAccessToAssetServices();
    void revokeAccessToAssetServices();
#if !ENABLE(REMOVE_XPC_AND_MACH_SANDBOX_EXTENSIONS_IN_WEBCONTENT)
    void switchFromStaticFontRegistryToUserFontRegistry();
#endif
    void disableURLSchemeCheckInDataDetectors() const;

    void setIsTakingSnapshotsForApplicationSuspension(bool);
    bool isTakingSnapshotsForApplicationSuspension() const { return m_isTakingSnapshotsForApplicationSuspension; }

    void setNeedsDOMWindowResizeEvent();

#if ENABLE(APP_BOUND_DOMAINS)
    std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain() const { return m_isNavigatingToAppBoundDomain; }
    void isNavigatingToAppBoundDomainTesting(CompletionHandler<void(bool)>&&);
    void isForcedIntoAppBoundModeTesting(CompletionHandler<void(bool)>&&);
    std::optional<NavigatingToAppBoundDomain> isTopFrameNavigatingToAppBoundDomain() const { return m_isTopFrameNavigatingToAppBoundDomain; }
#else
    std::optional<NavigatingToAppBoundDomain> isNavigatingToAppBoundDomain() const { return std::nullopt; }
#endif

#if PLATFORM(COCOA)
    WebCore::ResourceError errorForUnpermittedAppBoundDomainNavigation(const URL&);
#endif

    void disableServiceWorkerEntitlementInNetworkProcess();
    void clearServiceWorkerEntitlementOverride(CompletionHandler<void()>&&);
        
#if PLATFORM(COCOA)
    std::optional<IPC::AsyncReplyID> grantAccessToCurrentPasteboardData(const String& pasteboardName, CompletionHandler<void()>&&, std::optional<WebCore::FrameIdentifier> = std::nullopt);
#endif

#if PLATFORM(MAC)
    NSMenu *activeContextMenu() const;
    RetainPtr<NSEvent> createSyntheticEventForContextMenu(WebCore::FloatPoint) const;
#if ENABLE(CONTEXT_MENUS) && HAVE(APPKIT_GESTURES_SUPPORT)
    // Gets the page's context menu for a touch drag, without presenting it.
    void requestContextMenuForDrag(const WebCore::IntPoint& locationInRootView, CompletionHandler<void(RetainPtr<NSMenu>)>&&);
    CompletionHandler<void(RetainPtr<NSMenu>)> takeContextMenuForDragCompletionHandler(WebContextMenuProxy&);
#endif
#endif

#if ENABLE(CONTEXT_MENUS)
    void platformDidSelectItemFromActiveContextMenu(const WebContextMenuItemData&, std::optional<WebCore::FrameIdentifier>, CompletionHandler<void()>&&);
#endif

#if PLATFORM(MAC)
    void executeUserInitiatedCopyCommand();
    CompletionHandler<void()> grantUserInitiatedCopy(std::optional<WebCore::FrameIdentifier>);
#endif

#if ENABLE(MEDIA_USAGE)
    MediaUsageManager& mediaUsageManager() LIFETIME_BOUND;
    void addMediaUsageManagerSession(WebCore::MediaSessionIdentifier, const String&, IPC::Untrusted<URL>&&);
    void updateMediaUsageManagerSessionState(WebCore::MediaSessionIdentifier, const WebCore::MediaUsageInfo&);
    void removeMediaUsageManagerSession(WebCore::MediaSessionIdentifier);
#endif

#if PLATFORM(VISION)
    void enterExternalPlaybackForNowPlayingMediaSession(CompletionHandler<void(bool, UIViewController *)>&&, CompletionHandler<void(bool)>&&);
    void exitExternalPlayback();
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    NODELETE bool canEnterFullscreen();
    void enterFullscreen();

    NODELETE void failedToEnterFullscreen(PlaybackSessionContextIdentifier);
    void willEnterFullscreen(PlaybackSessionContextIdentifier);
    void didEnterFullscreen(PlaybackSessionContextIdentifier);
    void didExitFullscreen(PlaybackSessionContextIdentifier);
    void didCleanupFullscreen(PlaybackSessionContextIdentifier);
#if PLATFORM(IOS_FAMILY)
    void didEnterStandby(PlaybackSessionContextIdentifier);
    void didExitStandby(PlaybackSessionContextIdentifier);
#endif
#else
    void didEnterFullscreen();
    void didExitFullscreen();
#endif

    void setDevicePostureType(WebCore::DevicePostureType);

    void setHasExecutedAppBoundBehaviorBeforeNavigation() { m_hasExecutedAppBoundBehaviorBeforeNavigation = true; }

    WebPopupMenuProxy* activePopupMenu() const LIFETIME_BOUND { return m_activePopupMenu.get(); }
#if ENABLE(CONTEXT_MENUS) && !PLATFORM(MAC)
    WebContextMenuProxy* activeContextMenu() const LIFETIME_BOUND { return m_activeContextMenu.get(); }
#endif

    void preconnectTo(WebCore::ResourceRequest&&, OptionSet<WebCore::AdvancedPrivacyProtections> = { });

    bool canUseCredentialStorage() { return m_canUseCredentialStorage; }
    void setCanUseCredentialStorage(bool);

#if ENABLE(PDF_HUD)
    void createPDFHUD(PDFPluginIdentifier, WebCore::FrameIdentifier, const WebCore::IntRect&);
    void updatePDFHUDLocation(PDFPluginIdentifier, const WebCore::IntRect&);
#if ENABLE(AX_PDF_SUPPORT)
    void updatePDFHUDAccessibilityDisplayMode(PDFPluginIdentifier, PDFAccessibilityDisplayModeState);
#endif
    void removePDFHUD(PDFPluginIdentifier);
    void showPDFHUD(PDFPluginIdentifier);
#endif

#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)
    void createPDFPageNumberIndicator(PDFPluginIdentifier, const WebCore::IntRect&, uint64_t pageCount);
    void updatePDFPageNumberIndicatorLocation(PDFPluginIdentifier, const WebCore::IntRect&);
    void updatePDFPageNumberIndicatorCurrentPage(PDFPluginIdentifier, uint64_t pageIndex);
    void removePDFPageNumberIndicator(PDFPluginIdentifier);
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(UNIFIED_PDF)
    PDFPluginDisplayMode pdfDisplayMode() const;
    void setPDFDisplayMode(PDFPluginDisplayMode);

    void requestPDFDisplayMode(PDFPluginDisplayMode);
    void setInitialPDFDisplayMode(PDFPluginDisplayMode);
#endif

    GeolocationUsageState geolocationUsageState() const { return m_geolocationUsageState; }
    Seconds geolocationUsageRecentInterval() const { return m_geolocationUsageRecentInterval; }
    void setGeolocationUsageRecentInterval(Seconds interval) { m_geolocationUsageRecentInterval = interval; }

    Seconds mediaCaptureReportingDelay() const { return m_mediaCaptureReportingDelay; }
    void setMediaCaptureReportingDelay(Seconds captureReportingDelay) { m_mediaCaptureReportingDelay = captureReportingDelay; }
    size_t suspendMediaPlaybackCounter() { return m_suspendMediaPlaybackCounter; }

    void requestSpeechRecognitionPermission(WebCore::SpeechRecognitionRequest&, FrameInfoData&&, SpeechRecognitionPermissionRequestCallback&&);
    void requestSpeechRecognitionPermissionByDefaultAction(const WebCore::SecurityOriginData&, CompletionHandler<void(bool)>&&);
    void requestUserMediaPermissionForSpeechRecognition(WebCore::FrameIdentifier mainFrameIdentifier, FrameInfoData&&, const WebCore::SecurityOrigin&, const WebCore::SecurityOrigin&, CompletionHandler<void(bool)>&&);

    void requestMediaKeySystemPermissionByDefaultAction(const WebCore::SecurityOriginData&, CompletionHandler<void(bool)>&&);

    void syncIfMockDevicesEnabledChanged();

    void copyLinkWithHighlight();

    void createTextFragmentDirectiveFromSelection(CompletionHandler<void(URL&&)>&&);
    void getTextFragmentRanges(CompletionHandler<void(const Vector<EditingRange>&&)>&&);

#if ENABLE(APP_HIGHLIGHTS)
    void createAppHighlightInSelectedRange(WebCore::CreateNewGroupForHighlight, WebCore::HighlightRequestOriginatedInApp);
    void createAppHighlightInSelectedRange(WebCore::FrameIdentifier, WebCore::CreateNewGroupForHighlight, WebCore::HighlightRequestOriginatedInApp);
    void restoreAppHighlightsAndScrollToIndex(const Vector<Ref<WebCore::SharedMemory>>& highlights, const std::optional<unsigned> index);
    void setAppHighlightsVisibility(const WebCore::HighlightVisibility);
    bool appHighlightsVisibility();
    CGRect appHighlightsOverlayRect();
#endif

#if ENABLE(MEDIA_STREAM)
    NODELETE UserMediaPermissionRequestManagerProxy* userMediaPermissionRequestManagerIfExists();
    WebCore::CaptureSourceOrError createRealtimeMediaSourceForSpeechRecognition(WebProcessProxy&, WebCore::PageIdentifier, WebCore::SpeechRecognitionConnectionClientIdentifier);
    void clearUserMediaPermissionRequestHistory(WebCore::PermissionName);
    bool shouldListenToVoiceActivity() const;
    void updateShouldListenToVoiceActivity();
    void voiceActivityDetected();
#endif

#if PLATFORM(MAC)
    void changeUniversalAccessZoomFocus(const WebCore::IntRect&, const WebCore::IntRect&);

    bool acceptsFirstMouse(int eventNumber, Ref<WebMouseEvent>&&);
#endif

    bool isServiceWorkerPage() const { return m_isServiceWorkerPage; }

#if PLATFORM(IOS_FAMILY)
    void handleWheelEventWithoutScrolling(Ref<WebWheelEvent>&&, CompletionHandler<void(bool)>&&);
    void sendWheelEventWithoutScrolling(WebCore::FrameIdentifier, Ref<WebWheelEvent>&&, CompletionHandler<void(bool)>&&);
#endif

#if ENABLE(CONTEXT_MENUS) && ENABLE(IMAGE_ANALYSIS)
    void handleContextMenuLookUpImage();
#endif

#if ENABLE(CONTEXT_MENUS) && ENABLE(IMAGE_ANALYSIS)
    void handleContextMenuCopySubject(const String& preferredMIMEType);
#endif

#if USE(APPKIT)
    void beginPreviewPanelControl(QLPreviewPanel *);
    void endPreviewPanelControl(QLPreviewPanel *);
    void closeSharedPreviewPanelIfNecessary();
#endif

#if HAVE(TRANSLATION_UI_SERVICES) && ENABLE(CONTEXT_MENUS)
    bool canHandleContextMenuTranslation() const;
    void handleContextMenuTranslation(const WebCore::TranslationContextMenuInfo&);
#endif

#if ENABLE(WRITING_TOOLS)
#if PLATFORM(MAC)
    bool shouldEnableWritingToolsRequestedTool(WebCore::WritingTools::RequestedTool) const;
#endif
#if ENABLE(CONTEXT_MENUS)
    bool canHandleContextMenuWritingTools() const;
    void handleContextMenuWritingTools(const WebContextMenuItemData&);
    void handleContextMenuWritingTools(WebCore::WritingTools::RequestedTool);
#endif
#endif

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    void createMediaSessionCoordinator(Ref<MediaSessionCoordinatorProxyPrivate>&&, CompletionHandler<void(bool)>&&);
#endif

    bool lastNavigationWasAppInitiated() const { return m_lastNavigationWasAppInitiated; }

#if PLATFORM(COCOA)
    void setLastNavigationWasAppInitiated(WebCore::ResourceRequest&);
    void lastNavigationWasAppInitiated(CompletionHandler<void(bool)>&&);
    void appPrivacyReportTestingData(CompletionHandler<void(const AppPrivacyReportTestingData&)>&&);
    void clearAppPrivacyReportTestingData(CompletionHandler<void()>&&);

    NSDictionary *contentsOfUserInterfaceItem(NSString *userInterfaceItem);

    RetainPtr<WKWebView> cocoaView();
    void setCocoaView(WKWebView *);
#endif

#if USE(GLIB)
    WebKitWebView* platformView();
    void setPlatformView(WebKitWebView *);
#endif

    bool shouldAvoidSynchronouslyWaitingToPreventDeadlock() const;

#if ENABLE(IMAGE_ANALYSIS) && PLATFORM(MAC)
    WKQuickLookPreviewController *quickLookPreviewController() const LIFETIME_BOUND { return m_quickLookPreviewController.get(); }
#endif

    RefPtr<WebProcessProxy> processForSite(const WebCore::Site&);

    void observeAndCreateRemoteSubframesInOtherProcesses(WebFrameProxy&, const String& frameName);
    void broadcastDocumentSyncData(IPC::Connection&, const WebCore::DocumentSyncSerializationData&);
    void broadcastAllDocumentSyncData(IPC::Connection&, Ref<WebCore::DocumentSyncData>&&);
    void applyDeferredTopDocumentSyncDataFromCommittedProcess(Ref<WebCore::DocumentSyncData>&&);

    void broadcastFrameTreeSyncData(IPC::Connection&, WebCore::FrameIdentifier, const WebCore::FrameTreeSyncSerializationData&);
    void handleFrameGeometryUpdates(IPC::Connection&, const Vector<WebCore::FrameGeometryUpdate>&);

    void didNotifyUserActivation(IPC::Connection&, WebCore::FrameIdentifier, MonotonicTime, std::optional<WebCore::UserGestureTokenIdentifier>);
    void didConsumeUserActivation(IPC::Connection&, WebCore::FrameIdentifier);
    void didConsumeHistoryActionUserActivation(IPC::Connection&, WebCore::FrameIdentifier);
    void didRevokeForcedUserActivation(IPC::Connection&, WebCore::FrameIdentifier, WebCore::UserGestureTokenIdentifier);
    void revokeForcedUserActivationInOtherProcesses(WebCore::UserGestureTokenIdentifier);
    void revokeOutstandingForcedUserActivationsForFrame(WebCore::FrameIdentifier);
    void revokeOutstandingForcedUserActivationsForProcess(const WebProcessProxy&);
    RefPtr<WebProcessProxy> validatedUserActivationSenderProcess(IPC::Connection&, WebCore::FrameIdentifier sourceFrameID, std::optional<WebCore::UserGestureTokenIdentifier> forcedActivationToken);
    void didHandleFirstUserGesture(IPC::Connection&, WebCore::FrameIdentifier, MonotonicTime);

    void addOpenedPage(WebPageProxy&);
    NODELETE bool hasOpenedPage() const;
    bool shouldReuseMainFrameOnProcessSwap(const BrowsingContextGroup& targetGroup) const;

    void requestImageBitmap(const WebCore::ElementContext&, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&, const String& sourceMIMEType)>&&);

#if PLATFORM(MAC)
    bool isQuarantinedAndNotUserApproved(const URL&);
#endif

    void showNotification(IPC::Connection&, const WebCore::NotificationData&, RefPtr<WebCore::NotificationResources>&&);
    void cancelNotification(const WTF::UUID& notificationID);
    void clearNotifications(const Vector<WTF::UUID>& notificationIDs);
    void didDestroyNotification(const WTF::UUID& notificationID);
    void pageWillLikelyUseNotifications();

#if USE(SYSTEM_PREVIEW)
    void beginSystemPreview(IPC::Connection&, IPC::Untrusted<URL>&&, IPC::Untrusted<WebCore::SecurityOriginData>&& topOrigin, const WebCore::SystemPreviewInfo&, CompletionHandler<void()>&&);
    void setSystemPreviewCompletionHandlerForLoadTesting(CompletionHandler<void(bool)>&&);
#endif

#if ENABLE(IMAGE_ANALYSIS) && ENABLE(VIDEO)
    void beginTextRecognitionForVideoInElementFullScreen(IPC::Connection&, WebCore::HTMLMediaElementIdentifier, WebCore::ShareableBitmapHandle&&, WebCore::FloatRect);
    void cancelTextRecognitionForVideoInElementFullScreen();
#endif

#if ENABLE(IMAGE_ANALYSIS)
    void replaceImageForRemoveBackground(const WebCore::ElementContext&, const Vector<String>& types, std::span<const uint8_t>);
    void shouldAllowRemoveBackground(const WebCore::ElementContext&, CompletionHandler<void(bool)>&&);
#endif

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    void setIsWindowResizingEnabled(bool);
#endif

#if ENABLE(ATTACHMENT_ELEMENT) && PLATFORM(MAC)
    RefPtr<WebCore::NativeImage> iconForDirectory(NSFileWrapper *, const WebCore::FloatSize&);
#endif

#if ENABLE(NOTIFICATIONS)
    void clearNotificationPermissionState();
#endif

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
    void setInteractionRegionsEnabled(bool);
#endif

    void queryPermission(const WebCore::ClientOrigin&, const WebCore::PermissionDescriptor&, CompletionHandler<void(std::optional<WebCore::PermissionState>)>&&);

    void generateTestReport(StringImpl* message, StringImpl* group);

    void didDestroyFrame(IPC::Connection&, WebCore::FrameIdentifier);
    void frameWasRemoved(WebCore::FrameIdentifier, WebFrameProxy*, IPC::Connection* sender);
    void disconnectFramesFromPage();

    void didCommitLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& untrustedReportedOrigin, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, String&& mimeType, bool frameHasCustomContentProvider, WebCore::FrameLoadType, bool hasCertificateInfo, bool usedLegacyTLS, bool wasPrivateRelayed, String&& proxyName, const WebCore::ResourceResponseSource, bool containsPluginDocument, WebCore::HasInsecureContent, WebCore::MouseEventPolicy, WebCore::DocumentSecurityPolicy&&, IPC::Untrusted<HashSet<WebCore::SecurityOriginData>>&& cspOriginsThatUpgradeInsecureNavigations, const UserData&, WebCore::RestoredFromBackForwardCache, RefPtr<FrameState>&& redirectReplaceFrameState);

    void didCreateSleepDisabler(IPC::Connection&, WebCore::SleepDisablerIdentifier, const String& reason, bool display);
    void didDestroySleepDisabler(WebCore::SleepDisablerIdentifier);

#if ENABLE(NETWORK_ISSUE_REPORTING)
    void reportNetworkIssue(const URL&);
#endif

    void useRedirectionForCurrentNavigation(const WebCore::ResourceResponse&);

#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    void pauseAllAnimations(CompletionHandler<void()>&&);
    void playAllAnimations(CompletionHandler<void()>&&);
    void clearImageAnimationEnabledOverride() { m_imageAnimationEnabledOverride = std::nullopt; }
    bool allowsAnyAnimationToPlay() { return m_allowsAnyAnimationToPlay; }
    void isAnyAnimationAllowedToPlayDidChange(bool anyAnimationCanPlay) { m_allowsAnyAnimationToPlay = anyAnimationCanPlay; }
#endif
    String scrollbarStateForScrollingNodeID(std::optional<WebCore::ScrollingNodeID>, bool isVertical);

#if ENABLE(WEBXR)
    PlatformXRSystem* xrSystem() const;
    void restartXRSessionActivityOnProcessResumeIfNeeded();
#endif

    NODELETE WebColorPickerClient& colorPickerClient() LIFETIME_BOUND;

    NODELETE WebPopupMenuProxyClient& popupMenuClient() LIFETIME_BOUND;

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtectionsPolicies() const { return m_advancedPrivacyProtectionsPolicies; }
#endif

#if ENABLE(WPE_PLATFORM) && (USE(GBM) || OS(ANDROID))
    void preferredBufferFormatsDidChange();
#endif

    NODELETE WebPageProxyMessageReceiverRegistration& messageReceiverRegistration() LIFETIME_BOUND;
    NODELETE WebNotificationManagerMessageHandler& notificationManagerMessageHandler() LIFETIME_BOUND;

#if HAVE(ESIM_AUTOFILL_SYSTEM_SUPPORT)
    bool shouldAllowAutoFillForCellularIdentifiers() const;
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    const MediaCapability* mediaCapability() const;
    void resetMediaCapability();
    void updateMediaCapability();

    const MediaCapability* displayCaptureCapability() const;
    void resetDisplayCaptureCapability();
    void updateDisplayCaptureCapability();
#endif

    void requestAllTextAndRects(CompletionHandler<void(Vector<Ref<API::TextRun>>&&)>&&);

    void requestTargetedElement(const API::TargetedElementRequest&, CompletionHandler<void(const Vector<Ref<API::TargetedElementInfo>>&)>&&);
    void requestAllTargetableElements(float, CompletionHandler<void(Vector<Vector<Ref<API::TargetedElementInfo>>>&&)>&&);
    void takeSnapshotForTargetedElement(const API::TargetedElementInfo&, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);
    void cssPageBoxesSnapshotForTesting(const WebCore::IntSize& defaultPageBoxSize, int defaultPageMargin, Vector<std::pair<unsigned, unsigned>>&& pageRanges, CompletionHandler<void(std::optional<WebCore::ShareableBitmapHandle>&&)>&&);

    void hasTextExtractionFilterRules(CompletionHandler<void(bool)>&&);
    void updateTextExtractionFilterRules(Vector<WebCore::TextExtraction::FilterRuleData>&&);
    void applyTextExtractionFilter(const String& input, CompletionHandler<void(String&&)>&&);

    TextExtractionCache& textExtractionCache() LIFETIME_BOUND;
    TextExtractionRevision textExtractionRevision() const;

    void hasVideoInPictureInPictureDidChange(bool);

#if ENABLE(WRITING_TOOLS)
    void setWritingToolsActive(bool);

    WebCore::WritingTools::Behavior writingToolsBehavior() const;

    void willBeginWritingToolsSession(const std::optional<WebCore::WritingTools::Session>&, Vector<WebCore::JSHandleIdentifier>&& preservedNodeIdentifiers, CompletionHandler<void(const Vector<WebCore::WritingTools::Context>&)>&&);

    void didBeginWritingToolsSession(const WebCore::WritingTools::Session&, const Vector<WebCore::WritingTools::Context>&);

    void proofreadingSessionDidReceiveSuggestions(const WebCore::WritingTools::Session&, const Vector<WebCore::WritingTools::TextSuggestion>&, const WebCore::CharacterRange&, const WebCore::WritingTools::Context&, bool finished, CompletionHandler<void()>&&);

    void proofreadingSessionDidUpdateStateForSuggestion(const WebCore::WritingTools::Session&, WebCore::WritingTools::TextSuggestionState, const WebCore::WritingTools::TextSuggestion&, const WebCore::WritingTools::Context&);

    void willEndWritingToolsSession(const WebCore::WritingTools::Session&, bool accepted, CompletionHandler<void()>&&);

    void didEndWritingToolsSession(const WebCore::WritingTools::Session&, bool accepted, bool hasPendingTextAnimations = false);

    void compositionSessionDidReceiveTextWithReplacementRange(const WebCore::WritingTools::Session&, const WebCore::AttributedString&, const WebCore::CharacterRange&, const WebCore::WritingTools::Context&, bool finished, CompletionHandler<void()>&&);

    void writingToolsSessionDidReceiveAction(const WebCore::WritingTools::Session&, WebCore::WritingTools::Action);

    void proofreadingSessionSuggestionTextRectsInRootViewCoordinates(const WebCore::CharacterRange&, CompletionHandler<void(Vector<WebCore::FloatRect>&&)>&&);
    void updateTextVisibilityForActiveWritingToolsSession(const WebCore::CharacterRange&, bool, const WTF::UUID&, CompletionHandler<void()>&&);
    void textPreviewDataForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
    void decorateTextReplacementsForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void()>&&);
    void setSelectionForActiveWritingToolsSession(const WebCore::CharacterRange&, CompletionHandler<void()>&&);

    bool isWritingToolsActive() const { return m_isWritingToolsActive; }
    WebFrameProxy* writingToolsSessionFrame() const LIFETIME_BOUND { return m_writingToolsSessionFrame.get(); }

    void proofreadingSessionShowDetailsForSuggestionWithIDRelativeToRect(IPC::Connection&, const WebCore::WritingTools::TextSuggestionID&, WebCore::IntRect selectionBoundsInRootView);
    void proofreadingSessionUpdateStateForSuggestionWithID(IPC::Connection&, WebCore::WritingTools::TextSuggestionState, const WebCore::WritingTools::TextSuggestionID&);

    void addTextAnimationForAnimationID(IPC::Connection&, const WTF::UUID&, const WebCore::TextAnimationData&, const RefPtr<WebCore::TextIndicator>);
    void addTextAnimationForAnimationIDWithCompletionHandler(IPC::Connection&, const WTF::UUID&, const WebCore::TextAnimationData&, const RefPtr<WebCore::TextIndicator>, WTF::CompletionHandler<void(WebCore::TextAnimationRunMode)>&&);
    void removeTextAnimationForAnimationID(IPC::Connection&, const WTF::UUID&);

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
    void addTextEffectForID(IPC::Connection&, const WTF::UUID&, WebCore::TextEffectData&&, RefPtr<WebCore::TextIndicator>&&, RefPtr<WebCore::TextIndicator>&& decorationIndicator);
    void removeTextEffectForID(IPC::Connection&, const WTF::UUID&);
#endif

    void callCompletionHandlerForAnimationID(const WTF::UUID&, WebCore::TextAnimationRunMode);
#if PLATFORM(IOS_FAMILY)
    void storeDestinationCompletionHandlerForAnimationID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
#endif
    void getTextIndicatorForID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
    size_t textAnimationIndicatorCountForTesting() const;
    void updateUnderlyingTextVisibilityForTextAnimationID(const WTF::UUID&, bool, CompletionHandler<void()>&& = [] { });

    bool writingToolsTextReplacementsFinished();
    void intelligenceTextAnimationsDidComplete();

    void didEndPartialIntelligenceTextAnimation(IPC::Connection&);
    void didEndPartialIntelligenceTextAnimationImpl();
    void showWritingToolsAffordance(IPC::Connection&);

#if ENABLE(WRITING_TOOLS_TEXT_EFFECTS)
    void updateUnderlyingTextVisibilityForTextEffectID(const WTF::UUID&, bool, CompletionHandler<void()>&&);
    void textIndicatorForTextEffectID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
    void decorationIndicatorForTextEffectID(const WTF::UUID&, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
#endif
#endif

#if PLATFORM(COCOA)
    void createTextIndicatorForElementWithID(const String& elementID, CompletionHandler<void(RefPtr<WebCore::TextIndicator>&&)>&&);
#endif

    void resetVisibilityAdjustmentsForTargetedElements(const Vector<Ref<API::TargetedElementInfo>>&, CompletionHandler<void(bool)>&&);
    void adjustVisibilityForTargetedElements(const Vector<Ref<API::TargetedElementInfo>>&, CompletionHandler<void(bool)>&&);
    void numberOfVisibilityAdjustmentRects(CompletionHandler<void(uint64_t)>&&);

    void addConsoleMessage(WebCore::FrameIdentifier, JSC::MessageSource, JSC::MessageLevel, const String&, std::optional<WebCore::ResourceLoaderIdentifier> = std::nullopt);

#if ENABLE(CONTEXT_MENUS)
    void clearWaitingForContextMenuToShow() { m_waitingForContextMenuToShow = false; }
#endif

    API::WebsitePolicies* mainFrameWebsitePolicies() const LIFETIME_BOUND { return m_mainFrameWebsitePolicies.get(); }

#if PLATFORM(COCOA)
    void sendScrollUpdateForNode(std::optional<WebCore::FrameIdentifier>, WebCore::ScrollUpdate, bool isLastUpdate);
#endif

    NODELETE bool hasAllowedToRunInTheBackgroundActivity() const;

    template<typename M> void sendToProcessContainingFrame(std::optional<WebCore::FrameIdentifier>, M&&, OptionSet<IPC::SendOption> = { });
    template<typename M> void sendToFocusedOrMainFrameProcess(M&&, OptionSet<IPC::SendOption> = { });
    template<typename M, typename C> std::optional<IPC::AsyncReplyID> sendWithAsyncReplyToFocusedOrMainFrameProcess(M&&, C&&, OptionSet<IPC::SendOption> = { });
    template<typename M> IPC::ConnectionSendSyncResult<M> sendSyncToFocusedOrMainFrameProcess(M&&, const IPC::Timeout&, OptionSet<IPC::SendSyncOption> = { });
    template<typename M, typename C> void sendWithAsyncReplyToProcessContainingFrameWithoutDestinationIdentifier(std::optional<WebCore::FrameIdentifier>, M&&, C&&, OptionSet<IPC::SendOption> = { });
    template<typename M, typename C> std::optional<IPC::AsyncReplyID> sendWithAsyncReplyToProcessContainingFrame(std::optional<WebCore::FrameIdentifier>, M&&, C&&, OptionSet<IPC::SendOption> = { });
    template<typename M> IPC::ConnectionSendSyncResult<M> sendSyncToProcessContainingFrame(std::optional<WebCore::FrameIdentifier>, M&&);
    template<typename M> IPC::ConnectionSendSyncResult<M> sendSyncToProcessContainingFrame(std::optional<WebCore::FrameIdentifier>, M&&, const IPC::Timeout&);
    template<typename M> IPC::ConnectionSendSyncResult<M> sendSyncToProcessContainingFrame(std::optional<WebCore::FrameIdentifier>, M&&, const IPC::Timeout&, OptionSet<IPC::SendSyncOption>);
    Ref<WebProcessProxy> processContainingFrame(std::optional<WebCore::FrameIdentifier>);

    RefPtr<WebFrameProxy> frameForRemoteUserInputEventRedispatch(IPC::Connection* replyingConnection, std::optional<WebCore::FrameIdentifier> sourceFrameID, WebCore::FrameIdentifier targetFrameID);

    void forEachWebContentProcess(NOESCAPE const Function<void(WebProcessProxy&, WebCore::PageIdentifier)>&);
    void forEachWebContentProcessIncludingProvisionalPage(NOESCAPE const Function<void(WebProcessProxy&, WebCore::PageIdentifier)>&);

    // Network interception authority. This page owns the one true copy of the interception
    // configuration: the union of the patterns of every consumer. Each WebContent process hosting
    // one of its frames holds a replica, refreshed on every write and seeded from the creation
    // parameters of a process that joins the page later.
    const Inspector::NetworkInterception& networkInterception() const LIFETIME_BOUND;
    // Replaces the patterns of one consumer. The handler runs once every hosting process has the new configuration.
    void setNetworkInterceptPatterns(Inspector::NetworkInterceptOwner, Vector<Inspector::InterceptPattern>&&, CompletionHandler<void()>&&);
    void updateNetworkInterception(CompletionHandler<void()>&&);
    // Sends the resolution of a paused load to the process that paused it.
    void resolveNetworkInterception(const WebCore::ScopedResourceLoaderIdentifier&, Inspector::NetworkInterceptOwner, Inspector::NetworkInterceptionPhase, Inspector::NetworkInterceptionResolution&&);

    void hitTestAtPoint(WebCore::FrameIdentifier, WebCore::FloatPoint, API::ContentWorld&, CompletionHandler<void(std::expected<std::optional<JSHandleInfo>, HitTestAtPointError>&&, WebHitTestResultData&&)>&&);

#if HAVE(SPATIAL_TRACKING_LABEL)
    void setDefaultSpatialTrackingLabel(const String&);
    String defaultSpatialTrackingLabel() const;
    void updateDefaultSpatialTrackingLabel();
#endif

    void addNowPlayingMetadataObserver(const WebCore::NowPlayingMetadataObserver&);
    void removeNowPlayingMetadataObserver(const WebCore::NowPlayingMetadataObserver&);
    void setNowPlayingMetadataObserverForTesting(RefPtr<WebCore::NowPlayingMetadataObserver>&&);
    void nowPlayingMetadataChanged(const WebCore::NowPlayingMetadata&);

    void didAdjustVisibilityWithSelectors(Vector<String>&&);

    // rdar://168057355
    BrowsingContextGroup* WTF_NONNULL browsingContextGroupPtrForSwift() const SWIFT_NAME(browsingContextGroup()) { return &browsingContextGroup(); }
    BrowsingContextGroup& browsingContextGroup() const SWIFT_NAME(__browsingContextGroupUnsafe()) { return m_browsingContextGroup; }
    std::optional<WebCore::FrameIdentifier> openerFrameIdentifier() const { return m_openerFrameIdentifier; }

    NODELETE WebPageProxyTesting* pageForTesting() const;

    void hasActiveNowPlayingSessionChanged(bool);

#if ENABLE(VIDEO_PRESENTATION_MODE)
    void playPredominantOrNowPlayingMediaSession(CompletionHandler<void(bool)>&&);
    void pauseNowPlayingMediaSession(CompletionHandler<void(bool)>&&);
#endif

    void updateActivityState();
    void dispatchActivityStateChange();

    void closeCurrentTypingCommand();

    void receivedQualifiedServerTrust(WebCore::CertificateInfo&&, WebCore::CertificateInfo&&);

    void simulateClickOverFirstMatchingTextInViewportWithUserInteraction(String&& targetText, CompletionHandler<void(bool)>&&);

    void startNetworkRequestsForPageLoadTiming(WebCore::FrameIdentifier);
    void endNetworkRequestsForPageLoadTiming(WebCore::FrameIdentifier, WallTime);

    ProcessActivityGroupContext& activityGroupContext() LIFETIME_BOUND;

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    void updateWebProcessSuspensionDelay();
    Seconds webProcessSuspensionDelay() const;
    bool hasRecentlyVisibleActivity() const;
#endif

    bool isAlwaysOnLoggingAllowed() const;

#if PLATFORM(IOS_FAMILY)
    void didRefreshDisplay();
#endif

#if PLATFORM(COCOA)
    WebCore::FloatPoint mainFrameScrollPosition() const;
#endif

    void fetchSessionStorage(CompletionHandler<void(std::optional<HashMap<WebCore::ClientOrigin, HashMap<String, String>>>&&)>&&);
    void restoreSessionStorage(HashMap<WebCore::ClientOrigin, HashMap<String, String>>&&, CompletionHandler<void(bool)>&&);

#if HAVE(AUDIT_TOKEN)
    NODELETE const std::optional<audit_token_t>& presentingApplicationAuditToken() const LIFETIME_BOUND;
    void setPresentingApplicationAuditToken(const audit_token_t&);
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(MODEL_PROCESS)
    RefPtr<PortalPresentationManagerProxy> portalPresentationManagerProxy() const;
#if ENABLE(SPATIAL_PORTAL)
    void setPortalInteractionRegionContexts(WebCore::PlatformLayerIdentifier, const Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&);
#endif
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    // From the web process.
    void presentVolumetricScene(WebCore::NodeIdentifier, VolumetricSceneContentContext, CompletionHandler<void(bool)>&&);
    void reconnectVolumetricSceneToContentContext(WebCore::NodeIdentifier, VolumetricSceneContentContext);
    void dismissVolumetricScene(WebCore::NodeIdentifier);
    void updateVolumetricSceneHitSphere(WebCore::NodeIdentifier, const WebCore::FloatPoint3D& center, float radius);
    void updateVolumetricSceneContentSize(WebCore::NodeIdentifier, const WebCore::FloatSize&);
    void volumetricSceneAsTextForTesting(WebCore::NodeIdentifier, CompletionHandler<void(String&&)>&&);

    // To the web process, from PortalPresentationManagerProxy.
    void volumetricSceneDidClose(WebCore::NodeIdentifier);
    void updateVolumetricSceneSize(WebCore::NodeIdentifier, WebCore::FloatSize volumeSizeInMeters);
    void setVolumetricSceneInteractionRegionContexts(WebCore::NodeIdentifier, const Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&);
#endif

    bool canStartNavigationSwipeAtLastInteractionLocation() const;

#if ENABLE(WEB_PROCESS_SUSPENSION_DELAY)
    void takeAccessibilityActivityWhenInWindow();
    bool hasAccessibilityActivityForTesting();
#endif

    AboutSchemeHandler& aboutSchemeHandler() const LIFETIME_BOUND { return m_aboutSchemeHandler; }

    bool hasProvisionalPage() const { return m_provisionalPage; }
    bool isRemoteFrameNavigation(Ref<WebProcessProxy>);

#if ENABLE(POINTER_LOCK)
    NODELETE RefPtr<WebProcessProxy> webContentPointerLockProcess();
    void clearWebContentPointerLockProcess();
    void resetPointerLockState(void);
#endif

#if (PLATFORM(GTK) || PLATFORM(WPE)) && (USE(GBM) || OS(ANDROID))
    Vector<RendererBufferFormat> preferredBufferFormats() const;
#endif

#if ENABLE(VIDEO)
    void setCaptionDisplaySettingsPreviewProfileID(WebProcessProxy&, const String&);
    void showCaptionDisplaySettingsPreview(WebProcessProxy&, WebCore::HTMLMediaElementIdentifier);
    void hideCaptionDisplaySettingsPreview(WebProcessProxy&, WebCore::HTMLMediaElementIdentifier);
#endif

    void networkRequestsInProgressDidChange();
    void updateCanShortCircuitHorizontalWheelEvents();

    void takeNetworkActivity();
    void dropNetworkActivity();
    bool hasValidNetworkActivity() const;
    bool hasNetworkActivityInProcessForTesting(const WebProcessProxy&) const;

    void processDidLoseActivities(WebProcessProxy&);
    bool isActivityTarget(const WebProcessProxy&) const;
    void processesDidAllowActivitiesAgain();

    void didCreateRemotePage(RemotePageProxy&);
    void browsingContextGroupDidAddRemotePage();
    void willDestroyRemotePage(RemotePageProxy&);

    void stopAllURLSchemeTasks(WebProcessProxy* = nullptr, std::optional<WebCore::PageIdentifier> = std::nullopt);

#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    NODELETE RefPtr<WebDeviceOrientationUpdateProviderProxy> webDeviceOrientationUpdateProviderProxy();
#endif

    friend class TextExtractionAssertionScope;
    NODELETE UniqueRef<TextExtractionAssertionScope> createTextExtractionAssertionScope();


    bool shouldUseBackForwardCache() const;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void exitImmersive(CompletionHandler<void()>&&);
#endif

    void updateCanGoBackAndForward();

#if HAVE(SAFE_BROWSING)
    void setSafeBrowsingWarningShownForNavigation(WebCore::NavigationIdentifier id) { m_safeBrowsingWarningShownForNavigation = id; }
    std::optional<WebCore::NavigationIdentifier> safeBrowsingWarningShownForNavigation() const { return m_safeBrowsingWarningShownForNavigation; }
#endif

private:
    WebPageProxy(PageClient&, WebProcessProxy&, Ref<API::PageConfiguration>&&);
#if PLATFORM(COCOA)
    void getWebArchiveForFrameTree(WebFrameProxy& rootFrame, const std::optional<HashSet<WebCore::FrameIdentifier>>& selectedFrameIdentifiers, const Vector<WebCore::MarkupExclusionRule>&, const String& mainResourceFileName, CompletionHandler<void(RefPtr<WebCore::LegacyWebArchive>&&)>&&);
#endif
    void platformInitialize();

    template<typename M> void sendToEveryWebContentProcess();

    void sendCORSDisablingPatternsToNetworkProcessIfNecessary();
    void requestTargetedElementForText(WebCore::TargetedElementRequest&&, CompletionHandler<void(const Vector<Ref<API::TargetedElementInfo>>&)>&&);
    void completeTargetedElementRequest(Vector<WebCore::TargetedElementInfo>&&, CompletionHandler<void(const Vector<Ref<API::TargetedElementInfo>>&)>&&);
    void mergeContentFromRemoteFrames(Vector<WebCore::TargetedElementInfo>&&, CompletionHandler<void(Vector<WebCore::TargetedElementInfo>&&)>&&);
    std::optional<WebCore::RegistrableDomain> unpartitionedStorageSiteForNavigation(const WebFrameProxy&, const URL&) const;

    void getWebCryptoMasterKey(CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);
    void wrapCryptoKey(Vector<uint8_t>&&, CompletionHandler<void(std::optional<Vector<uint8_t>>&&)>&&);

    void addAllMessageReceivers();
    void removeAllMessageReceivers();

    void notifyProcessPoolToPrewarm();
    void applyForceLockdownModeChangeIfNeeded();

    void recordFirstPartyVisit(const URL&);

    bool automationSessionHandlesDownload(DownloadProxy&);
    void didDetectPossibleLogin(IPC::Connection&, WebCore::FrameIdentifier, LoginDetectionMethod);

    bool attachmentElementEnabled();
    bool modelElementEnabled();

    bool shouldForceForegroundPriorityForClientNavigation() const;

    void updateMouseEventTargetAfterWindowAndViewFramesChanged();

#if ENABLE(DRAG_SUPPORT)
    void dragEndedInFrame(const std::optional<WebCore::FrameIdentifier>&, const WebCore::IntPoint& clientPosition, const WebCore::IntPoint& globalPosition, OptionSet<WebCore::DragOperation>, CompletionHandler<void(std::optional<WebCore::FrameIdentifier>)>&&);
#endif

#if ENABLE(MODEL_PROCESS)
    bool isValidStageModeFrame(std::optional<WebCore::FrameIdentifier>) const;
    void requestInteractiveModelElementAtPointInFrame(std::optional<WebCore::FrameIdentifier>, WebCore::IntPoint clientPosition, WebCore::IntPoint interactionLocation);
#endif

    bool canCreateFrame(WebCore::FrameIdentifier) const;
    Ref<WebPageProxy> downloadOriginatingPage(const API::Navigation*);
    Ref<WebPageProxy> navigationOriginatingPage(const FrameInfoData&);

    RefPtr<API::Navigation> goToBackForwardItem(WebBackForwardListFrameItem&, WebCore::FrameLoadType, IsSessionRestoreNavigation = IsSessionRestoreNavigation::No, CompletionHandler<void()>&& = [] { }, WebBackForwardListItem* committedItem = nullptr);

    bool dispatchPerFrameTraversals(WebBackForwardListFrameItem& fromFrame, WebBackForwardListFrameItem& toFrame, WebCore::NavigationIdentifier, WebCore::FrameLoadType, WebCore::ShouldRestoreFromBackForwardCache, const WebCore::PublicSuffix&, WTF::CallbackAggregator&);
    bool dispatchChildFrameTraversals(WebBackForwardListFrameItem& fromFrame, WebBackForwardListFrameItem& toFrame, WebCore::NavigationIdentifier, WebCore::FrameLoadType, WebCore::ShouldRestoreFromBackForwardCache, const WebCore::PublicSuffix&, WTF::CallbackAggregator&);
    bool sendGoToBackForwardItemForFrame(WebBackForwardListFrameItem& targetFrame, WebCore::NavigationIdentifier, WebCore::FrameLoadType, WebCore::ShouldRestoreFromBackForwardCache, const WebCore::PublicSuffix&, WTF::CallbackAggregator&, std::optional<WebCore::FrameIdentifier> frameIDForRestoredItem = std::nullopt, CompletionHandler<void(bool)>&& = [](bool) { });
    Ref<WebBackForwardListFrameItem> frameItemForLegacyTraversalRouting(WebBackForwardListItem& targetItem, ASCIILiteral logTag);
    void restoreBackForwardListCurrentItemAfterCanceledTraversal(API::Navigation&);

    void updateActivityState(OptionSet<WebCore::ActivityState> flagsToUpdate);
    enum class ShouldTakeBackgroundActivities : bool { No, Yes };
    void updateThrottleState(ShouldTakeBackgroundActivities = ShouldTakeBackgroundActivities::Yes);
    void updateHiddenPageThrottlingAutoIncreases();

    void sendDisplayToWebProcesses();

    bool suspendCurrentPageIfPossible(API::Navigation&, const ProvisionalPageProxy&, RefPtr<WebFrameProxy>&& mainFrame);
    RefPtr<WebBackForwardListItem> backForwardItemForCachingOutgoingDocument(API::Navigation&);
    std::optional<BackForwardItemIdentifiers> cacheOutgoingDocumentInPlaceIfPossible(API::Navigation&, const ProvisionalPageProxy&, WebFrameProxy& mainFrame, FrameProcess& previousMainFrameProcess);
    RefPtr<FrameProcess> frameProcessForRestoringDocumentCachedInPlace(const WebBackForwardCacheEntry&, const WebBackForwardListItem&);

    enum class ResetStateReason : uint8_t {
        PageInvalidated,
        WebProcessExited,
        NavigationSwap,
    };
    void resetState(ResetStateReason);
    void resetStateAfterProcessExited(ProcessTerminationReason);

    enum class IsCustomUserAgent : bool { No, Yes };
    void setUserAgent(String&&, IsCustomUserAgent = IsCustomUserAgent::No);

#if ENABLE(POINTER_LOCK)
    void didAllowPointerLock(CompletionHandler<void(bool)>&&);
    void didDenyPointerLock(CompletionHandler<void(bool)>&&);
    void requestPointerLock(IPC::Connection&, CompletionHandler<void(bool)>&&);
    void requestPointerUnlock(CompletionHandler<void(bool)>&&);
    void platformLockPointer();
    void platformUnlockPointer();
#endif

#if HAVE(MOUSE_DEVICE_OBSERVATION)
    static bool hasMouseDevice();
#endif

    void didCreateSubframe(IPC::Connection&, WebCore::FrameIdentifier parent, WebCore::FrameIdentifier newFrameID, String&& frameName, WebCore::SandboxFlags, WebCore::ReferrerPolicy, WebCore::ScrollbarMode);

    void didStartProvisionalLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, IPC::Untrusted<URL>&&, IPC::Untrusted<URL>&& unreachableURL, const UserData&, WallTime);
    void didReceiveServerRedirectForProvisionalLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, WebCore::ResourceRequest&&, const UserData&);
    void willPerformClientRedirectForFrame(IPC::Connection&, WebCore::FrameIdentifier, String&& url, double delay, WebCore::LockBackForwardList);
    void didCancelClientRedirectForFrame(IPC::Connection&, WebCore::FrameIdentifier);
    void didChangeProvisionalURLForFrame(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, IPC::Untrusted<URL>&&);
    void didFailProvisionalLoadForFrame(IPC::Connection&, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, String&& provisionalURL, WebCore::ResourceError&&, WebCore::WillContinueLoading, const UserData&, WebCore::WillInternallyHandleFailure);
    void didFinishDocumentLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, const UserData&, WallTime);
    void didFinishLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, const UserData&, WallTime);
    void didFailLoadForFrame(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, WebCore::ResourceRequest&&, std::optional<WebCore::NavigationIdentifier>, const WebCore::ResourceError&, const UserData&);
    void didSameDocumentNavigationForFrame(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>, SameDocumentNavigationType, IPC::Untrusted<URL>&&, const UserData&);
    void didSameDocumentNavigationForFrameViaJS(IPC::Connection&, SameDocumentNavigationType, WebCore::IsNavigationToCurrentFragment, IPC::Untrusted<URL>&&, NavigationActionData&&, const UserData&);
    void didChangeMainDocument(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::NavigationIdentifier>);
    void didExplicitOpenForFrame(IPC::Connection&, WebCore::FrameIdentifier, IPC::Untrusted<URL>&&, String&& mimeType);
#if ENABLE(WEBDRIVER_BIDI)
    void didDispatchLoadEventAfterExplicitOpenForFrame(IPC::Connection&, WebCore::FrameIdentifier);
#endif

    void didReceiveTitleForFrame(IPC::Connection&, WebCore::FrameIdentifier, String&&, const UserData&);
    NODELETE void didFirstLayoutForFrame(WebCore::FrameIdentifier, const UserData&);
    void didFirstVisuallyNonEmptyLayoutForFrame(IPC::Connection&, WebCore::FrameIdentifier, const UserData&, WallTime);
    NODELETE void mainFramePluginHandlesPageScaleGestureDidChange(bool, double minScale, double maxScale);
    void didStartProgress();
    void didChangeProgress(double);
    void didFinishProgress();
    void setNetworkRequestsInProgress(bool);

    void didEndNetworkRequestsForPageLoadTimingTimerFired();

    enum class GeneratePageLoadTimingResult : uint8_t { WaitForPageLoadTimingObject, WaitForFirstVisualLayout, WaitForFirstMeaningfulPaint, WaitForDOMContentLoaded, WaitForLoadEvent, WaitForSubresourcesFinishedLoading, WaitForQuiescence };
    GeneratePageLoadTimingResult generatePageLoadTimingSoonImpl();
    void generatePageLoadTimingSoon();
#if PLATFORM(COCOA)
    void didGeneratePageLoadTiming(const WebPageLoadTiming&);
    bool shouldLaunchPrintProcess(const WebFrameProxy* rootFrame);
    void launchPrintProcessIfNeeded(const WebFrameProxy* rootFrame);
    CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)> launchPrintProcessForDrawingIfNeeded(const WebFrameProxy* rootFrame, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
    std::optional<WebCore::ProcessIdentifier> printProcessIdentifier(const WebFrameProxy* rootFrame);
    void drawToPDF(const std::optional<WebCore::FloatRect>&, bool allowTransparentBackground, std::optional<WebCore::ProcessIdentifier> printProcessIdentifier, CompletionHandler<void(RefPtr<WebCore::SharedBuffer>&&)>&&);
#else
    void didGeneratePageLoadTiming(const WebPageLoadTiming&) { }
#endif
#if ENABLE(PDF_PLUGIN)
    void setFrameHasPDFPlugin(IPC::Connection&, WebCore::FrameIdentifier, bool hasPDFPlugin);
#endif

    void resolveAccessibilityHitTestForTesting(IPC::Connection&, WebCore::FrameIdentifier, WebCore::IntPoint, CompletionHandler<void(String&&)>&&);
#if PLATFORM(MAC)
    void performAccessibilitySearchInRemoteFrame(IPC::Connection&, WebCore::FrameIdentifier, WebCore::AccessibilitySearchCriteriaIPC, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&&);
    void continueAccessibilitySearchFromChildFrame(IPC::Connection&, WebCore::FrameIdentifier childFrameID, WebCore::AccessibilitySearchCriteriaIPC, CompletionHandler<void(Vector<WebCore::AccessibilityRemoteToken>&&)>&&);
    void relayAccessibilitySelectedTextChangeToMainFrame(IPC::Connection&, WebCore::FrameIdentifier, WebCore::AXRemoteFrameSelectedTextChange&&);
#endif
#if PLATFORM(COCOA)
    void updateFixedContainerEdgeSampling(const WebCore::FixedContainerEdges&, bool topIsLocked);
    void resolveFixedContainerEdges();
    void resetFixedContainerEdgeSamplingForMainFrameLoad();
#endif
    void updateSandboxFlags(IPC::Connection&, WebCore::FrameIdentifier, WebCore::SandboxFlags);
    void updateReferrerPolicy(IPC::Connection&, WebCore::FrameIdentifier, WebCore::ReferrerPolicy);
    void updateOpener(IPC::Connection&, WebCore::FrameIdentifier, std::optional<WebCore::FrameIdentifier>);
    void updateScrollingMode(IPC::Connection&, WebCore::FrameIdentifier, WebCore::ScrollbarMode);
    void setFramePrinting(IPC::Connection&, WebCore::FrameIdentifier, bool printing, const WebCore::FloatSize& pageSize, const WebCore::FloatSize& originalPageSize, float maximumShrinkRatio, WebCore::AdjustViewSize shouldAdjustViewSize);

    void didDestroyNavigation(IPC::Connection&, WebCore::NavigationIdentifier);

    void decidePolicyForNavigationAction(Ref<WebProcessProxy>&&, WebFrameProxy&, NavigationActionData&&, CompletionHandler<void(PolicyDecision&&)>&&);
    RefPtr<FrameState> frameStateForBackForwardChildFrame(WebFrameProxy&, WebCore::BackForwardItemIdentifier);
    void decidePolicyForNewWindowAction(IPC::Connection&, NavigationActionData&&, const String& frameName, CompletionHandler<void(PolicyDecision&&)>&&);
    void decidePolicyForResponse(IPC::Connection&, FrameInfoData&&, std::optional<WebCore::NavigationIdentifier>, const WebCore::ResourceResponse&, const WebCore::ResourceRequest&, bool canShowMIMEType, String&& downloadAttribute, CompletionHandler<void(PolicyDecision&&)>&&);
    void beginSafeBrowsingCheck(const URL&, API::Navigation&, bool forMainFrameNavigation);
    void showBrowsingWarning(RefPtr<WebKit::BrowsingWarning>&&);
    void completeSafeBrowsingCheckForModals(bool userProceeded);
    void drainDeferredModalsForNewNavigation();

    WebContentMode effectiveContentModeAfterAdjustingPolicies(API::WebsitePolicies&, const WebCore::ResourceRequest&);

    void willSubmitForm(IPC::Connection&, FrameInfoData&&, FrameInfoData&& sourceFrameInfoData, Vector<std::pair<String, String>>&& textFieldValues, const UserData&, IPC::Untrusted<URL>&& requestURL, const String& method, CompletionHandler<void()>&&);

#if ENABLE(CONTENT_EXTENSIONS)
    void contentRuleListNotification(IPC::Untrusted<URL>&&, WebCore::ContentRuleListResults&&);
    void contentRuleListMatchedRule(WebCore::ContentRuleListMatchedRule&&);
#endif

#if ENABLE(WK_WEB_EXTENSIONS) && ENABLE(CONTENT_EXTENSIONS)
    void contentRuleListDidBlockLoad(WebExtensionContentRuleListBlockedLoadInfo&&);
#endif

    void applyMonitorUnloadToFrameOwner(WebCore::FrameIdentifier, WebCore::IFrameUnloadReason);
#if ENABLE(CONTENT_EXTENSIONS)
    void addNetworkUsageToParentFrameResourceMonitor(IPC::Connection&, WebCore::FrameIdentifier, uint64_t bytes);
#endif

    // History client
    void didNavigateWithNavigationData(IPC::Connection&, const WebNavigationDataStore&, WebCore::FrameIdentifier);
    void didPerformClientRedirect(IPC::Connection&, String&& sourceURLString, String&& destinationURLString, WebCore::FrameIdentifier);
    void didPerformServerRedirect(IPC::Connection&, String&& sourceURLString, String&& destinationURLString, WebCore::FrameIdentifier);
    void didUpdateHistoryTitle(IPC::Connection&, String&& title, String&& url, WebCore::FrameIdentifier);

    // UI client
    void createNewPage(IPC::Connection&, WebCore::WindowFeatures&&, NavigationActionData&&, CompletionHandler<void(std::optional<WebCore::PageIdentifier>, std::optional<WebPageCreationParameters>)>&&);
    void showPage();
    void runJavaScriptAlert(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, String&&, CompletionHandler<void()>&&);
    void runJavaScriptConfirm(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, String&&, CompletionHandler<void(bool)>&&);
    void runJavaScriptPrompt(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, String&&, String&&, CompletionHandler<void(const String&)>&&);
    void setStatusText(const String&);
    void mouseDidMoveOverElement(WebHitTestResultData&&, OptionSet<WebEventModifier>);
    void dispatchFakeMouseMoveEventInRemoteFrame(IPC::Connection&, WebCore::FrameIdentifier, const WebCore::DoublePoint&, const WebCore::DoublePoint&);
    void performHitTestForModifierFlagsChangeInFrame(WebCore::FrameIdentifier, Ref<WebMouseEvent>&&);

    NODELETE void getIsViewVisible(bool&);
    void setIsResizable(bool isResizable);
    void screenToRootView(const WebCore::IntPoint& screenPoint, CompletionHandler<void(const WebCore::IntPoint&)>&&);
    void rootViewPointToScreen(const WebCore::IntPoint& viewPoint, CompletionHandler<void(const WebCore::IntPoint&)>&&);
    void rootViewRectToScreen(const WebCore::IntRect& viewRect, CompletionHandler<void(const WebCore::IntRect&)>&&);
    void accessibilityScreenToRootView(const WebCore::IntPoint& screenPoint, CompletionHandler<void(WebCore::IntPoint)>&&);
    void rootViewToAccessibilityScreen(const WebCore::IntRect& viewRect, CompletionHandler<void(WebCore::IntRect)>&&);
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void requestFrameScreenPosition(WebCore::FrameIdentifier);
    void applyAccessibilityFrameScreenPosition(WebCore::FrameIdentifier, const WebCore::FloatRect& mainFrameViewRect);
#endif
#if PLATFORM(IOS_FAMILY)
    void relayAccessibilityNotification(String&&, std::span<const uint8_t>);
    void relayAriaNotifyNotification(WebCore::AriaNotifyData&&);
    void relayLiveRegionNotification(WebCore::LiveRegionAnnouncementData&&);
    void didDisplayCaptions(Vector<String>&&);
#endif
    void runBeforeUnloadConfirmPanel(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, String&& message, CompletionHandler<void(bool)>&&);
    void pageDidScroll(const WebCore::IntPoint& scrollOffset);
    void runOpenPanel(IPC::Connection&, WebCore::FrameIdentifier, FrameInfoData&&, const WebCore::FileChooserSettings&);
    void transcodeChosenFiles(IPC::Connection&, Vector<String>&& transcodingPaths, String&& destinationUTI, String&& destinationExtension, CompletionHandler<void(Vector<String>&&)>&&);
    bool didChooseFilesForOpenPanelWithImageTranscoding(WebProcessProxy&, const Vector<String>& fileURLs, const Vector<String>& allowedMIMETypes);
    void showShareSheet(IPC::Connection&, WebCore::ShareDataWithParsedURL&&, CompletionHandler<void(bool)>&&);
    void showContactPicker(IPC::Connection&, WebCore::ContactsRequestData&&, CompletionHandler<void(std::optional<Vector<WebCore::ContactInfo>>&&)>&&);
    void printFrame(IPC::Connection&, WebCore::FrameIdentifier, String&&, const WebCore::FloatSize&,  CompletionHandler<void()>&&);

    void requestGeolocationPermissionForFrame(IPC::Connection&, GeolocationIdentifier, FrameInfoData&&, WebCore::AccuracyMode requestedAccuracyMode);
    void revokeGeolocationAuthorizationToken(const String& authorizationToken);
    void setHasActiveGeolocationRequests(IPC::Connection&, WebCore::HasActiveGeolocationRequests);
    void updateGeolocationUsageState();
    void setGeolocationUsageState(GeolocationUsageState);
    void geolocationUsageRecentTimerFired();
    void removeActiveGeolocationRequestsForProcess(WebProcessProxy&);
    void resetGeolocationUsageState();

#if PLATFORM(GTK) || PLATFORM(WPE)
    void sendMessageToWebView(UserMessage&&);
    void sendMessageToWebViewWithReply(UserMessage&&, CompletionHandler<void(UserMessage&&)>&&);

    void didInitiateLoadForResource(WebCore::ResourceLoaderIdentifier, WebCore::FrameIdentifier, WebCore::ResourceRequest&&);
    void didSendRequestForResource(WebCore::ResourceLoaderIdentifier, WebCore::FrameIdentifier, WebCore::ResourceRequest&&, WebCore::ResourceResponse&&);
    void didReceiveResponseForResource(WebCore::ResourceLoaderIdentifier, WebCore::FrameIdentifier, WebCore::ResourceResponse&&);
    void didFinishLoadForResource(WebCore::ResourceLoaderIdentifier, WebCore::FrameIdentifier, WebCore::ResourceError&&);
#endif

    bool shouldClosePreviousPage(const ProvisionalPageProxy&);
    void saveMainFrameWebsitePoliciesToBackForwardCacheEntry(WebBackForwardCacheEntry&) const;
    void updateMainFrameWebsitePoliciesForCommit(API::Navigation*, API::WebsitePolicies* fallbackPolicies, WebCore::RestoredFromBackForwardCache);
    void sendMainFrameWebsitePoliciesToRemotePages();

    enum class MuteCaptureInOtherPages : bool { No, Yes };
    void applyMutedState(WebCore::MediaProducerMutedStateFlags, MuteCaptureInOtherPages, CompletionHandler<void()>&&);

#if ENABLE(MEDIA_STREAM)
    UserMediaPermissionRequestManagerProxy& userMediaPermissionRequestManager() LIFETIME_BOUND;
    void requestUserMediaPermissionForFrame(IPC::Connection&, WebCore::UserMediaRequestIdentifier, FrameInfoData&&, IPC::Untrusted<WebCore::SecurityOriginData>&& userMediaDocumentOriginIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&& topLevelDocumentOriginIdentifier, WebCore::MediaStreamRequest&&);
    void enumerateMediaDevicesForFrame(IPC::Connection&, WebCore::FrameIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&& userMediaDocumentOriginData, IPC::Untrusted<WebCore::SecurityOriginData>&& topLevelDocumentOriginData, CompletionHandler<void(const Vector<WebCore::CaptureDeviceWithCapabilities>&, WebCore::MediaDeviceHashSalts&&)>&&);
    void beginMonitoringCaptureDevices();
    void validateCaptureStateUpdate(IPC::Connection&, WebCore::UserMediaRequestIdentifier, IPC::Untrusted<WebCore::ClientOrigin>&&, FrameInfoData&&, bool isActive, WebCore::MediaProducerMediaCaptureKind, CompletionHandler<void(std::optional<WebCore::Exception>&&)>&&);
    void setShouldListenToVoiceActivity(bool);
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    MediaKeySystemPermissionRequestManagerProxy& mediaKeySystemPermissionRequestManager() LIFETIME_BOUND;
#endif
    void requestMediaKeySystemPermissionForFrame(IPC::Connection&, WebCore::MediaKeySystemRequestIdentifier, WebCore::FrameIdentifier, IPC::Untrusted<WebCore::ClientOrigin>&&, const String&);

    void runModal();
    NODELETE void notifyScrollerThumbIsVisibleInRect(const WebCore::IntRect&);
    void recommendedScrollbarStyleDidChange(int32_t newStyle);
    NODELETE void didChangeScrollbarsForMainFrame(bool hasHorizontalScrollbar, bool hasVerticalScrollbar);
    void didChangeScrollOffsetPinningForMainFrame(WebCore::RectEdges<bool>);
    NODELETE void didChangePageCount(unsigned);
    void themeColorChanged(const WebCore::Color&);
    void pageExtendedBackgroundColorDidChange(const WebCore::Color&);
    EffectivePageAppearance computeEffectivePageAppearance() const;
    void effectivePageAppearanceMightHaveChanged();
    void sampledPageTopColorChanged(const WebCore::Color&);
#if __has_include(<WebKitAdditions/WebPageProxyPrivateAdditions.h>)
#include <WebKitAdditions/WebPageProxyPrivateAdditions.h>
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    void allowImmersiveElement(CompletionHandler<void(bool)>&&);
    void presentImmersiveElement(ImmersiveElementDetails&&, CompletionHandler<void(bool)>&&);
    void dismissImmersiveElement(CompletionHandler<void()>&&);
#endif

    WebCore::Color platformUnderPageBackgroundColor() const;
    void setCanShortCircuitHorizontalWheelEvents(bool);

    enum class ProcessLaunchReason {
        InitialProcess,
        ProcessSwap,
        Crash
    };

    void launchProcess(const WebCore::Site&, ProcessLaunchReason);
    void swapToProvisionalPage(Ref<ProvisionalPageProxy>&&, bool isBrowsingContextGroupSwitch, WebBackForwardListItem* historyItemToUpdate);
    void finishAttachingToWebProcess(const WebCore::Site&, ProcessLaunchReason);

    RefPtr<API::Navigation> launchProcessForReload();

    void requestNotificationPermission(const String& originString, CompletionHandler<void(bool allowed)>&&);

#if ENABLE(WEB_ARCHIVE)
    NODELETE bool shouldAlwaysPromptForPermission(WebCore::PermissionName) const;
#endif

    void didChangeContentSize(const WebCore::IntSize&);
    void didChangeIntrinsicContentSize(const WebCore::IntSize&);

    void showColorPicker(const WebCore::Color& initialColor, const WebCore::IntRect&, ColorControlSupportsAlpha, Vector<WebCore::Color>&&, std::optional<WebCore::FrameIdentifier>&&);

    void showDataListSuggestions(WebCore::DataListSuggestionInformation&&);
    void handleKeydownInDataList(const String&);
    void endDataListSuggestions();

    void showDateTimePicker(WebCore::DateTimeChooserParameters&&);
    void endDateTimePicker();

    void closeOverlayedViews();

    void compositionWasCanceled();
    NODELETE void setHasFocusedElementWithUserInteraction(bool);

#if HAVE(TOUCH_BAR)
    NODELETE void setIsTouchBarUpdateSuppressedForHiddenContentEditable(bool);
    NODELETE void setIsNeverRichlyEditableForTouchBar(bool);
#endif

    void requestDOMPasteAccess(IPC::Connection&, WebCore::DOMPasteAccessCategory, WebCore::FrameIdentifier, const WebCore::IntRect&, const String&, CompletionHandler<void(WebCore::DOMPasteAccessResponse)>&&);
    std::optional<IPC::AsyncReplyID> willPerformPasteCommand(WebCore::DOMPasteAccessCategory, CompletionHandler<void()>&&, std::optional<WebCore::FrameIdentifier> = std::nullopt);

    // Undo management
    void registerEditCommandForUndo(IPC::Connection&, WebUndoStepID, String&& label);
    void registerInsertionUndoGrouping();
    void clearAllEditCommands();
    void canUndoRedo(UndoOrRedo, CompletionHandler<void(bool)>&&);
    void executeUndoRedo(IPC::Connection&, UndoOrRedo, CompletionHandler<void(uint64_t firstSequence, Vector<std::pair<WebUndoStepID, UndoOrRedo>>&& undoRedo)>&&);

    // Keyboard handling
#if PLATFORM(COCOA)
    void executeSavedCommandBySelector(IPC::Connection&, const String& selector, CompletionHandler<void(bool)>&&);
#endif

#if PLATFORM(GTK)
    void getEditorCommandsForKeyEvent(const AtomString&, Vector<String>&);
#endif

#if PLATFORM(GTK) || PLATFORM(WPE)
    void bindAccessibilityTree(const String&);
    OptionSet<WebCore::PlatformEventModifier> currentStateOfModifierKeys();
#endif

#if PLATFORM(GTK)
    void showEmojiPicker(const WebCore::IntRect&, CompletionHandler<void(String&&)>&&);
#endif

    // Popup Menu.
    void showPopupMenuFromFrame(IPC::Connection&, WebCore::FrameIdentifier, const WebCore::IntRect& rectInMainFrameView, uint64_t textDirection, Vector<WebPopupItem>&& items, int32_t selectedIndex, const PlatformPopupMenuData&);
    void hidePopupMenu();

#if ENABLE(CONTEXT_MENUS)
    void showContextMenuFromFrame(IPC::Connection&, FrameInfoData&&, ContextMenuContextData&&, UserData&&);
    bool contextMenuReplyReachesAskingProcess(WebCore::FrameIdentifier);
    bool handleContextMenuSettingOrPanelAction(const WebContextMenuItemData&);
#endif

#if ENABLE(CONTEXT_MENU_EVENT)
    void processContextMenuCallbacks();
#endif

#if ENABLE(TELEPHONE_NUMBER_DETECTION) && PLATFORM(MAC)
    void showTelephoneNumberMenu(const String& telephoneNumber, const WebCore::IntPoint&, const WebCore::IntRect&);
#endif

    // Search popup results
    void saveRecentSearches(IPC::Connection&, const String&, const Vector<WebCore::RecentSearch>&);
    void loadRecentSearches(IPC::Connection&, const String&, CompletionHandler<void(Vector<WebCore::RecentSearch>&&)>&&);

#if PLATFORM(COCOA)
    // Speech.
    void getIsSpeaking(CompletionHandler<void(bool)>&&);
    void speak(const String&);
    void stopSpeaking();

    void searchTheWeb(const String&);

    // Dictionary.
    void didPerformDictionaryLookup(const WebCore::DictionaryPopupInfo&);
#endif

    void stopMakingViewBlankDueToLackOfRenderingUpdateIfNecessary();

    // Spelling and grammar.
    void checkSpellingOfString(const String& text, CompletionHandler<void(int32_t misspellingLocation, int32_t misspellingLength)>&&);
    void checkGrammarOfString(const String& text, CompletionHandler<void(Vector<WebCore::GrammarDetail>&&, int32_t badGrammarLocation, int32_t badGrammarLength)>&&);
    void spellingUIIsShowing(CompletionHandler<void(bool)>&&);
    void updateSpellingUIWithMisspelledWord(const String& misspelledWord);
    void updateSpellingUIWithGrammarString(const String& badGrammarPhrase, const WebCore::GrammarDetail&);
    void learnWord(IPC::Connection&, const String& word);
    void ignoreWord(IPC::Connection&, const String& word);
    void requestCheckingOfString(IPC::Connection&, TextCheckerRequestID, const WebCore::TextCheckingRequestData&, int32_t insertionPoint);
    void requestExtendedCheckingOfString(IPC::Connection&, TextCheckerRequestID, const WebCore::TextCheckingRequestData&, int32_t insertionPoint);

    void takeFocus(WebCore::FocusDirection);
    void setToolTip(const String&);
    void setCursor(const WebCore::Cursor&);
    void setCursorHiddenUntilMouseMoves(bool);

    void discardQueuedMouseEvents();

    void mouseEventHandlingCompleted(bool handled, std::optional<WebCore::RemoteUserInputEventData>);
    void handleMouseEventReplyForParkedEvent(Ref<NativeWebMouseEvent>&&, WebCore::FrameIdentifier, std::optional<WebCore::RemoteUserInputEventData>&&);
    void remoteFrameMouseEventTimedOut();
    void mouseMoveWasHandledInFrame(WebCore::FrameIdentifier);
    void keyEventHandlingCompleted(bool handled);
#if ENABLE(MAC_GESTURE_EVENTS)
    void gestureEventHandlingCompleted(std::optional<WebEventType>, bool handled, std::optional<WebCore::RemoteUserInputEventData>);
#endif
    void didUpdateRenderingAfterCommittingLoad();
#if PLATFORM(IOS_FAMILY)
    void interpretKeyEvent(IPC::Connection&, EditorState&&, KeyEventInterpretationContext&&, CompletionHandler<void(bool)>&&);
    void showPlaybackTargetPicker(bool hasVideo, const WebCore::IntRect& elementRect, WebCore::RouteSharingPolicy, const String&);

    void updateStringForFind(const String&);

    bool isValidPerformActionOnElementAuthorizationToken(const String& authorizationToken) const;
    bool isDesktopClassBrowsingRecommended(const WebCore::ResourceRequest&, const WebCore::QuirksData* resolvedQuirks = nullptr) const;
    bool useDesktopClassBrowsing(const API::WebsitePolicies&, const WebCore::ResourceRequest&, const WebCore::QuirksData* resolvedQuirks = nullptr) const;
    static WebCore::ScreenOrientationType toScreenOrientationType(WebCore::IntDegrees);
#endif

    void focusedFrameChanged(IPC::Connection&, std::optional<WebCore::FrameIdentifier>&&);

    void didFinishLoadingDataForCustomContentProvider(IPC::Connection&, String&& suggestedFilename, std::span<const uint8_t>);

#if USE(AUTOMATIC_TEXT_REPLACEMENT)
    void toggleSmartInsertDelete();
    void toggleSmartLists();
    void toggleAutomaticQuoteSubstitution();
    void toggleAutomaticLinkDetection();
    void toggleAutomaticDashSubstitution();
    void toggleAutomaticTextReplacement();
#endif

#if USE(DICTATION_ALTERNATIVES)
    void showDictationAlternativeUI(IPC::Connection&, const WebCore::FloatRect& boundingBoxOfDictatedText, WebCore::DictationContext);
    void removeDictationAlternatives(WebCore::DictationContext);
    void dictationAlternatives(WebCore::DictationContext, CompletionHandler<void(Vector<String>&&)>&&);
#endif

#if PLATFORM(MAC)
    void substitutionsPanelIsShowing(CompletionHandler<void(bool)>&&);
    void showCorrectionPanel(IPC::Connection&, WebCore::AlternativeTextType panelType, WebCore::FloatRect boundingBoxOfReplacedString, const String& replacedString, const String& replacementString, const Vector<String>& alternativeReplacementStrings);
    void dismissCorrectionPanel(WebCore::ReasonForDismissingAlternativeText);
    void dismissCorrectionPanelSoon(WebCore::ReasonForDismissingAlternativeText, CompletionHandler<void(String&&)>&&);
    void recordAutocorrectionResponse(WebCore::AutocorrectionResponse, const String& replacedString, const String& replacementString);

    void setFocusedElementInputType(InputType);

    void handleAcceptsFirstMouse(Variant<bool, WebCore::RemoteUserInputEventData>&&);
    bool askFramesUnderMouseEvent(WebMouseEvent&, IPC::MessageName, NOESCAPE const Function<std::optional<Variant<bool, WebCore::RemoteUserInputEventData>>(WebProcessProxy&, std::optional<WebCore::FrameIdentifier>)>&);
#endif // PLATFORM(MAC)

#if PLATFORM(IOS_FAMILY)
    WebCore::FloatSize screenSize();
    WebCore::FloatSize availableScreenSize();
    float textAutosizingWidth();
    void updateUnobscuredSafeAreaInsets(const WebCore::FloatBoxExtent&);

    void couldNotRestorePageState();
    void restorePageState(IPC::Connection&, std::optional<WebCore::FloatPoint> scrollPosition, const WebCore::FloatPoint& scrollOrigin, const WebCore::FloatBoxExtent& obscuredInsetsOnSave, double scale);
    void restorePageCenterAndScale(IPC::Connection&, std::optional<WebCore::FloatPoint>, double scale);

    void elementDidFocus(IPC::Connection&, const FocusedElementInformation&, bool userIsInteracting, bool blurPreviousNode, OptionSet<WebCore::ActivityState> activityStateChanges, const UserData&);
    void elementDidBlur(IPC::Connection&);
    void updateInputContextAfterBlurringAndRefocusingElement();
    void didProgrammaticallyClearFocusedElement(WebCore::ElementContext&&);
    void updateFocusedElementInformation(const FocusedElementInformation&);
    void focusedElementDidChangeInputMode(WebCore::InputMode);
    void didReleaseAllTouchPoints();

    void showInspectorHighlight(const WebCore::InspectorOverlayHighlight&);
    void hideInspectorHighlight();

    void enableInspectorNodeSearch();
    void disableInspectorNodeSearch();
#else
    void didReleaseAllTouchPoints() { }
#endif // PLATFORM(IOS_FAMILY)

    void performDragControllerAction(DragControllerAction, WebCore::DragData&, uint64_t dragEventNumber, const std::optional<WebCore::FrameIdentifier>& = std::nullopt);
    void dragWasHandledInFrame(uint64_t dragEventNumber, const std::optional<WebCore::FrameIdentifier>&, const WebCore::DragData&);
    void sendDragExitedToFrame(const std::optional<WebCore::FrameIdentifier>&, const WebCore::IntPoint& clientPosition, const WebCore::DragData&);
    void flushPendingDragUpdateCallbacks();

    void updateBackingStoreDiscardableState();

    void setRenderTreeSize(uint64_t treeSize) { m_renderTreeSize = treeSize; }

    void handleWheelEvent(Ref<WebWheelEvent>&&);
    void sendWheelEvent(WebCore::FrameIdentifier, Ref<WebWheelEvent>&&, OptionSet<WebCore::WheelEventProcessingSteps>, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges, std::optional<bool> willStartSwipe, bool wasHandledForScrolling);
    void handleWheelEventReply(IPC::Connection*, const WebWheelEvent&, std::optional<WebCore::FrameIdentifier> defaultHandlingFrameID, std::optional<WebCore::ScrollingNodeID>, std::optional<WebCore::WheelScrollGestureState>, bool wasHandledForScrolling, bool wasHandledByWebProcess);

    void cacheWheelEventScrollingAccelerationCurve(const NativeWebWheelEvent&);
    void sendWheelEventScrollingAccelerationCurveIfNecessary(WebCore::FrameIdentifier, const WebWheelEvent&);

    WebWheelEventCoalescer& wheelEventCoalescer() LIFETIME_BOUND;

#if HAVE(DISPLAY_LINK)
    void wheelEventHysteresisUpdated(PAL::HysteresisState);
    void updateDisplayLinkFrequency();
#endif
    void updateWheelEventActivityAfterProcessSwap();

#if ENABLE(COORDINATED_TOUCH_EVENTS)
    void processNextQueuedTouchEvent();
    void discardQueuedTouchEvents();
#endif
#if ENABLE(TOUCH_EVENTS)
    void touchEventHandlingCompleted(IPC::Connection*, std::optional<WebEventType>, bool handled);
    void updateTouchEventTracking(const WebTouchEvent&);
    WebCore::TrackingType touchEventTrackingType(const WebTouchEvent&) const;
#endif

#if USE(QUICK_LOOK)
    void didStartLoadForQuickLookDocumentInMainFrame(const String& fileName, const String& uti);
    void didFinishLoadForQuickLookDocumentInMainFrame(WebCore::ShareableResourceHandle&&);
    void requestPasswordForQuickLookDocumentInMainFrame(const String& fileName, CompletionHandler<void(const String&)>&&);
#endif

#if ENABLE(CONTENT_FILTERING)
    void contentFilterDidBlockLoadForFrame(IPC::Connection&, const WebCore::ContentFilterUnblockHandler&, WebCore::FrameIdentifier);
#endif

    void clearStateForTerminatedProcess(WebProcessProxy&);
#if ENABLE(WRITING_TOOLS)
    void removeTextAnimationsForProcess(const WebProcessProxy&);
#endif
    void coalesceSubframeProcessTerminationEvent(ProcessID, ProcessTerminationReason);
    void notifyClientOfCoalescedSubframeTerminationEvent(unsigned terminationEventIdentifier);
    void notifyClientOfMainFrameProcessTerminationEvent(ProcessID, ProcessTerminationReason);
    void notifyClientOfProcessTermination(ProcessID, ProcessTerminationReason, ProcessTerminationScope);
    void tryReloadAfterProcessTermination();
    void maybeReloadAfterCrashWhenVisible();
    bool hasMainFrameNavigationInFlight() const;
    void resetRecentCrashCountSoon();
    NODELETE void resetRecentCrashCount();

    API::DiagnosticLoggingClient* effectiveDiagnosticLoggingClient(WebCore::ShouldSample);

    void viewDidLeaveWindow();
    void viewDidEnterWindow();

    void useFixedLayoutDidChange(bool useFixedLayout) { m_useFixedLayout = useFixedLayout; }
    NODELETE void fixedLayoutSizeDidChange(WebCore::IntSize);

    void imageOrMediaDocumentSizeChanged(const WebCore::IntSize&);
#if ENABLE(VIDEO) && USE(GSTREAMER)
    void requestInstallMissingMediaPlugins(const String& details, const String& description);
#endif

    void startURLSchemeTask(IPC::Connection&, URLSchemeTaskParameters&&);
    void stopURLSchemeTask(IPC::Connection&, WebURLSchemeHandlerIdentifier, WebCore::ResourceLoaderIdentifier);
    void loadSynchronousURLSchemeTask(IPC::Connection&, URLSchemeTaskParameters&&, CompletionHandler<void(const WebCore::ResourceResponse&, const WebCore::ResourceError&, Vector<uint8_t>&&)>&&);

    bool checkURLReceivedFromCurrentOrPreviousWebProcess(WebProcessProxy&, const String&);
    bool checkURLReceivedFromCurrentOrPreviousWebProcess(WebProcessProxy&, const URL&);
    NODELETE void willAcquireUniversalFileReadSandboxExtension(WebProcessProxy&);

    void handleAutoFillButtonClick(IPC::Connection&, const UserData&);

    void didResignInputElementStrongPasswordAppearance(IPC::Connection&, const UserData&);

    void performSwitchHapticFeedback();

    void handleMessage(IPC::Connection&, const String& messageName, const UserData& messageBody);
    void handleSynchronousMessage(IPC::Connection&, const String& messageName, const UserData& messageBody, CompletionHandler<void(UserData&&)>&&);

    void viewIsBecomingVisible();
    void viewIsBecomingInvisible();

#if ENABLE(ATTACHMENT_ELEMENT)
    void registerAttachmentIdentifierFromData(IPC::Connection&, const String&, const String& contentType, const String& preferredFileName, const IPC::SharedBufferReference&);
    void registerAttachmentIdentifierFromFilePath(IPC::Connection&, const String&, const String& contentType, const String& filePath);
    void registerAttachmentsFromSerializedData(IPC::Connection&, Vector<WebCore::SerializedAttachmentData>&&);
    void cloneAttachmentData(IPC::Connection&, const String& fromIdentifier, const String& toIdentifier);

    void platformRegisterAttachment(Ref<API::Attachment>&&, const String& preferredFileName, const IPC::SharedBufferReference&);
    void platformRegisterAttachment(Ref<API::Attachment>&&, const String& filePath);
    void platformCloneAttachment(Ref<API::Attachment>&& fromAttachment, Ref<API::Attachment>&& toAttachment);

    void didInsertAttachmentWithIdentifier(IPC::Connection&, const String& identifier, const String& source, WebCore::AttachmentAssociatedElementType);
    void didRemoveAttachmentWithIdentifier(IPC::Connection&, const String& identifier);
    void didRemoveAttachment(API::Attachment&);
    Ref<API::Attachment> ensureAttachment(const String& identifier);
    void invalidateAllAttachments();

#if PLATFORM(IOS_FAMILY)
    void writePromisedAttachmentToPasteboard(IPC::Connection&, WebCore::PromisedAttachmentInfo&&, const String& authorizationToken);
#endif

    void requestAttachmentIcon(IPC::Connection&, const WebCore::AttachmentIconRequest&, CompletionHandler<void(WebCore::AttachmentIcon&&)>&&);

    void iconForAttachment(const WebCore::AttachmentIconRequest&, CompletionHandler<void(WebCore::AttachmentIcon&&)>&&);
#endif

    void scheduleSiteIsolationPageLoadTelemetry(WebFrameProxy&);
    void logSiteIsolationPageLoadTelemetry();

    void continueNavigationInNewProcess(API::Navigation&, WebFrameProxy&, RefPtr<SuspendedPageProxy>&&, BrowsingContextGroup&, Ref<WebProcessProxy>&&, ProcessSwapRequestedByClient, WebCore::ShouldTreatAsContinuingLoad, std::optional<NetworkResourceLoadIdentifier> existingNetworkResourceLoadIdentifierToResume, WebCore::NavigationUpgradeToHTTPSBehavior, MonotonicTime originalNavigationStartTime, const std::optional<InheritedSite>& backForwardInheritedSite);
    RefPtr<WebProcessProxy> processLoadingNavigation(const API::Navigation&, WebFrameProxy&, WebCore::ProcessIdentifier loadingWebProcess);
    void performProcessSwapForNavigationResponse(API::Navigation&, Ref<BrowsingContextGroup>&&, Ref<WebProcessProxy>&&, WebCore::ProcessIdentifier loadingWebProcess, NetworkResourceLoadIdentifier, MonotonicTime originalNavigationStartTime, CompletionHandler<void(NavigationResponseProcessSwapResult&&)>&&);
    void removeSuspendedPagesBeforeNavigation(WebProcessProxy&, const BrowsingContextGroup&);

    void setNeedsFontAttributes(bool);
    void updateFontAttributesAfterEditorStateChange();

    void didAttachToRunningProcess();

    void logFrameNavigation(const WebFrameProxy&, const URL& pageURL, const WebCore::ResourceRequest&, const URL& redirectURL, bool wasPotentiallyInitiatedByUser);

#if ENABLE(APPLE_PAY)
    void resetPaymentCoordinator(ResetStateReason);
#endif

#if ENABLE(SPEECH_SYNTHESIS)
    void resetSpeechSynthesizer();
#endif

    void didFinishServiceWorkerPageRegistration(bool success);
    void callLoadCompletionHandlersIfNecessary(bool success);

    void waitForInitialLinkDecorationFilteringData(WebFramePolicyListenerProxy&);
    void sendCachedLinkDecorationFilteringData();
    void sendCachedDocumentURLMutationData();
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    void setDocumentURLMutationEnabled(bool);
    const Vector<WebCore::DocumentURLMutationData>& documentURLMutationData() const;
    void updateAllowedQueryParametersForAdvancedPrivacyProtectionsIfNeeded();
    void sendCachedAllowedQueryParametersForAdvancedPrivacyProtections();
#endif

    void clearAudibleActivity();

    void tryCloseTimedOut();
    void closePage(IPC::Connection&);
    bool isConnectionOfMainFrame(const IPC::Connection&) const;
    void makeStorageSpaceRequest(WebCore::FrameIdentifier, const String& originIdentifier, const String& databaseName, const String& displayName, uint64_t currentQuota, uint64_t currentOriginUsage, uint64_t currentDatabaseUsage, uint64_t expectedUsage, CompletionHandler<void(uint64_t)>&&);
        
#if ENABLE(APP_BOUND_DOMAINS)
    bool setIsNavigatingToAppBoundDomainAndCheckIfPermitted(bool isMainFrame, const URL&, std::optional<NavigatingToAppBoundDomain>);
#endif

    void prepareToLoadWebPage(WebProcessProxy&, LoadParameters&);

    void didUpdateEditorState(const EditorState& oldEditorState, const EditorState& newEditorState);

    enum class DialogDisposition : bool { Show, Cancel };
    void runModalJavaScriptDialog(RefPtr<WebFrameProxy>&&, FrameInfoData&&, String&& message, CompletionHandler<void(WebPageProxy&, WebFrameProxy*, FrameInfoData&&, String&&, CompletionHandler<void()>&&, DialogDisposition)>&&);
    void runNextModalJavaScriptDialogIfNeeded();
    void purgeQueuedModalDialogs();

#if ENABLE(IMAGE_ANALYSIS) && PLATFORM(MAC)
    void showImageInQuickLookPreviewPanel(WebCore::ShareableBitmap& imageBitmap, const String& tooltip, const URL& imageURL, QuickLookPreviewActivity);
#endif
        
#if ENABLE(APP_HIGHLIGHTS)
    void setUpHighlightsObserver();
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    void updateFullscreenVideoTextRecognition();
    bool tryToSendCommandToActiveControlledVideo(WebCore::PlatformMediaSessionRemoteControlCommandType);
#endif

#if PLATFORM(COCOA)
    bool useGPUProcessForDOMRenderingEnabled() const { return true; }
#else
    bool useGPUProcessForDOMRenderingEnabled() const;
#endif

    void dispatchLoadEventToFrameOwnerElement(WebCore::FrameIdentifier);
    void renderFallbackContentInFrameOwnerElement(IPC::Connection&, WebCore::FrameIdentifier);
    void addResourceTimingFromSubframe(IPC::Connection&, WebCore::FrameIdentifier childFrameID, WebCore::ResourceTiming&&);

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
    void setMediaCapability(RefPtr<MediaCapability>&&);
    void deactivateMediaCapability(MediaCapability&);
    bool shouldActivateMediaCapability() const;
    bool shouldDeactivateMediaCapability() const;

    void setDisplayCaptureCapability(RefPtr<MediaCapability>&&);
    void deactivateDisplayCaptureCapability(MediaCapability&);
    bool shouldActivateDisplayCaptureCapability() const;
    bool shouldDeactivateDisplayCaptureCapability() const;
    bool hasDisplayCaptureAuthorization() const;
#endif

    // These are intentionally private
    // FIXME: These should be removed in favor of specifying which process(es) to send to.
    template<typename Message> void send(Message&&);
    template<typename Message, typename CH> void sendWithAsyncReply(Message&&, CH&&);

    template<typename F> decltype(auto) sendToWebPage(std::optional<WebCore::FrameIdentifier>, NOESCAPE const F&);

    void sendPreventableTouchEvent(WebCore::FrameIdentifier, Ref<WebTouchEvent>&&);
    void sendUnpreventableTouchEvent(WebCore::FrameIdentifier, Ref<WebTouchEvent>&&);

    void broadcastFocusedFrameToOtherProcesses(IPC::Connection&, std::optional<WebCore::FrameIdentifier>&&);

    void focusRemoteFrame(IPC::Connection&, WebCore::FrameIdentifier, bool allowWindowFocus, std::optional<WebCore::UserGestureTokenIdentifier>);
    void postMessageToRemote(IPC::Connection&, WebCore::FrameIdentifier source, IPC::Untrusted<WebCore::SecurityOriginData>&& sourceOrigin, WebCore::FrameIdentifier target, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&, Vector<Vector<WebCore::RemoteMessageCallFrame>>&&);
    void postMessageToRemoteAndNotifyWhenDispatched(IPC::Connection&, WebCore::FrameIdentifier source, IPC::Untrusted<WebCore::SecurityOriginData>&& sourceOrigin, WebCore::FrameIdentifier target, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&, Vector<Vector<WebCore::RemoteMessageCallFrame>>&&, CompletionHandler<void()>&&);
    void postMessageToRemoteInternal(IPC::Connection&, WebCore::FrameIdentifier source, IPC::Untrusted<WebCore::SecurityOriginData>&& sourceOrigin, WebCore::FrameIdentifier target, IPC::Untrusted<std::optional<WebCore::SecurityOriginData>>&& targetOrigin, const WebCore::MessageWithMessagePorts&, std::optional<WebCore::UserGestureTokenData>&&, Vector<Vector<WebCore::RemoteMessageCallFrame>>&&, CompletionHandlerCallingScope&& didDispatch);
    void sendRemotePostMessage(WebCore::FrameIdentifier source, const WebCore::SecurityOriginData& sourceOrigin, WebCore::FrameIdentifier target, const std::optional<WebCore::SecurityOriginData>& targetOrigin, const WebCore::MessageWithMessagePorts&, const std::optional<WebCore::UserGestureTokenData>&, const Vector<Vector<WebCore::RemoteMessageCallFrame>>&, CompletionHandlerCallingScope&& didDispatch);
    void renderTreeAsTextForTesting(WebCore::FrameIdentifier, uint64_t baseIndent, OptionSet<WebCore::RenderAsTextFlag>, CompletionHandler<void(String&&)>&&);
    void layerTreeAsTextForTesting(WebCore::FrameIdentifier, uint64_t baseIndent, OptionSet<WebCore::LayerTreeAsTextOptions>, CompletionHandler<void(String&&)>&&);
    void dispatchCrossOriginBeforeUnloadCheckForFrame(IPC::Connection&, WebCore::FrameIdentifier, IPC::Untrusted<WebCore::SecurityOriginData>&&);
    void addMessageToConsoleForTesting(String&&);
    void frameTextForTesting(WebCore::FrameIdentifier, CompletionHandler<void(String&&)>&&);
    void bindRemoteAccessibilityFrames(int processIdentifier, WebCore::FrameIdentifier, WebCore::AccessibilityRemoteToken dataToken, CompletionHandler<void(WebCore::AccessibilityRemoteToken, int)>&&);
    void updateRemoteFrameOffsetInMainFrame(WebCore::FrameIdentifier, WebCore::IntPoint);
    void pushCumulativeOffsetInMainFrame(WebFrameProxy&);
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    void updateRemoteFrameAccessibilityInheritedState(WebCore::FrameIdentifier, const WebCore::InheritedFrameState&);
#endif
    void reportMixedContentViolation(WebCore::FrameIdentifier, bool blocked, IPC::Untrusted<URL>&& target);

    void didCacheBackForwardItem(WebCore::BackForwardItemIdentifier, CompletionHandler<void(bool)>&&);
    void didEvictBackForwardItem(WebCore::BackForwardItemIdentifier);
    void didEvictBackForwardFrameItem(WebCore::BackForwardFrameItemIdentifier);
    void didTakeBackForwardItemForRestoration(WebCore::BackForwardItemIdentifier);
    void restoreOrCancelPendingBackForwardIframes(const PendingBackForwardIframeRestore&, WebCore::RestoredFromBackForwardCache);
    void takeBackForwardCacheEntryForAllowedNavigation(API::Navigation&, WebProcessProxy& mainFrameProcess);
    Ref<SuspendedPageProxy> takeSuspendedPageForAllowedNavigation(API::Navigation&, WebProcessProxy& mainFrameProcess);
    void prepareToRestoreCachedChildFrames(API::Navigation&, WebBackForwardListItem&, WebBackForwardCacheEntry&, WebProcessProxy& mainFrameProcess, BrowsingContextGroup&);

    Vector<Ref<WebProcessProxy>> activeRemoteFrameProcesses() const;
    void removeCachedChildFramesInUnsuspendedRemotePages(WebFrameProxy& mainFrame, WebProcessProxy& cachedMainFrameProcess);
    void createRestoredChildFramesInUnsuspendedRemotePages(WebFrameProxy& mainFrame);
    void discardBackForwardCacheEntry(WebCore::BackForwardItemIdentifier);
    void suspendIframeProcessesForBackForwardCache(WebBackForwardListItem&, Vector<Ref<WebProcessProxy>>&&, CompletionHandler<void(bool)>&&);

    void setTextIndicatorFromFrame(WebCore::FrameIdentifier, RefPtr<WebCore::TextIndicator>&&, WebCore::TextIndicatorLifetime);
    void updateTextIndicatorFromFrame(WebCore::FrameIdentifier, RefPtr<WebCore::TextIndicator>&&);
#if PLATFORM(COCOA)
    void clearFindIndicatorShownWithFindOverlay();
#endif

    void frameNameChanged(IPC::Connection&, WebCore::FrameIdentifier, const String& frameName);
    void setFrameNameAndNotifyOtherProcesses(IPC::Connection&, WebFrameProxy&, const String& frameName);

#if ENABLE(GAMEPAD)
    void recentGamepadAccessStateChanged(PAL::HysteresisState);
    void resetRecentGamepadAccessState();
#endif

    void adjustAdvancedPrivacyProtectionsIfNeeded(API::WebsitePolicies&, const URL& destinationURL);
    bool shouldUseOverrideHardwareConcurrency(const URL&) const;

    void setAllowsLayoutViewportHeightExpansion(bool);
    void setBrowsingContextGroup(BrowsingContextGroup&, WebBackForwardListItem* historyItemToUpdate);

#if ENABLE(VIDEO)
    void showCaptionDisplaySettings(WebCore::HTMLMediaElementIdentifier, const WebCore::ResolvedCaptionDisplaySettingsOptions&, CompletionHandler<void(std::expected<void, WebCore::ExceptionData>&&)>&&);
#endif

    struct Internals;
    Internals& internals() LIFETIME_BOUND { return m_internals; }
    const Internals& internals() const LIFETIME_BOUND { return m_internals; }

    void takeVisibleActivity();
    void takeAudibleActivity();
    void takeCapturingActivity();
    void takeMutedCaptureActivity();

    void resetActivityState();
    void dropVisibleActivity();
    void dropAudibleActivity();
    void dropCapturingActivity();
    void dropMutedCaptureActivity();

    bool hasValidVisibleActivity() const;
    bool hasValidAudibleActivity() const;
    bool hasValidCapturingActivity() const;
    bool hasValidMutedCaptureActivity() const;

#if PLATFORM(IOS_FAMILY)
    void takeOpeningAppLinkActivity();
    void dropOpeningAppLinkActivity();
    bool hasValidOpeningAppLinkActivity() const;
#endif

    void takeTextExtractionAssertion();
    void dropTextExtractionAssertion();

    SpeechRecognitionPermissionManager* speechRecognitionPermissionManager() const LIFETIME_BOUND { return m_speechRecognitionPermissionManager; }

#if PLATFORM(COCOA)
    String presentingApplicationBundleIdentifier() const;
    void callAfterNextPresentationUpdateForProcesses(const HashSet<Ref<WebProcessProxy>>&, CompletionHandler<void()>&&);
#endif
#if PLATFORM(IOS_FAMILY)
    void callAfterRemoteFrameProcessesPresentAtDepth(size_t depth, Function<bool()>&& shouldContinue, CompletionHandler<void()>&&);
#endif

    void setCustomUserAgentInternal();
    HashSet<Ref<WebProcessProxy>> webContentProcessesWithFrame();

#if ENABLE(WEB_ARCHIVE)
    struct DataStoreUpdateResult {
        RefPtr<WebsiteDataStore> websiteDataStore;
        RefPtr<WebsiteDataStore> replacedDataStoreForWebArchiveLoad;
    };
    std::expected<DataStoreUpdateResult, WebCore::ResourceError> dataStoreForWebArchiveLoad(WebFrameProxy&, WebCore::PolicyAction, WebCore::NavigationType, API::Navigation&);
#endif

    void beginSiteHasStorageCheck(const URL&, API::Navigation&, WebFramePolicyListenerProxy&);
    void beginEnhancedSecurityLinkCheck(const URL&, API::Navigation&, WebFramePolicyListenerProxy&);

    enum class IsEnhancedSecurityExplicitlySet : bool { No, Yes };
    Ref<WebsiteDataStore> websiteDataStoreForNavigation(const API::WebsitePolicies*);
    LockdownMode lockdownModeForNavigation(const API::WebsitePolicies*) const;
    EnhancedSecurity requestedEnhancedSecurityForNavigation(const API::WebsitePolicies*, WebFrameProxy* securityRestrictionsSourceFrame) const;
    IsEnhancedSecurityExplicitlySet isEnhancedSecurityExplicitlySetForNavigation(const API::WebsitePolicies*) const;
    EnhancedSecurity enhancedSecurityForSiteInBrowsingContextGroup(EnhancedSecurity, IsEnhancedSecurityExplicitlySet, BrowsingContextGroup&, const WebCore::Site&, const WebFrameProxy&) const;
    Ref<BrowsingContextGroup> browsingContextGroupForNavigation(WebFrameProxy&, API::Navigation&, WebsiteDataStore&, LockdownMode, EnhancedSecurity, IsEnhancedSecurityExplicitlySet, ProcessSwapRequestedByClient, WebsiteDataStore* replacedDataStoreForWebArchiveLoad);
    Ref<BrowsingContextGroup> browsingContextGroupForCommittingNavigation(const API::Navigation*) const;
    void selectProcessForNavigation(WebFrameProxy&, API::Navigation&, WebProcessProxy& processInitiatingNavigation, BrowsingContextGroup&, WebsiteDataStore&, API::WebsitePolicies*, const WebCore::Site&, const WebCore::Site& mainFrameSite, const URL& sourceURL, ProcessSwapRequestedByClient, LockdownMode, EnhancedSecurity, const FrameInfoData&, const std::optional<InheritedSite>& backForwardInheritedSite, CompletionHandler<void(Ref<WebProcessProxy>&&, SuspendedPageProxy*, ASCIILiteral)>&&);
    void updateFrameProcessForSite(WebFrameProxy&, const API::Navigation&, const WebCore::Site&, const WebCore::Site& mainFrameSite);
    void loadAlternateHTMLInProcessForNavigation(WebFrameProxy& mainFrame, API::Navigation&);
    void cancelPendingAlternateHTMLLoad();
    bool isAlternateHTMLNavigationForFailingProvisionalLoad(std::optional<WebCore::NavigationIdentifier>, const WebProcessProxy&) const;

    Ref<WebProcessProxy> processForTheFrameItem(WebBackForwardListFrameItem&, std::optional<WebCore::FrameIdentifier> frameIDForRestoredItem = std::nullopt) const;
    Ref<FrameState> copyFrameStateForBackForwardNavigation(WebBackForwardListFrameItem&, WebProcessProxy&) const;
    RefPtr<WebProcessProxy> frameProcessForNonCachedBackForwardNavigation(WebBackForwardListFrameItem&, std::optional<WebCore::FrameIdentifier> frameIDForRestoredItem = std::nullopt) const;

    void setClientNavigationActivity(API::Navigation&);

    const UniqueRef<Internals> m_internals;
    Identifier m_identifier;
    WebCore::PageIdentifier m_webPageID;

    WeakPtr<PageClient> m_pageClient;
    const Ref<API::PageConfiguration> m_configuration;

    std::unique_ptr<API::LoaderClient> m_loaderClient;
    std::unique_ptr<API::PolicyClient> m_policyClient;
    UniqueRef<API::NavigationClient> m_navigationClient;
    UniqueRef<API::HistoryClient> m_historyClient;
    std::unique_ptr<API::IconLoadingClient> m_iconLoadingClient;
    std::unique_ptr<API::FormClient> m_formClient;
    std::unique_ptr<API::UIClient> m_uiClient;
    std::unique_ptr<API::FindClient> m_findClient;
    std::unique_ptr<API::FindMatchesClient> m_findMatchesClient;

    struct FindMatchLocation {
        WebCore::FrameIdentifier frameID;
        uint32_t indexInProcess;
    };
    Vector<FindMatchLocation> m_findMatchLocations;
    const FindMatchLocation* findMatchLocation(int32_t matchIndex) const;
    void showFindOverlayForMatchInFrame(WebCore::FrameIdentifier, WebCore::ProcessIdentifier replyingProcessIdentifier, FindOverlayGeneration findOverlayGenerationWhenRequested);
    void showFindOverlay(FindOverlayGeneration findOverlayGenerationWhenRequested);
    void hideFindOverlay();
    void didDismissFindOverlayForMouseDown(IPC::Connection&);
    enum class FindDismissal : uint8_t {
        ClientRequest,
        MouseDown,
        SubframeProvisionalLoad,
        MainFrameProvisionalLoad,
        PageReset,
    };
    void dismissFindRequest(FindDismissal, std::optional<WebCore::ProcessIdentifier> processThatHidFindUI = std::nullopt, std::optional<WebCore::NavigationIdentifier> mainFrameNavigationID = std::nullopt);
    void dismissFindRequestForProvisionalLoad(WebFrameProxy&, WebProcessProxy&, std::optional<WebCore::NavigationIdentifier>);
    void didFailFindRequest(FindRequestIdentifier, unsigned startedCountRequestsWhenRequested, const HashSet<WebCore::ProcessIdentifier>& processesWithMatches);
    enum class ReplacesFindUI : bool { No, Yes };
    void willStartFindRequest(ReplacesFindUI);
    FindRequestIdentifier startFindRequest(ReplacesFindUI);
    void sendDeferredHideFindUIBroadcast();
    void broadcastHideFindUI(std::optional<WebCore::ProcessIdentifier> processToSkip);
    void setTextSearchOperationIsActive(bool);
    bool m_textSearchOperationIsActive { false };
    std::unique_ptr<API::DiagnosticLoggingClient> m_diagnosticLoggingClient;
    std::unique_ptr<API::ResourceLoadClient> m_resourceLoadClient;
#if ENABLE(CONTEXT_MENUS)
    std::unique_ptr<API::ContextMenuClient> m_contextMenuClient;
#endif
    std::unique_ptr<WebPageInjectedBundleClient> m_injectedBundleClient;
    RefPtr<PageLoadStateObserverBase> m_pageLoadStateObserver;

    const UniqueRef<WebNavigationState> m_navigationState;
    String m_failingProvisionalLoadURL;
    RefPtr<API::Navigation> m_failingProvisionalLoadNavigation;
    RefPtr<API::Navigation> m_pendingAlternateHTMLNavigation;
    bool m_allowsLoadingAlternateHTMLForFailingProvisionalLoadURL { true };
    std::optional<WebCore::NavigationIdentifier> m_alternateHTMLNavigationIDForFailingProvisionalLoad;

    bool m_isCallingCreateNewPage { false };

    struct PendingBlobURLReleaseForOldPage {
        WeakPtr<WebProcessProxy> oldProcess;
        WebCore::PageIdentifier oldPageID;
    };
    std::optional<PendingBlobURLReleaseForOldPage> m_pendingBlobURLReleaseForOldPage;

    std::unique_ptr<WebPageLoadTiming> m_pageLoadTiming;
    std::unique_ptr<WebPageLoadTiming> m_pageLoadTimingPendingCommit;
    HashSet<WebCore::FrameIdentifier> m_framesWithSubresourceLoadingForPageLoadTiming;
    RunLoop::Timer m_generatePageLoadTimingTimer;

    HashMap<WebCore::FrameIdentifier, HashSet<WebCore::UserGestureTokenIdentifier>> m_outstandingForcedUserActivations;

    const UniqueRef<SessionHistoryTraversalQueue> m_sessionHistoryTraversalQueue;

#if PLATFORM(COCOA)
    RunLoop::Timer m_textIndicatorFadeTimer;
    RefPtr<WebCore::TextIndicator> m_textIndicator;
    RetainPtr<WebTextIndicatorLayer> m_textIndicatorLayer;
    std::optional<WebCore::TextIndicatorLifetime> m_textIndicatorLifetime;
    bool m_textIndicatorIsFromWebProcess { false };
    bool m_isTextIndicatorFadeSuspendedForTesting { false };
#endif

    RefPtr<DrawingAreaProxy> m_drawingArea;
#if HAVE(WINDOW_CAPTURE)
    WeakPtr<TabCaptureWindow> m_tabCaptureWindow;
#endif
#if PLATFORM(COCOA)
    std::unique_ptr<RemoteLayerTreeHost> m_frozenRemoteLayerTreeHost;
    RefPtr<RemoteScrollingCoordinatorProxy> m_scrollingCoordinatorProxy;
#endif
    Ref<WebProcessProxy> m_legacyMainFrameProcess;
    const Ref<WebPageGroup> m_pageGroup;
    Ref<WebPreferences> m_preferences;

    const Ref<WebUserContentControllerProxy> m_userContentController;

#if ENABLE(WK_WEB_EXTENSIONS)
    const RefPtr<WebExtensionController> m_webExtensionController;
    WeakPtr<WebExtensionController> m_weakWebExtensionController;
#endif

    const Ref<VisitedLinkStore> m_visitedLinkStore;
    RefPtr<WebFrameProxy> m_mainFrame;
    RefPtr<WebCore::DocumentSyncData> m_topDocumentSyncData;
    RefPtr<WebFrameProxy> m_focusedFrame;
    unsigned m_pendingCrossProcessFocusSearchCount { 0 };
    bool m_isDeferringKeyEventsForCrossProcessFocusSearch { false };

    std::optional<WebCore::ProcessIdentifier> m_focusedElementProcessID;

    String m_userAgent;
    String m_applicationNameForUserAgent;
    String m_applicationNameForDesktopUserAgent;
    String m_customUserAgent;
    bool m_hasCustomUserAgent { false };
    String m_customTextEncodingName;
    String m_overrideContentSecurityPolicy;
    String m_openedMainFrameName;
    WebCore::RegistrableDomain m_openedByScriptDomain;

    const RefPtr<WebInspectorUIProxy> m_inspector;

    struct PendingUndoRedo {
        WebUndoStepID stepID;
        UndoOrRedo action;
        WebCore::ProcessIdentifier process;
        uint64_t sequence;
    };
    Deque<PendingUndoRedo> m_pendingUndoRedo;
    HashMap<WebCore::ProcessIdentifier, uint64_t> m_nextUndoRedoSequenceByProcess;

#if ENABLE(FULLSCREEN_API)
    RefPtr<WebFullScreenManagerProxy> m_fullScreenManager;
    std::unique_ptr<API::FullscreenClient> m_fullscreenClient;
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    RefPtr<PlaybackSessionManagerProxy> m_playbackSessionManager;
    RefPtr<VideoPresentationManagerProxy> m_videoPresentationManager;
    bool m_mockVideoPresentationModeEnabled { false };
#endif

#if ENABLE(MEDIA_USAGE)
    const std::unique_ptr<MediaUsageManager> m_mediaUsageManager;
#endif

#if PLATFORM(IOS_FAMILY)
    std::optional<WebCore::InputMode> m_pendingInputModeChange;
    WebCore::IntDegrees m_deviceOrientation { 0 };
    String m_contentSizeCategory;
    bool m_hasNetworkRequestsOnSuspended { false };
    bool m_isKeyboardAnimatingIn { false };
    bool m_isScrollingOrZooming { false };
#endif

#if PLATFORM(COCOA)
    enum class AutoscrollState : uint8_t { Inactive, Pending, Active };
    AutoscrollState m_autoscrollState { AutoscrollState::Inactive };
#endif

    bool m_isTakingSnapshotsForApplicationSuspension { false };
    bool m_shouldSuppressHDR { false };

#if PLATFORM(MAC)
    bool m_acceptsFirstMouse { false };
    bool m_wantsSelectionGeometryUpdates { false };
    double m_overflowHeightForTopScrollEdgeEffect { 0 };
#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)
    bool m_windowIsInNativeFullScreen { false };
    bool m_fullScreenTitlebarOverlayIsRevealed { false };
#endif
#endif

#if USE(SYSTEM_PREVIEW)
    RefPtr<SystemPreviewController> m_systemPreviewController;
#endif

#if ENABLE(APPLE_PAY_AMS_UI)
    RetainPtr<AMSUIEngagementTask> m_applePayAMSUISession;
#endif

#if ENABLE(WEB_AUTHN)
    RefPtr<WebAuthenticatorCoordinatorProxy> m_webAuthnCredentialsMessenger;
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
    RefPtr<WebPhoneNumberPossessionCoordinatorProxy> m_phoneNumberPossessionCoordinatorProxy;
#endif

#if ENABLE(WEBDRIVER_BIDI)
    // Context of a request parked by a virtual-wallet "wait", so dismiss
    // can release the handler held in BidiDigitalCredentialsAgent.
    std::optional<String> m_pendingDigitalCredentialsWaitContextID;
#endif

#if ENABLE(DATA_DETECTION)
    RetainPtr<NSArray> m_dataDetectionResults;
#endif

    WeakHashSet<WebEditCommandProxy> m_editCommandSet;

#if PLATFORM(COCOA)
    HashSet<String> m_knownKeypressCommandNames;
#endif

    RefPtr<WebPopupMenuProxy> m_activePopupMenu;
    std::optional<WebCore::FrameIdentifier> m_activePopupMenuFrameID;
#if ENABLE(CONTEXT_MENUS)
    RefPtr<WebContextMenuProxy> m_activeContextMenu;
#endif

    Vector<std::pair<String, ApproximateTime>> m_recentlyRequestedDOMPasteOrigins;

#if PLATFORM(MAC)
    RefPtr<API::HitTestResult> m_lastMouseMoveHitTestResult;
    std::optional<WebCore::FrameIdentifier> m_immediateActionHitTestFrameID;
    std::optional<std::pair<IPC::AsyncReplyID, WeakPtr<WebProcessProxy>>> m_outstandingImmediateActionHitTestReply;
#endif

    RefPtr<WebOpenPanelResultListenerProxy> m_openPanelResultListener;

#if ENABLE(MEDIA_STREAM)
    RefPtr<UserMediaPermissionRequestManagerProxy> m_userMediaPermissionRequestManager;
    bool m_shouldListenToVoiceActivity { false };
    OptionSet<WebCore::MediaProducerMediaCaptureKind> m_mutedCaptureKindsDesiredByWebApp;
    WebCore::MediaProducerMutedStateFlags m_captureMutedByCapturePreview;
    unsigned m_capturePreviewPauseCount { 0 };
#if PLATFORM(COCOA)
    MediaPermissionPromptHandlerForTesting m_mediaPermissionPromptHandlerForTesting;
    bool m_mediaPermissionPromptRunsPreviewForTesting { false };
#endif
    bool m_isPromptingForDisplayCapture { false };
    bool m_hasGrantedDisplayCapture { false };
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    const std::unique_ptr<MediaKeySystemPermissionRequestManagerProxy> m_mediaKeySystemPermissionRequestManager;
#endif

    bool m_viewWasEverInWindow { false };
#if PLATFORM(MACCATALYST)
    bool m_isListeningForUserFacingStateChangeNotification { false };
#endif
    bool m_allowsMediaDocumentInlinePlayback { false };

    bool m_initialCapitalizationEnabled { false };
    std::optional<double> m_cpuLimit;
    const Ref<WebBackForwardListWrapper> m_backForwardList;

    bool m_maintainsInactiveSelection { false };

    bool m_waitsForPaintAfterViewDidMoveToWindow { false };
    bool m_shouldSkipWaitingForPaintAfterNextViewDidMoveToWindow { false };

    String m_toolTip;

    Function<void(const WebCore::Cursor&)> m_cursorDidChangeCallbackForTesting;
#if PLATFORM(MAC)
    Function<void(const WebCore::DictionaryPopupInfo&)> m_didPerformDictionaryLookupCallbackForTesting;
#endif

    bool m_isEditable { false };

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    MonotonicTime m_lastAccessibilityFrameGeometryUpdate;
    RefPtr<RunLoop::DispatchTimer> m_pendingAccessibilityFrameGeometryUpdateTimer;
#endif

    double m_textZoomFactor { 1 };
    double m_pageZoomFactor { 1 };
    double m_pageScaleFactor { 1 };

    double m_pluginZoomFactor { 1 };

    std::optional<double> m_pluginMinZoomFactor;
    std::optional<double> m_pluginMaxZoomFactor;

    double m_pluginScaleFactor { 1 };

    double m_viewScaleFactor { 1 };
    float m_intrinsicDeviceScaleFactor { 1 };
    std::optional<float> m_customDeviceScaleFactor;

#if PLATFORM(MAC)
    bool m_didScheduleSetObscuredContentInsetsDispatch { false };
    bool m_automaticallyAdjustsContentInsets { false };
#endif
    bool m_hasPendingUnderPageBackgroundColorOverrideToDispatch { false };

    bool m_useFixedLayout { false };

    bool m_alwaysShowsHorizontalScroller { false };
    bool m_alwaysShowsVerticalScroller { false };

    bool m_suppressScrollbarAnimations { false };
    std::optional<WebCore::ScrollbarStyle> m_scrollbarStyleOverride;

    WebCore::PaginationMode m_paginationMode { };
    bool m_paginationBehavesLikeColumns { false };
    double m_pageLength { 0 };
    double m_gapBetweenPages { 0 };

    std::optional<WebCore::FrameIdentifier> m_printingFrameID;

    // Whether WebPageProxy::close() has been called on this page.
    bool m_isClosed { false };

    // Whether it can run modal child web pages.
    bool m_canRunModal { false };

    bool m_isPerformingDOMPrintOperation { false };
#if PLATFORM(COCOA)
    bool m_alwaysUsePrintProcessForRemoteSnapshottingForTesting { false };
#endif

    bool m_hasUpdatedRenderingAfterDidCommitLoad { true };

    bool m_hasActiveAnimatedScroll { false };
    bool m_registeredForFullSpeedUpdates { false };

#if ENABLE(MODEL_PROCESS)
    bool m_hasModelElementForMainFrameProcess { false };
#endif

    bool m_shouldSuppressAppLinksInNextNavigationPolicyDecision { false };

#if HAVE(APP_SSO)
    bool m_shouldSuppressSOAuthorizationInNextNavigationPolicyDecision { false };
#endif

    const std::unique_ptr<WebWheelEventCoalescer> m_wheelEventCoalescer;

    std::optional<WebCore::PlatformDisplayID> m_displayID;

    enum class EventPreventionState : uint8_t { None, Waiting, Prevented, Allowed };

#if ENABLE(CONTEXT_MENU_EVENT)
    EventPreventionState m_contextMenuPreventionState { EventPreventionState::None };
    Vector<CompletionHandler<void(bool)>> m_contextMenuCallbacks;
#endif

    uint64_t m_handlingPreventableTouchStartCount { 0 };
    uint64_t m_handlingPreventableTouchEndCount { 0 };
    EventPreventionState m_touchMovePreventionState { EventPreventionState::None };

    RefPtr<WebDateTimePicker> m_dateTimePicker;
#if PLATFORM(COCOA) || PLATFORM(GTK)
    RefPtr<WebCore::ValidationBubble> m_validationBubble;
#endif

    bool m_areActiveDOMObjectsAndAnimationsSuspended { false };
    bool m_addsVisitedLinks { true };

    bool m_controlledByAutomation { false };
    bool m_resourceCachingDisabledByAutomation { false };

    unsigned m_inspectorFrontendCount { 0 };

#if PLATFORM(COCOA)
    bool m_isSmartInsertDeleteEnabled { false };
#endif

    unsigned m_pendingLearnOrIgnoreWordMessageCount { 0 };

    bool m_mainFrameHasCustomContentProvider { false };
    bool m_didFinishLoadingDataForCustomContentProvider { false };

#if ENABLE(DRAG_SUPPORT)
    // Current drag destination details are delivered as an asynchronous response,
    // so we preserve them to be used when the next dragging delegate call is made.
    std::optional<WebCore::DragOperation> m_currentDragOperation;
    bool m_currentDragIsOverFileInput { false };
    unsigned m_currentDragNumberOfFilesToBeAccepted { 0 };
    std::optional<WebCore::FrameIdentifier> m_dragSourceFrameID;
    // The process that named m_dragSourceFrameID.
    WeakPtr<WebProcessProxy> m_dragSourceProcess;
    OptionSet<WebCore::DragOperation> m_dragSourceOperationMask;
#endif

    bool m_mainFrameHasHorizontalScrollbar { false };
    bool m_mainFrameHasVerticalScrollbar { false };

    // Whether horizontal wheel events can be handled directly for swiping purposes.
    bool m_canShortCircuitHorizontalWheelEventsForMainFrameProcess { true };
    bool m_canShortCircuitHorizontalWheelEvents { true };

    bool m_shouldUseImplicitRubberBandControl { false };
        
    bool m_enableVerticalRubberBanding { true };
    bool m_enableHorizontalRubberBanding { true };

    bool m_backgroundExtendsBeyondPage { true };

    bool m_shouldRecordNavigationSnapshots { false };
    bool m_isShowingNavigationGestureSnapshot { false };

    bool m_mainFramePluginHandlesPageScaleGesture { false };
    bool m_shouldReloadDueToCrashWhenVisible { false };

    unsigned m_pageCount { 0 };

    uint64_t m_renderTreeSize { 0 };
    uint64_t m_sessionRestorationRenderTreeSize { 0 };
    bool m_hitRenderTreeSizeThreshold { false };

    bool m_suppressVisibilityUpdates { false };
    bool m_autoSizingShouldExpandToViewHeight { false };

    float m_mediaVolume { 1 };
    bool m_mayStartMediaWhenInWindow { true };
    bool m_mediaPlaybackIsSuspended { false };
    bool m_mediaCaptureEnabled { true };
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    bool m_isProcessingIsConnectedToHardwareConsoleDidChangeNotification { false };
    bool m_captureWasMutedDueToDisconnectedHardwareConsole { false };
#endif

    bool m_waitingForDidUpdateActivityState { false };

    bool m_shouldScaleViewToFitDocument { false };
    bool m_shouldSuppressNextAutomaticNavigationSnapshot { false };
    bool m_madeViewBlankDueToLackOfRenderingUpdate { false };

#if PLATFORM(COCOA)
    const std::unique_ptr<WebCore::RunLoopObserver> m_activityStateChangeDispatcher;

    std::unique_ptr<RemoteLayerTreeScrollingPerformanceData> m_scrollingPerformanceData;
    bool m_scrollPerformanceDataCollectionEnabled { false };

    bool m_hasScheduledActivityStateUpdate { false };
    Vector<CompletionHandler<void()>> m_activityStateUpdateCallbacks;
#endif
#if PLATFORM(MAC)
    std::unique_ptr<ViewWindowCoordinates> m_viewWindowCoordinates;
#endif
#if HAVE(APPKIT_GESTURES_SUPPORT)
    std::optional<WebCore::IntRect> m_hoverActivatedByClickBounds;
#endif

    std::optional<WebCore::ScrollbarOverlayStyle> m_scrollbarOverlayStyle;

    ActivityStateChangeID m_currentActivityStateChangeID { };

    bool m_activityStateChangeWantsSynchronousReply { false };
    Vector<CompletionHandler<void()>> m_nextActivityStateChangeCallbacks;

    // Assume animations are allowed to play by default. If this is not the case, we will be notified by the web process.
    bool m_allowsAnyAnimationToPlay { true };
#if ENABLE(ACCESSIBILITY_ANIMATION_CONTROL)
    std::optional<bool> m_imageAnimationEnabledOverride;
#endif

    // To make sure capture indicators are visible long enough, m_reportedMediaCaptureState is the same as m_mediaState except that we might delay a bit transition from capturing to not-capturing.
    static constexpr Seconds DefaultMediaCaptureReportingDelay { 3_s };
    Seconds m_mediaCaptureReportingDelay { DefaultMediaCaptureReportingDelay };

    // How long geolocationUsageState() stays Recent after the page stops using geolocation.
    static constexpr Seconds DefaultGeolocationUsageRecentInterval { 1_min };
    Seconds m_geolocationUsageRecentInterval { DefaultGeolocationUsageRecentInterval };
    GeolocationUsageState m_geolocationUsageState { GeolocationUsageState::None };

    WebCore::IntDegrees m_orientationForMediaCapture { 0 };

    bool m_hasFocusedElementWithUserInteraction { false };

#if HAVE(TOUCH_BAR)
    bool m_isTouchBarUpdateSuppressedForHiddenContentEditable { false };
    bool m_isNeverRichlyEditableForTouchBar { false };
#endif

#if ENABLE(META_VIEWPORT)
    bool m_forceAlwaysUserScalable { false };
    double m_viewportConfigurationLayoutSizeScaleFactorFromClient { 1 };
    double m_viewportConfigurationMinimumEffectiveDeviceWidth { 0 };
#endif

#if PLATFORM(IOS_FAMILY)
    Function<bool()> m_deviceOrientationUserPermissionHandlerForTesting;
    bool m_waitingForPostLayoutEditorStateUpdateAfterFocusingElement { false };
    bool m_lastObservedStateWasBackground { false };
    HashSet<String> m_performActionOnElementAuthTokens;
#endif

#if ENABLE(POINTER_LOCK)
    bool m_isPointerLockPending { false };
    bool m_isPointerLocked { false };
    RefPtr<WebProcessProxy> m_webContentPointerLockProcess;
#endif

    bool m_openedByDOM { false };
    bool m_hasCommittedAnyProvisionalLoads { false };
    bool m_preferFasterClickOverDoubleTap { false };
    bool m_alwaysUseRelatedPageProcess { false };

    HashMap<String, Ref<WebURLSchemeHandler>> m_urlSchemeHandlersByScheme;

#if ENABLE(ATTACHMENT_ELEMENT)
    using IdentifierToAttachmentMap = HashMap<String, Ref<API::Attachment>>;
    IdentifierToAttachmentMap m_attachmentIdentifierToAttachmentMap;
#endif

    const UniqueRef<WebPageInspectorController> m_inspectorController;
#if ENABLE(REMOTE_INSPECTOR)
    RefPtr<WebPageDebuggable> m_inspectorDebuggable;
#endif

    std::optional<SpellDocumentTag> m_spellDocumentTag;

    HashSet<String> m_previouslyVisitedPaths;

    unsigned m_recentCrashCount { 0 };

    bool m_needsFontAttributes { false };
    HashMap<WebCore::RegistrableDomain, HashSet<WebCore::RegistrableDomain>> m_domainsWithPageLevelStorageAccess;
    bool m_mayHaveUniversalFileReadSandboxExtension { false };
    bool m_isServiceWorkerPage { false };

    RefPtr<ProvisionalPageProxy> m_provisionalPage;

    TextManipulationItemCallback m_textManipulationItemCallback;

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
    LayerHostingContextID m_contextIDForVisibilityPropagationInWebProcess { 0 };
#endif
#if HAVE(VISIBILITY_PROPAGATION_VIEW) && ENABLE(GPU_PROCESS)
    LayerHostingContextID m_contextIDForVisibilityPropagationInGPUProcess { 0 };
#endif
#if ENABLE(MODEL_PROCESS)
    LayerHostingContextID m_contextIDForVisibilityPropagationInModelProcess { 0 };
#endif

    WeakHashSet<WebViewDidMoveToWindowObserver> m_webViewDidMoveToWindowObservers;

    const RefPtr<Logger> m_logger;

    RefPtr<SpeechRecognitionPermissionManager> m_speechRecognitionPermissionManager;

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    RefPtr<RemoteMediaSessionCoordinatorProxy> m_mediaSessionCoordinatorProxy;
#endif

    bool m_sessionStateWasRestoredByAPIRequest { false };
    bool m_isQuotaIncreaseDenied { false };
    bool m_isLayerTreeFrozenDueToSwipeAnimation { false };
    
    String m_overriddenMediaType;

    Vector<String> m_corsDisablingPatterns;

    struct InjectedBundleMessage {
        String messageName;
        RefPtr<API::Object> messageBody;
    };
    Vector<InjectedBundleMessage> m_pendingInjectedBundleMessages;
        
#if PLATFORM(IOS_FAMILY) && ENABLE(DEVICE_ORIENTATION)
    RefPtr<WebDeviceOrientationUpdateProviderProxy> m_webDeviceOrientationUpdateProviderProxy;
#endif

    RefPtr<WebScreenOrientationManagerProxy> m_screenOrientationManager;

#if ENABLE(APP_BOUND_DOMAINS)
    std::optional<NavigatingToAppBoundDomain> m_isNavigatingToAppBoundDomain;
    std::optional<NavigatingToAppBoundDomain> m_isTopFrameNavigatingToAppBoundDomain;
    bool m_ignoresAppBoundDomains { false };
    bool m_limitsNavigationsToAppBoundDomains { false };
#endif

    bool m_userScriptsNotified { false };
    bool m_hasExecutedAppBoundBehaviorBeforeNavigation { false };
    bool m_canUseCredentialStorage { true };
    bool m_shouldDispatchFakeMouseMoveEvents { true };

    size_t m_suspendMediaPlaybackCounter { 0 };

    size_t m_deferredMouseEvents { 0 };
#if ENABLE(MAC_GESTURE_EVENTS)
    size_t m_deferredGestureEvents { 0 };
#endif

    bool m_lastNavigationWasAppInitiated { true };
    bool m_isRunningModalJavaScriptDialog { false };
    struct QueuedModalDialog {
        WeakPtr<WebFrameProxy> frame;
        Function<void(DialogDisposition)> show;
    };
    Deque<QueuedModalDialog> m_queuedModalDialogs;
    bool m_isSuspended { false };

#if HAVE(SAFE_BROWSING)
    bool m_isSafeBrowsingCheckInProgress { false };
    std::optional<WebCore::NavigationIdentifier> m_safeBrowsingWarningShownForNavigation;
    std::optional<WebCore::NavigationIdentifier> m_committedMainFrameNavigationID;
#endif
    bool m_isLockdownModeExplicitlySet { false };
    bool m_appliedForceLockdownMode { false };

    bool m_needsScrollGeometryUpdates { false };

    unsigned m_textExtractionCount { 0 };

    bool m_usingOverrideHardwareConcurrency { false };

#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    const RefPtr<ListDataObserver> m_linkDecorationFilteringDataUpdateObserver;
    RefPtr<ListDataObserver> m_documentURLMutationDataUpdateObserver;
    const RefPtr<ListDataObserver> m_allowedQueryParametersUpdateObserver;
    bool m_needsInitialLinkDecorationFilteringData { true };
    bool m_isDocumentURLMutationEnabled { false };
    bool m_shouldUpdateAllowedQueryParametersForAdvancedPrivacyProtections { false };
    OptionSet<WebCore::AdvancedPrivacyProtections> m_advancedPrivacyProtectionsPolicies;
#endif

#if ENABLE(APP_HIGHLIGHTS)
    const RetainPtr<SYNotesActivationObserver> m_appHighlightsObserver;
#endif

#if ENABLE(IMAGE_ANALYSIS) && PLATFORM(MAC)
    RetainPtr<WKQuickLookPreviewController> m_quickLookPreviewController;
#endif

#if ENABLE(NETWORK_ISSUE_REPORTING)
    std::unique_ptr<NetworkIssueReporter> m_networkIssueReporter;
#endif

    RefPtr<WebPageProxy> m_pageToCloneSessionStorageFrom;
    Ref<BrowsingContextGroup> m_browsingContextGroup;
    const std::optional<WebCore::FrameIdentifier> m_openerFrameIdentifier;

#if ENABLE(CONTEXT_MENUS)
    bool m_waitingForContextMenuToShow { false };
#endif

    RefPtr<API::WebsitePolicies> m_mainFrameWebsitePolicies;

#if HAVE(SPATIAL_TRACKING_LABEL)
    String m_defaultSpatialTrackingLabel;
#endif

    WeakHashSet<WebCore::NowPlayingMetadataObserver> m_nowPlayingMetadataObservers;
    RefPtr<WebCore::NowPlayingMetadataObserver> m_nowPlayingMetadataObserverForTesting;

#if ENABLE(WRITING_TOOLS)
    bool m_isWritingToolsActive { false };
    RefPtr<WebFrameProxy> m_writingToolsSessionFrame;
#endif

#if ENABLE(GAMEPAD)
#if PLATFORM(VISION)
    bool m_gamepadsConnected { false };
#endif
#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    bool m_immersive { false };
    RefPtr<API::FrameInfo> m_allowedImmersiveElementFrameInfo;
    RefPtr<API::FrameInfo> m_presentedImmersiveElementFrameInfo;
#endif

#if HAVE(AUDIT_TOKEN)
    std::optional<audit_token_t> m_presentingApplicationAuditToken;
#endif

    const Ref<AboutSchemeHandler> m_aboutSchemeHandler;
    RefPtr<WebPageProxyTesting> m_pageForTesting;

    bool m_hasNetworkRequestsInProgress { false };

    HashSet<CheckedRef<WebProcessProxy>> m_unresponsiveProcesses;

    HashMap<WebCore::FrameIdentifier, RefPtr<PendingPostMessages>> m_pendingPostMessages;

} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refWebPageProxy, derefWebPageProxy);

using WeakPtrWebPageProxy = WeakPtr<WebPageProxy>;

} // namespace WebKit

namespace WebKit::CxxInteropSupport {

// FIXME: Remove this once Swift 6.4 is no longer supported. Swift code built with it uses this, since it doesn't find WeakPtr's constructors here.
inline WeakPtrWebPageProxy makeWeakPtr(WebPageProxy* page)
{
    return page;
}

} // namespace WebKit::CxxInteropSupport

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refWebPageProxy(WebKit::WebPageProxy* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefWebPageProxy(WebKit::WebPageProxy* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebPageProxy)
    static bool isType(const API::Object& object) { return object.type() == API::Object::Type::Page; }
SPECIALIZE_TYPE_TRAITS_END()
