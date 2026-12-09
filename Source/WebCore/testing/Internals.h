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

#pragma once

#include "AV1Utilities.h"
#include "ActivityState.h"
#include "CSSComputedStyleDeclaration.h"
#include "ContextDestructionObserver.h"
#include "Cookie.h"
#include "EpochTimeStamp.h"
#include "EventTrackingRegions.h"
#include "ExceptionOr.h"
#include "FrameConsoleClient.h"
#include "GCPersistent.h"
#include "HEVCUtilities.h"
#include "IDLTypes.h"
#include "ImageBufferResourceLimits.h"
#include "NowPlayingInfo.h"
#include "OrientationNotifier.h"
#include "RealtimeMediaSource.h"
#include "RenderingMode.h"
#include "ResourceMonitorChecker.h"
#include "SleepDisabler.h"
#include "StyleGradientImage.h"
#include "TextIndicator.h"
#include "VP9Utilities.h"
#include <JavaScriptCore/Forward.h>
#include <wtf/CheckedRef.h>
#include <wtf/TZoneMalloc.h>

#if ENABLE(VIDEO)
#include "MediaElementSession.h"
#include "MediaUniqueIdentifier.h"
#endif

#if USE(AUDIO_SESSION)
#include "AudioSession.h"
#endif

#if ENABLE(DATA_DETECTION)
OBJC_CLASS DDScannerResult;
#endif

OBJC_CLASS VKCImageAnalysis;

namespace WebCore {

class AccessibilityObject;
class AbstractRange;
class AnimationTimeline;
class AudioContext;
class AudioTrack;
class BaseAudioContext;
class Blob;
class CacheStorageConnection;
class CachedResource;
class CaptionUserPreferencesTestingModeToken;
class DOMPointReadOnly;
class DOMRect;
class DOMRectList;
class DOMRectReadOnly;
class DOMURL;
class DOMWindow;
class Document;
class Element;
class EventListener;
class ExtendableEvent;
class FetchRequest;
class FetchResponse;
class FileSystemHandle;
class File;
class HTMLAnchorElement;
class HTMLAttachmentElement;
class HTMLCanvasElement;
class HTMLImageElement;
class HTMLInputElement;
class HTMLLinkElement;
class HTMLMediaElement;
class HTMLPictureElement;
class HTMLSelectElement;
class HTMLVideoElement;
class ImageData;
class InspectorStubFrontend;
class EventTargetForTesting;
class GCTestEventTarget;
class GCTestObject;
class InternalSettings;
class InternalsMapLike;
class InternalsSetLike;
class LocalFrame;
class Location;
class MallocStatistics;
class MediaControlsHost;
class MediaSessionManagerInterface;
class MediaStream;
class MediaStreamTrack;
class MemoryInfo;
class MessagePort;
class MockCDMFactory;
class MockCaptionDisplaySettingsClientCallback;
class MockContentFilterSettings;
class MockMediaDeviceRouteController;
class MockPageOverlay;
class MockPaymentCoordinator;
class NodeList;
class Page;
class PushSubscription;
class RTCDtlsTransport;
class RTCPeerConnection;
class ReadableStream;
class Range;
class RenderedDocumentMarker;
class SVGSVGElement;
class ScrollTimeline;
class ScrollableArea;
class SerializedScriptValue;
class ServiceWorker;
class SharedBuffer;
class SourceBuffer;
class SpeechSynthesisUtterance;
class StaticRange;
class StringCallback;
class StyleSheet;
class TextIterator;
class TextTrack;
class TimeRanges;
class TypeConversions;
class ViewTransition;
class VoidCallback;
class WebAnimation;
class WebGLRenderingContext;
class WebGLRenderingContextBase;
class WindowProxy;
class WritableStream;
class XMLHttpRequest;

struct VideoConfiguration;

enum class DocumentMarkerType : uint32_t;
enum class IPAddressSpace : uint8_t;
enum class RequestedGPU : uint8_t;
enum class SimulatedWebGLContextEvent : uint8_t;

#if ENABLE(ENCRYPTED_MEDIA)
class MediaKeys;
class MediaKeySession;
#endif

#if ENABLE(VIDEO)
class TextTrackCueGeneric;
class VTTCue;
#endif

#if ENABLE(WEBXR)
class WebXRTest;
#endif

#if ENABLE(MEDIA_SESSION)
class MediaSession;
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
enum class CallToActionLabel : uint8_t;
#endif
struct MediaSessionActionDetails;
#if ENABLE(MEDIA_SESSION_COORDINATOR)
class MediaSessionCoordinator;
class MockMediaSessionCoordinator;
#endif
#endif

#if ENABLE(MODEL_ELEMENT)
class HTMLModelElement;
#endif

#if ENABLE(MODEL_PROCESS)
struct ModelSceneGraphAsTextOptions;
#endif

#if ENABLE(SPEECH_SYNTHESIS)
class PlatformSpeechSynthesizerMock;
#endif

#if ENABLE(WEB_CODECS)
class ArtworkImageLoader;
class WebCodecsVideoFrame;
class WebCodecsVideoDecoder;
#endif

template<typename IDLType> class DOMPromiseDeferred;

struct MockPhoneNumberPossessionConfiguration;
struct MockWebAuthenticationConfiguration;

class Internals final
    : public RefCounted<Internals>
    , public ContextDestructionObserver
#if ENABLE(MEDIA_STREAM)
    , public CanMakeCheckedPtr<Internals>
    , public RealtimeMediaSourceObserver
    , private RealtimeMediaSource::AudioSampleObserver
    , private RealtimeMediaSource::VideoFrameObserver
#else
    , public CanMakeWeakPtr<Internals>
#endif
    {
    WTF_MAKE_TZONE_ALLOCATED(Internals);
#if ENABLE(MEDIA_STREAM)
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(Internals);
#endif
public:
    static Ref<Internals> create(Document&);
    virtual ~Internals();

    // ContextDestructionObserver.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    USING_CAN_MAKE_WEAKPTR(ContextDestructionObserver);

    static void resetToConsistentState(Page&);

    ExceptionOr<String> elementRenderTreeAsText(Element&);
    NODELETE bool hasPausedImageAnimations(Element&);
    NODELETE bool effectiveLangKnownToMatchDocumentElement(Element&);
    void markFrontBufferVolatile(Element&);

    bool isFullyActive(Document&);
    NODELETE bool isPaintingFrequently(Element&);
    void incrementFrequentPaintCounter(Element&);
    void purgeFrontBuffer(Element&);
    void purgeBackBuffer(Element&);

    String address(Node&);
    NODELETE bool nodeNeedsStyleRecalc(Node&);
    String styleChangeType(Node&);
    String description(JSC::JSValue);
    void log(const String&);

    bool isPreloaded(const String& url);
    bool isLoadingFromMemoryCache(const String& url);
    ExceptionOr<bool> frameNetworkingContextIsValid() const;
    String fetchResponseSource(FetchResponse&);
    String xhrResponseSource(XMLHttpRequest&);
    NODELETE bool isSharingStyleSheetContents(HTMLLinkElement&, HTMLLinkElement&);
    bool isStyleSheetLoadingSubresources(HTMLLinkElement&);
    enum class CachePolicy { UseProtocolCachePolicy, ReloadIgnoringCacheData, ReturnCacheDataElseLoad, ReturnCacheDataDontLoad };
    void setOverrideCachePolicy(CachePolicy);
    ExceptionOr<void> setCanShowModalDialogOverride(bool allow);
    enum class ResourceLoadPriority { ResourceLoadPriorityVeryLow, ResourceLoadPriorityLow, ResourceLoadPriorityMedium, ResourceLoadPriorityHigh, ResourceLoadPriorityVeryHigh };
    void setOverrideResourceLoadPriority(ResourceLoadPriority);
    void setStrictRawResourceValidationPolicyDisabled(bool);
    void setImmediateRendererDestructionEnabled(bool);
    std::optional<ResourceLoadPriority> getResourcePriority(const String& url);

    using FetchObject = Variant<Ref<FetchRequest>, Ref<FetchResponse>>;
    bool isFetchObjectContextStopped(const FetchObject&);

    void clearMemoryCache();
    void pruneMemoryCacheToSize(unsigned size);
    void destroyDecodedDataForAllImages();
    unsigned memoryCacheSize() const;

    unsigned imageFrameIndex(HTMLImageElement&);
    unsigned imageFrameCount(HTMLImageElement&);
    bool forceDecodeImageFrameAtIndex(HTMLImageElement&, unsigned index);
    float imageFrameDurationAtIndex(HTMLImageElement&, unsigned index);
    void setImageFrameDecodingDuration(HTMLImageElement&, float duration);
    void resetImageAnimation(HTMLImageElement&);
    bool isImageAnimating(HTMLImageElement&);
    void setImageAnimationEnabled(bool);
    void resumeImageAnimation(HTMLImageElement&);
    void pauseImageAnimation(HTMLImageElement&);
    NODELETE void setVideoAutoplayPreviewsEnabled(bool);
    NODELETE unsigned imagePendingDecodePromisesCountForTesting(HTMLImageElement&);
    void setClearDecoderAfterAsyncFrameRequestForTesting(HTMLImageElement&, bool enabled);
    unsigned imageDecodeCount(HTMLImageElement&);
    unsigned imageBlankDrawCount(HTMLImageElement&);
    AtomString imageLastDecodingOptions(HTMLImageElement&);
    unsigned imageCachedSubimageCreateCount(HTMLImageElement&);
    using BackgroundGradientCacheEntry = Style::GradientImage::CachedGradientForTesting;
    Vector<BackgroundGradientCacheEntry> backgroundGradientCache(Element&);
    unsigned remoteImagesCountForTesting() const;
    void setAsyncDecodingEnabledForTesting(HTMLImageElement&, bool enabled);
    NODELETE void setForceUpdateImageDataEnabledForTesting(HTMLImageElement&, bool enabled);
    void simulateImageDataReplacedForTesting(HTMLImageElement&);
    void setHasHDRContentForTesting(HTMLImageElement&);

#if ENABLE(WEB_CODECS)
    bool hasPendingActivity(const WebCodecsVideoDecoder&) const;
    bool is10bitsVideoFrame(const WebCodecsVideoFrame&) const;
#endif

    NODELETE void setGridMaxTracksLimit(unsigned);

    void clearBackForwardCache();
    unsigned backForwardCacheSize() const;
    NODELETE void preventDocumentFromEnteringBackForwardCache();

    void disableTileSizeUpdateDelay();

    void setSpeculativeTilingDelayDisabledForTesting(bool);

    CSSComputedStyleDeclaration& computedStyleIncludingVisitedInfo(Element&) const;

    float usedOutlineOffset(Element&);

    String computedAppleColorFilter(Element&);
#if ENABLE(ADAPTIVE_DARK_MODE)
    void setAXCustomColorModeElementQuirksForTesting(const String& forceFilterSelector, const String& preserveAuthoredColorsSelector);
#endif
    String usedBackgroundColor(Element&);
    ExceptionOr<void> setOverrideBackgroundColor(Element&, const String& colorValue);

    Node& ensureUserAgentShadowRoot(Element& host);
    Node* shadowRoot(Element& host);
    void scheduleDeferredMediaControlsBuild(Element& host);
    ExceptionOr<String> shadowRootType(const Node&) const;
    NODELETE const AtomString& userAgentPart(Element&);
    void setUserAgentPart(Element&, const AtomString&);

    // DOMTimers throttling testing.
    int timerNestingLevel();
    ExceptionOr<bool> isTimerThrottled(int timeoutId);
    ExceptionOr<bool> isTimerAligned(int timeoutId);
    String requestAnimationFrameThrottlingReasons() const;
    NODELETE double requestAnimationFrameInterval() const;
    bool scriptedAnimationsAreSuspended() const;
    NODELETE bool areTimersThrottled() const;
    double domTimerAlignmentInterval() const;
    double domTimerAlignmentIntervalIncreaseLimit() const;

    enum EventThrottlingBehavior { Responsive, Unresponsive };
    void setEventThrottlingBehaviorOverride(std::optional<EventThrottlingBehavior>);
    std::optional<EventThrottlingBehavior> eventThrottlingBehaviorOverride() const;

    // Spatial Navigation testing.
    ExceptionOr<unsigned> lastSpatialNavigationCandidateCount() const;

    // CSS Animation testing.
    NODELETE bool animationWithIdExists(const String&) const;
    unsigned numberOfActiveAnimations() const;
    ExceptionOr<bool> animationsAreSuspended() const;
    ExceptionOr<void> suspendAnimations() const;
    ExceptionOr<void> resumeAnimations() const;
    double animationsInterval() const;

    // Web Animations testing.
    struct AcceleratedAnimation {
        String property;
        double speed;
        bool isThreaded;
    };
    struct ScrollingNodeID {
        uint64_t nodeIdentifier;
        uint64_t processIdentifier;
    };
    Vector<AcceleratedAnimation> acceleratedAnimationsForElement(Element&);
    NODELETE uint64_t identifierForTimeline(AnimationTimeline&) const;
    ScrollingNodeID scrollingNodeIDForTimeline(AnimationTimeline&) const;
    unsigned numberOfAnimationTimelineInvalidations() const;
    double timeToNextAnimationTick(WebAnimation&) const;

    // For animations testing, we need a way to get at pseudo elements.
    ExceptionOr<Element*> pseudoElement(Element&, const String&);

    double preferredRenderingUpdateInterval();

    NODELETE Node& treeScopeRootNode(Node&);
    NODELETE Node* parentTreeScope(Node&);

    String visiblePlaceholder(Element&);
    String anchorPrefetchEagerness(Element&);
    void setCanShowPlaceholder(Element&, bool);

    Element* insertTextPlaceholder(int width, int height);
    void removeTextPlaceholder(Element&);

    void selectColorInColorChooser(HTMLInputElement&, const String& colorValue);
    ExceptionOr<Vector<AtomString>> formControlStateOfPreviousHistoryItem();
    ExceptionOr<void> setFormControlStateOfPreviousHistoryItem(const Vector<AtomString>&);

    ExceptionOr<Ref<DOMRect>> absoluteLineRectFromPoint(int x, int y);

    ExceptionOr<Ref<DOMRect>> absoluteCaretBounds();
    ExceptionOr<bool> isCaretVisible();
    ExceptionOr<bool> isCaretBlinkingSuspended();
    ExceptionOr<bool> isCaretBlinkingSuspended(Document&);

#if ENABLE(ACCESSIBILITY_NON_BLINKING_CURSOR)
    void setPrefersNonBlinkingCursor(bool);
#endif

    Ref<DOMRect> boundingBox(Element&);
    Ref<DOMRect> boundingBoxInRootViewCoordinates(Element&);
    Ref<DOMRect> boundingBoxInMainFrameViewCoordinates(Element&);

    ExceptionOr<Ref<DOMRectList>> inspectorHighlightRects();
    ExceptionOr<Ref<DOMRectList>> inspectorFrameHighlightRects();
    ExceptionOr<Ref<DOMRectList>> inspectorLocalRootHighlightRects();
    ExceptionOr<unsigned> inspectorGridOverlayCount();
    ExceptionOr<unsigned> inspectorFlexOverlayCount();
    ExceptionOr<unsigned> inspectorPaintRectCount();
    ExceptionOr<bool> inspectorDrawsRulerBars();
    ExceptionOr<void> paintInspectorOverlay();

    ExceptionOr<unsigned> markerCountForNode(Node&, const String&);
    ExceptionOr<Range*> markerRangeForNode(Node&, const String& markerType, unsigned index);
    ExceptionOr<String> markerDescriptionForNode(Node&, const String& markerType, unsigned index);
    ExceptionOr<String> dumpMarkerRects(const String& markerType);
    ExceptionOr<void> setMarkedTextMatchesAreHighlighted(bool);
    ExceptionOr<RefPtr<ImageData>> snapshotNode(Node&);

    void invalidateFontCache();

    ExceptionOr<void> setLowPowerModeEnabled(bool);
    ExceptionOr<void> setAggressiveThermalMitigationEnabled(bool);
    ExceptionOr<void> setOutsideViewportThrottlingEnabled(bool);

    ExceptionOr<void> setScrollViewPosition(int x, int y);
    ExceptionOr<void> unconstrainedScrollTo(Element&, double x, double y);
    ExceptionOr<void> scrollBySimulatingWheelEvent(Element&, double deltaX, double deltaY);

    ExceptionOr<Ref<DOMRect>> layoutViewportRect();
    ExceptionOr<Ref<DOMRect>> visualViewportRect();
    ExceptionOr<Ref<DOMRect>> windowClipRect();
    ExceptionOr<Ref<DOMRect>> exposedContentRect();

    ExceptionOr<void> setViewIsTransparent(bool);

    ExceptionOr<String> viewBaseBackgroundColor();
    ExceptionOr<void> setViewBaseBackgroundColor(const String& colorValue);
    ExceptionOr<void> setUnderPageBackgroundColorOverride(const String& colorValue);

    ExceptionOr<String> documentBackgroundColor();

    ExceptionOr<String> textScaleMetaMode() const;

    ExceptionOr<String> paintedCaretColor();

    ExceptionOr<bool> displayP3Available()
    {
#if ENABLE(PREDEFINED_COLOR_SPACE_DISPLAY_P3)
        return true;
#else
        return false;
#endif
    }

    ExceptionOr<void> setPagination(const String& mode, int gap, int pageLength);
    ExceptionOr<uint64_t> lineIndexAfterPageBreak(Element&);
    ExceptionOr<String> configurationForViewport(float devicePixelRatio, int deviceWidth, int deviceHeight, int availableWidth, int availableHeight);

    ExceptionOr<bool> wasLastChangeUserEdit(Element& textField);
    bool elementShouldAutoComplete(HTMLInputElement&);
    void setValueForUser(HTMLInputElement&, const String&);
    void setAutofilled(HTMLInputElement&, bool enabled);
    void setAutofilledAndViewable(HTMLInputElement&, bool enabled);
    void setAutofilledAndObscured(HTMLInputElement&, bool enabled);
    enum class AutoFillButtonType { None, Contacts, Credentials, StrongPassword, CreditCard, Loading };
    void setAutofillButtonType(HTMLInputElement&, AutoFillButtonType);
    NODELETE AutoFillButtonType autofillButtonType(const HTMLInputElement&);
    NODELETE AutoFillButtonType lastAutofillButtonType(const HTMLInputElement&);
    Vector<String> recentSearches(const HTMLInputElement&);
    ExceptionOr<void> scrollElementToRect(Element&, int x, int y, int w, int h);

    ExceptionOr<String> autofillFieldName(Element&);

    NODELETE void allowAutofillForCurrentWorld(JSC::JSGlobalObject&);

    ExceptionOr<void> invalidateControlTints();

    Range* rangeFromLocationAndLength(Element& scope, unsigned rangeLocation, unsigned rangeLength);
    unsigned locationFromRange(Element& scope, const Range&);
    unsigned lengthFromRange(Element& scope, const Range&);
    String rangeAsText(const Range&);
    String rangeAsTextUsingBackwardsTextIterator(const Range&);
    Range& subrange(Range&, unsigned rangeLocation, unsigned rangeLength);
    ExceptionOr<Range*> rangeForDictionaryLookupAtLocation(int x, int y);
    Range* rangeOfStringNearLocation(const Range&, const String&, unsigned);
    unsigned computeNodeIndexCount() const;

    struct TextIteratorState {
        String text;
        GCPersistent<Range> range;
    };
    Vector<TextIteratorState> statesOfTextIterator(const Range&);

    String textFragmentDirectiveForRange(const Range&);

    ExceptionOr<void> setDelegatesScrolling(bool enabled);
    ExceptionOr<bool> delegatesScrollingToNativeView();

    ExceptionOr<uint64_t> lastSpellCheckRequestSequence();
    ExceptionOr<uint64_t> lastSpellCheckProcessedSequence();
    void advanceToNextMisspelling();

    Vector<String> userPreferredLanguages() const;
    void setUserPreferredLanguages(const Vector<String>&);

    Vector<String> userPreferredAudioCharacteristics() const;
    void setUserPreferredAudioCharacteristic(const String&);

    void setMaxCanvasPixelMemory(unsigned);
    NODELETE void setMaxCanvasArea(unsigned);

    ExceptionOr<unsigned> wheelEventHandlerCount();
    ExceptionOr<unsigned> touchEventHandlerCount();
    ExceptionOr<unsigned> scrollableAreaWidth(Node&);

    ExceptionOr<Ref<DOMRectList>> touchEventRectsForEvent(const String&);
    ExceptionOr<Ref<DOMRectList>> passiveTouchEventListenerRects();

    ExceptionOr<NodeList*> nodesFromRect(Document&, int x, int y, unsigned topPadding, unsigned rightPadding, unsigned bottomPadding, unsigned leftPadding, bool ignoreClipping, bool allowUserAgentShadowContent, bool allowChildFrameContent) const;

    ExceptionOr<Node*> nodeFromPointIncludingChildFrames(Document&, int x, int y) const;

    String parserMetaData(JSC::JSValue = JSC::JSValue::JSUndefined);

    void updateEditorUINowIfScheduled();

    static bool sentenceRetroCorrectionEnabled()
    {
#if PLATFORM(MAC)
        return true;
#else
        return false;
#endif
    }
    bool hasSpellingMarker(int from, int length);
    bool hasGrammarMarker(int from, int length);
    unsigned appliedGrammarTextEffectCount() const;
    bool isAlternativeTextUIActive() const;
    bool hasAutocorrectedMarker(int from, int length);
    bool hasDictationAlternativesMarker(int from, int length);
    bool hasCorrectionIndicatorMarker(int from, int length);
#if ENABLE(WRITING_TOOLS)
    bool hasWritingToolsTextSuggestionMarker(int from, int length);
    bool writingToolsAvailable() const;
#endif
    bool hasTransparentContentMarker(int from, int length);
    bool hasDictationStreamingOpacityMarker(int from, int length);
    void setContinuousSpellCheckingEnabled(bool);
    void setAutomaticQuoteSubstitutionEnabled(bool);
    void setAutomaticLinkDetectionEnabled(bool);
    void setAutomaticDashSubstitutionEnabled(bool);
    void setAutomaticTextReplacementEnabled(bool);
    void setAutomaticSpellingCorrectionEnabled(bool);

    NODELETE bool isSpellcheckDisabledExceptTextReplacement(const HTMLInputElement&) const;

    ExceptionOr<void> setMarkerFor(const String& markerTypeString, int from, int length, const String&);

    void handleAcceptedCandidate(const String& candidate, unsigned location, unsigned length);
    void changeSelectionListType();
    void changeBackToReplacedString(const String& replacedString);

    bool isOverwriteModeEnabled();
    void toggleOverwriteModeEnabled();

    ExceptionOr<bool> testProcessIncomingSyncMessagesWhenWaitingForSyncReply();

    ExceptionOr<Range*> rangeOfString(const String&, Range*, const Vector<String>& findOptions);
    ExceptionOr<unsigned> countMatchesForText(const String&, const Vector<String>& findOptions, const String& markMatches);
    ExceptionOr<unsigned> countFindMatches(const String&, const Vector<String>& findOptions);
    NODELETE void setCachedFindMatchBufferLimitForTesting(unsigned maximumRunCount);
#if ENABLE(VIDEO)
    ExceptionOr<Vector<double>> findCueMatches(const String&, const Vector<String>& findOptions);
    void clearFindCaptionTracks();
#endif

    unsigned numberOfScrollableAreas();

    ExceptionOr<bool> isPageBoxVisible(int pageNumber);

    static constexpr ASCIILiteral internalsId = "internals"_s;

    InternalSettings* settings() const;
    NODELETE unsigned workerThreadCount() const;
    ExceptionOr<bool> areSVGAnimationsPaused() const;
    ExceptionOr<double> svgAnimationsInterval(SVGSVGElement&) const;
    // Some SVGSVGElements are not accessible via JavaScript (e.g. those in CSS `background: url(data:image/svg+xml;utf8,<svg>...)`, but we need access to them for testing.
    Vector<GCPersistent<SVGSVGElement>> allSVGSVGElements() const;

    enum {
        // Values need to be kept in sync with Internals.idl.
        LAYER_TREE_INCLUDES_VISIBLE_RECTS = 1,
        LAYER_TREE_INCLUDES_TILE_CACHES = 2,
        LAYER_TREE_INCLUDES_REPAINT_RECTS = 4,
        LAYER_TREE_INCLUDES_PAINTING_PHASES = 8,
        LAYER_TREE_INCLUDES_CONTENT_LAYERS = 16,
        LAYER_TREE_INCLUDES_ACCELERATES_DRAWING = 32,
        LAYER_TREE_INCLUDES_CLIPPING = 64,
        LAYER_TREE_INCLUDES_BACKING_STORE_ATTACHED = 128,
        LAYER_TREE_INCLUDES_ROOT_LAYER_PROPERTIES = 256,
        LAYER_TREE_INCLUDES_EVENT_REGION = 512,
        LAYER_TREE_INCLUDES_EXTENDED_COLOR = 1024,
        LAYER_TREE_INCLUDES_DEVICE_SCALE = 2048,
        LAYER_TREE_INCLUDES_ROOT_LAYERS = 4096,
    };
    ExceptionOr<String> layerTreeAsText(Document&, unsigned short flags) const;
    String viewTransitionOldCaptureState(Document&, const AtomString& name) const;
    unsigned viewTransitionCapturedElementCount(ViewTransition&) const;
    enum class LayerType { Primary, Backdrop, CanvasContents };
    ExceptionOr<uint64_t> layerIDForElement(Element&, LayerType);
    ExceptionOr<String> repaintRectsAsText() const;

    ExceptionOr<ScrollingNodeID> scrollingNodeIDForNode(Node*);

    enum {
        // Values need to be kept in sync with Internals.idl.
        PLATFORM_LAYER_TREE_DEBUG = 1,
        PLATFORM_LAYER_TREE_IGNORES_CHILDREN = 2,
        PLATFORM_LAYER_TREE_INCLUDE_MODELS = 4,
    };
    ExceptionOr<String> platformLayerTreeAsText(Element&, unsigned short flags) const;

    ExceptionOr<String> scrollbarOverlayStyle(Node*) const;
    ExceptionOr<bool> scrollbarUsingDarkAppearance(Node*) const;

    ExceptionOr<String> horizontalScrollbarState(Node*) const;
    ExceptionOr<String> verticalScrollbarState(Node*) const;

    ExceptionOr<uint64_t> horizontalScrollbarLayerID(Node*) const;
    ExceptionOr<uint64_t> verticalScrollbarLayerID(Node*) const;
    ExceptionOr<Ref<DOMRect>> horizontalScrollbarFrameRect(Node*) const;
    ExceptionOr<Ref<DOMRect>> verticalScrollbarFrameRect(Node*) const;
    ExceptionOr<Ref<DOMRect>> scrollCornerRect(Node*) const;

    ExceptionOr<String> scrollbarsControllerTypeForNode(Node*) const;

    ExceptionOr<String> scrollingStateTreeAsText() const;
    ExceptionOr<String> scrollingTreeAsText() const;
    ExceptionOr<bool> haveScrollingTree() const;
    ExceptionOr<String> synchronousScrollingReasons() const;
    ExceptionOr<Ref<DOMRectList>> nonFastScrollableRects() const;

    NODELETE double minimumShrinkToFitWidthWhenPreferringHorizontalScrolling() const;

    ExceptionOr<void> setElementUsesDisplayListDrawing(Element&, bool usesDisplayListDrawing);
    ExceptionOr<void> setElementTracksDisplayListReplay(Element&, bool isTrackingReplay);

    enum {
        // Values need to be kept in sync with Internals.idl.
        DISPLAY_LIST_INCLUDE_PLATFORM_OPERATIONS = 1,
        DISPLAY_LIST_INCLUDE_RESOURCE_IDENTIFIERS = 2,
    };
    ExceptionOr<String> displayListForElement(Element&, unsigned short flags);
    ExceptionOr<String> replayDisplayListForElement(Element&, unsigned short flags);

    NODELETE void setForceUseGlyphDisplayListForTesting(bool enabled);
    ExceptionOr<String> cachedGlyphDisplayListsForTextNode(Node&, unsigned short flags);
    void clearGlyphDisplayListCacheForTesting();

    ExceptionOr<void> garbageCollectDocumentResources() const;

    bool isUnderMemoryWarning();
    bool isUnderMemoryPressure();

    void beginSimulatedMemoryWarning();
    void endSimulatedMemoryWarning();
    void beginSimulatedMemoryPressure();
    void endSimulatedMemoryPressure();

    ExceptionOr<void> insertAuthorCSS(const String&) const;
    ExceptionOr<void> insertUserCSS(const String&) const;

    NODELETE unsigned numberOfIDBTransactions() const;

    NODELETE unsigned numberOfLiveNodes() const;
    NODELETE unsigned numberOfLiveDocuments() const;
    NODELETE unsigned referencingNodeCount(const Document&) const;
    ExceptionOr<void> executeOpportunisticallyScheduledTasks() const;
    ExceptionOr<void> releaseMemoryNow() const;

#if ENABLE(WEB_AUDIO)
    // BaseAudioContext lifetime testing.
    NODELETE static uint64_t baseAudioContextIdentifier(const BaseAudioContext&);
    static bool isBaseAudioContextAlive(uint64_t contextID);
    static bool hasAudioWorkletGlobalScope(const Document&);

    Vector<float> waveShaperProcessCurveWithData(Vector<float> source, Vector<float> curve);

#endif

    NODELETE unsigned numberOfIntersectionObservers(const Document&) const;

    NODELETE unsigned numberOfResizeObservers(const Document&) const;

    String documentIdentifier(const Document&) const;
    ExceptionOr<bool> isDocumentAlive(const String& documentIdentifier) const;
    String documentPolicyRecord(const Document&) const;
    void networkDocumentRecord(const Document&, DOMPromiseDeferred<IDLNullable<IDLDOMString>>&&);

    NODELETE uint64_t messagePortIdentifier(const MessagePort&) const;
    bool isMessagePortAlive(uint64_t messagePortIdentifier) const;

    uint64_t storageAreaMapCount() const;

    uint64_t elementIdentifier(Element&) const;
    NODELETE bool isElementAlive(uint64_t elementIdentifier) const;

    NODELETE uint64_t pageIdentifier(const Document&) const;

    NODELETE bool isAnyWorkletGlobalScopeAlive() const;

    String serviceWorkerClientInternalIdentifier(const Document&) const;

    RefPtr<WindowProxy> openDummyInspectorFrontend(const String& url);
    void closeDummyInspectorFrontend();
    ExceptionOr<void> setInspectorIsUnderTest(bool);

    String counterValue(Element&);

    int pageNumber(Element&, float pageWidth = 800, float pageHeight = 600);
    Vector<String> shortcutIconURLs() const;

    int numberOfPages(float pageWidthInPixels = 800, float pageHeightInPixels = 600);
    ExceptionOr<String> pageProperty(const String& propertyName, int pageNumber) const;
    ExceptionOr<String> pageSizeAndMarginsInPixels(int pageNumber, int width, int height, int marginTop, int marginRight, int marginBottom, int marginLeft) const;

    ExceptionOr<float> pageScaleFactor() const;
    ExceptionOr<void> setPageZoomFactor(float);
    ExceptionOr<void> setTextZoomFactor(float);

    ExceptionOr<void> setUseFixedLayout(bool);
    ExceptionOr<void> setFixedLayoutSize(int width, int height);
    ExceptionOr<void> setVisualUpdatesAllowed(bool);
    ExceptionOr<void> setViewExposedRect(float left, float top, float width, float height);
    void setPrinting(int width, int height);

    void setHeaderHeight(float);
    void setFooterHeight(float);

    float obscuredContentInsetTop();
    ExceptionOr<void> setSoftwareKeyboardHeight(float);

    struct FullscreenInsets {
        float top { 0 };
        float left { 0 };
        float bottom { 0 };
        float right { 0 };
    };
    void setFullscreenInsets(FullscreenInsets);
    ExceptionOr<void> setFullscreenAutoHideDuration(double);

    enum ContentsFormat {
        RGBA8,
#if ENABLE(PIXEL_FORMAT_RGB10)
        RGBA10,
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        RGBA16F,
#endif
    };
    void setScreenContentsFormatsForTesting(const Vector<Internals::ContentsFormat>&);

#if ENABLE(VIDEO)
    NODELETE bool isChangingPresentationMode(HTMLVideoElement&) const;
#endif

#if ENABLE(VIDEO_PRESENTATION_MODE)
    void setMockVideoPresentationModeEnabled(bool);
#endif

    NODELETE void setCanvasNoiseInjectionSalt(HTMLCanvasElement&, unsigned long long salt);
    NODELETE bool doesCanvasHavePendingCanvasNoiseInjection(HTMLCanvasElement&) const;

    void registerURLSchemeAsBypassingContentSecurityPolicy(const String& scheme);
    void removeURLSchemeRegisteredAsBypassingContentSecurityPolicy(const String& scheme);

    void registerDefaultPortForProtocol(unsigned short port, const String& protocol);

    Ref<MallocStatistics> mallocStatistics() const;
    NODELETE Ref<TypeConversions> typeConversions() const;
    Ref<MemoryInfo> memoryInfo() const;

    Vector<String> getReferencedFilePaths() const;

    ExceptionOr<void> startTrackingRepaints();
    ExceptionOr<void> stopTrackingRepaints();

    ExceptionOr<void> startTrackingLayerFlushes();
    ExceptionOr<unsigned> layerFlushCount();

    ExceptionOr<void> startTrackingStyleRecalcs();
    ExceptionOr<unsigned> styleRecalcCount();
    unsigned lastStyleUpdateSize() const;
    unsigned styleInvalidationTraversalCount() const;
    NODELETE void resetStyleInvalidationTraversalCount();

    ExceptionOr<void> startTrackingLayoutUpdates();
    ExceptionOr<unsigned> layoutUpdateCount();

    struct InlineLayoutInfo {
        uint64_t sequenceNumber { 0 };
        String range;
        bool isFromMaximumIntrinsicWidthLine { false };
        unsigned laidOutLineCount { 0 };
        unsigned reusedLineCount { 0 };
    };
    NODELETE void setInlineLayoutInfoCollectionEnabled(bool);
    ExceptionOr<InlineLayoutInfo> lastInlineLayoutInfo(Element&);

    ExceptionOr<void> startTrackingRenderLayerPositionUpdates();
    ExceptionOr<unsigned> renderLayerPositionUpdateCount();

    ExceptionOr<void> startTrackingCompositingUpdates();
    ExceptionOr<unsigned> compositingUpdateCount();

    ExceptionOr<void> startTrackingRenderingUpdates();
    ExceptionOr<unsigned> renderingUpdateCount();
    ExceptionOr<unsigned> sentFrameViewportInfoCount();
    ExceptionOr<unsigned> sentFrameGeometryCount();

    ExceptionOr<std::optional<double>> timeToNextRenderingUpdate();

    enum CompositingPolicy { Normal, Conservative };
    ExceptionOr<void> setCompositingPolicyOverride(std::optional<CompositingPolicy>);
    ExceptionOr<std::optional<CompositingPolicy>> compositingPolicyOverride() const;

    ExceptionOr<void> setAllowAnimationControlsOverride(bool);

    void updateLayoutAndStyleForAllFrames() const;
    ExceptionOr<void> updateLayoutIgnorePendingStylesheetsAndRunPostLayoutTasks(Node*);

    Ref<ArrayBuffer> serializeObject(const RefPtr<SerializedScriptValue>&) const;
    Ref<SerializedScriptValue> deserializeBuffer(ArrayBuffer&) const;

    bool isFromCurrentWorld(JSC::JSValue) const;
    JSC::JSValue evaluateInWorldIgnoringException(const String& name, const String& source);
    void clearWorldWrappers(const String& name);

    GCTestObject& createGCTestObject(const String& name);
    GCTestEventTarget& createGCTestEventTarget(const String& name);
    unsigned gcTestObjectLiveCount() const;
    unsigned gcTestEventTargetLiveCount() const;
    void pinGCTestObject(GCTestObject&);
    void unpinGCTestObjects();
    Vector<String> gcDOMPinnedObjects() const;
    String gcDebuggingHeapSnapshot() const;
    Vector<String> gcDOMPinnedCells() const;
    ExceptionOr<String> gcCellAddressOfDocument(const String& documentIdentifier) const;
    unsigned gcDOMReleasePinsBeforeVMDestructionCount() const;
    unsigned gcDOMRootedBufferCount() const;
    ExceptionOr<String> evaluateInIsolatedWorldWithGCTestObject(const String& worldName, GCTestObject&, const String& source);

    void setUsesOverlayScrollbars(bool);

    ExceptionOr<String> getCurrentCursorInfo();

    String markerTextForListItem(Element&);

    String toolTipFromElement(Element&) const;

    void forceAXObjectCacheUpdate() const;
    NODELETE void setAccessibilityAnnouncementTranslationTimeout(double seconds);
    NODELETE void setAccessibilityFormErrorSettleDelay(double seconds);
    bool isWatchingForAccessibilityFormErrors() const;
    unsigned liveRegionSnapshotBuildCount() const;
    void resetLiveRegionSnapshotBuildCount() const;
    NODELETE void setShouldMockParentSearchResultsForTesting(bool);
    NODELETE void setShouldMockChildFrameSearchResultsForTesting(bool);
    void forceReload(bool endToEnd);
    void reloadExpiredOnly();

    void enableFixedWidthAutoSizeMode(bool enabled, int width, int height);
    void enableSizeToContentAutoSizeMode(bool enabled, int width, int height);

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)
    void initializeMockCDM();
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    Ref<MockCDMFactory> registerMockCDM();
#endif

    NODELETE void enableMockMediaCapabilities();

#if ENABLE(SPEECH_SYNTHESIS)
    void simulateSpeechSynthesizerVoiceListChange();
    void enableMockSpeechSynthesizer();
    void enableMockSpeechSynthesizerForMediaElement(HTMLMediaElement&);
    NODELETE void setInitialVoiceListToEmpty();
    ExceptionOr<void> setSpeechUtteranceDuration(double);
    NODELETE unsigned minimumExpectedVoiceCount();
#endif

#if ENABLE(MEDIA_STREAM)
    void setShouldInterruptAudioOnPageVisibilityChange(bool);
#endif
#if ENABLE(MEDIA_RECORDER)
    NODELETE void setCustomPrivateRecorderCreator();
#endif

#if ENABLE(WEB_RTC)
    void emulateRTCPeerConnectionPlatformEvent(RTCPeerConnection&, const String& action);
    void useMockRTCPeerConnectionFactory(const String&);
    void setICECandidateFiltering(bool);
    void setEnumeratingAllNetworkInterfacesEnabled(bool);
    void stopPeerConnection(RTCPeerConnection&);
    void clearPeerConnectionFactory();
    void clearWebRTCCodecsConnection();
    void applyRotationForOutgoingVideoSources(RTCPeerConnection&);
    void setWebRTCH265Support(bool);
    void setWebRTCVP9Support(bool supportVP9Profile0, bool supportVP9Profile2);
    void disableWebRTCHardwareVP9();
    bool isSupportingVP9HardwareDecoder() const;
    void isVP9HardwareDecoderUsed(RTCPeerConnection&, DOMPromiseDeferred<IDLBoolean>&&);
    bool isSupportingAV1HardwareDecoder() const;

    NODELETE void setEnableWebRTCEncryption(bool);
    bool hasPeerConnectionEnabledServiceClass(const RTCPeerConnection&);
    String dtlsKeyExchangeGroup(const RTCDtlsTransport&);
#endif

    String getImageSourceURL(Element&);

    String blobInternalURL(const Blob&);
    void isBlobInternalURLRegistered(const String&, DOMPromiseDeferred<IDLBoolean>&&);

#if ENABLE(VIDEO)
    unsigned mediaElementCount();
    Vector<String> mediaResponseSources(HTMLMediaElement&);
    Vector<String> mediaResponseContentRanges(HTMLMediaElement&);
    NODELETE void simulateAudioInterruption(HTMLMediaElement&);
    ExceptionOr<bool> mediaElementHasCharacteristic(HTMLMediaElement&, const String&);
    void enterViewerMode(HTMLVideoElement&);
    NODELETE void setVideoInExternalPlayback(HTMLVideoElement&, bool);
    ExceptionOr<bool> mediaPlayerRenderingCanBeAccelerated(HTMLMediaElement&);

    NODELETE bool elementShouldBufferData(HTMLMediaElement&);
    String elementBufferingPolicy(HTMLMediaElement&);
    String elementPreferredBufferingPolicy(HTMLMediaElement&);
    void setMediaElementBufferingPolicy(HTMLMediaElement&, const String&);
    double privatePlayerVolume(const HTMLMediaElement&);
    bool privatePlayerMuted(const HTMLMediaElement&);
    double privatePlayerCurrentTime(HTMLMediaElement&);
    bool isMediaElementHidden(const HTMLMediaElement&);
    double elementEffectivePlaybackRate(const HTMLMediaElement&);

    ExceptionOr<void> setOverridePreferredDynamicRangeMode(HTMLMediaElement&, const String&);

    NODELETE void enableGStreamerHolePunching(HTMLVideoElement&);

    double effectiveDynamicRangeLimitValue(const HTMLMediaElement&);
#if ENABLE(FULLSCREEN_API)
    NODELETE bool isChildOfElementFullscreen(const HTMLMediaElement&) const;
#endif
#endif
    ExceptionOr<double> getContextEffectiveDynamicRangeLimitValue(const HTMLCanvasElement&);
    ExceptionOr<bool> isCanvasContextHDR(const HTMLCanvasElement&);

    ExceptionOr<void> setPageShouldSuppressHDR(bool);
    bool pageIsTakingSnapshotsForApplicationSuspension();

    ExceptionOr<void> setIsPlayingToBluetoothOverride(std::optional<bool>);

    bool isSelectPopupVisible(HTMLSelectElement&);
    NODELETE RefPtr<DOMPointReadOnly> lastSelectPopupLocation(const HTMLSelectElement&);

    ExceptionOr<String> captionsStyleSheetOverride();
    ExceptionOr<void> setCaptionsStyleSheetOverride(const String&);
    ExceptionOr<void> setPrimaryAudioTrackLanguageOverride(const String&);
    ExceptionOr<void> setPreferredAudioCharacteristicsForTesting(const Vector<String>&);
    ExceptionOr<void> setCaptionDisplayMode(const String&);
    String captionDisplayMode() const;
#if ENABLE(VIDEO)
    TextTrackCueGeneric* createGenericCue(double startTime, double endTime, const String& text);
    NODELETE ExceptionOr<String> textTrackBCP47Language(TextTrack&);
    Ref<TimeRanges> createTimeRanges(Float32Array& startTimes, Float32Array& endTimes);
    double closestTimeToTimeRanges(double time, TimeRanges&);

    void showCaptionDisplaySettingsPreviewForMediaElement(HTMLMediaElement&);
    void hideCaptionDisplaySettingsPreviewForMediaElement(HTMLMediaElement&);

    void setMockCaptionDisplaySettingsClientCallback(RefPtr<MockCaptionDisplaySettingsClientCallback>&&);
    NODELETE MockCaptionDisplaySettingsClientCallback* mockCaptionDisplaySettingsClientCallback() const;
    NODELETE RefPtr<MediaControlsHost> controlsHostForMediaElement(HTMLMediaElement&);
    void setProjectionViewportSizeForVideoElement(HTMLVideoElement&, double width, double height);
#endif

    ExceptionOr<Ref<DOMRect>> selectionBounds();
    ExceptionOr<StaticRange*> selectedRange();
    void setSelectionWithoutValidation(Node& baseNode, unsigned baseOffset, Node* extentNode, unsigned extentOffset);
    void setSelectionFromNone();

#if ENABLE(MEDIA_SOURCE)
    WEBCORE_TESTSUPPORT_EXPORT void initializeMockMediaSource();
    void setMaximumSourceBufferSize(SourceBuffer&, uint64_t, DOMPromiseDeferred<void>&&);
    using BufferedSamplesPromise = DOMPromiseDeferred<IDLSequence<IDLDOMString>>;
    void bufferedSamplesForTrackId(SourceBuffer&, const AtomString&, BufferedSamplesPromise&&);
    void enqueuedSamplesForTrackID(SourceBuffer&, const AtomString&, BufferedSamplesPromise&&);
    double minimumUpcomingPresentationTimeForTrackID(SourceBuffer&, const AtomString&);
    void setShouldGenerateTimestamps(SourceBuffer&, bool);
    void setMaximumQueueDepthForTrackID(SourceBuffer&, const AtomString&, size_t);
    size_t evictableSize(SourceBuffer&);
#endif

#if ENABLE(VIDEO)
    ExceptionOr<void> beginMediaSessionInterruption(const String&);
    void endMediaSessionInterruption(const String&);
    void applicationWillBecomeInactive();
    void applicationDidBecomeActive();
    void applicationWillEnterForeground(bool suspendedUnderLock) const;
    void applicationDidEnterBackground(bool suspendedUnderLock) const;
    ExceptionOr<void> setMediaSessionRestrictions(const String& mediaType, StringView restrictionsString);
    ExceptionOr<String> mediaSessionRestrictions(const String& mediaType) const;
    void setMediaElementRestrictions(HTMLMediaElement&, StringView restrictionsString);
    ExceptionOr<void> postRemoteControlCommand(const String&, float argument);
    ExceptionOr<void> postSystemRemoteControlCommand(const String&, float argument);
    void activeAudioRouteDidChange(bool shouldPause);
    void simulateActiveOutputDeviceChange();
    bool activeVideoRouteSupportsAirPlayVideo() const;
    NODELETE bool elementIsBlockingDisplaySleep(const HTMLMediaElement&) const;
    NODELETE bool isPlayerVisibleInViewport(const HTMLMediaElement&) const;
    bool isMediaElementIntersectingViewport(const HTMLMediaElement&) const;
    bool isPlayerMuted(const HTMLMediaElement&) const;
    bool isPlayerPaused(const HTMLMediaElement&) const;
    double effectiveRate(const HTMLMediaElement&) const;
    NODELETE void forceStereoDecoding(HTMLMediaElement&);
    void beginAudioSessionInterruption();
    void endAudioSessionInterruption();
    void clearAudioSessionInterruptionFlag();
    void suspendAllMediaBuffering();
    void suspendAllMediaPlayback();
    void resumeAllMediaPlayback();
    void setMediaElementGracePeriodForResumingPlaybackInBackground(const HTMLMediaElement&, double gracePeriodInSeconds);
#endif

#if ENABLE(WIRELESS_PLAYBACK_TARGET)
    void setMockMediaPlaybackTargetPickerEnabled(bool);
    ExceptionOr<void> setMockMediaPlaybackTargetPickerState(const String& deviceName, const String& deviceState);
    void mockMediaPlaybackTargetPickerDismissPopup();
    void mockMediaPlaybackTargetPickerRect(DOMPromiseDeferred<IDLInterface<DOMRect>>&&);
#endif

    bool isMonitoringWirelessRoutes() const;

#if ENABLE(WEB_AUDIO)
    void setAudioContextRestrictions(AudioContext&, StringView restrictionsString);
    NODELETE void useMockAudioDestinationCocoa();
#endif

    void simulateSystemSleep() const;
    void simulateSystemWake() const;

    unsigned inflightBeaconsCount() const;

    enum class PageOverlayType { View, Document };
    struct MockPageOverlayOptions {
        bool associateWithLocalRoot { false };
    };
    ExceptionOr<Ref<MockPageOverlay>> installMockPageOverlay(PageOverlayType, const MockPageOverlayOptions&);
    ExceptionOr<String> pageOverlayLayerTreeAsText(unsigned short flags) const;
    ExceptionOr<unsigned> pageOverlayCount() const;

    void setPageMuted(StringView);
    String pageMediaState();

    void setPageDefersLoading(bool);
    ExceptionOr<bool> pageDefersLoading();

    void grantUniversalAccess();
    void disableCORSForURL(const String&);

    RefPtr<File> createFile(const String&);
    void asyncCreateFile(const String&, DOMPromiseDeferred<IDLInterface<File>>&&);
    String createTemporaryFile(const String& name, const String& contents);

    String documentIPAddressSpace() const;
    void setDocumentIPAddressSpace(const String&);
    void setLoadSourceOriginOverride(const String&);

    void queueMicroTask(int);
    bool testPreloaderSettingViewport();

#if ENABLE(CONTENT_FILTERING)
    MockContentFilterSettings& mockContentFilterSettings();
#endif

    ExceptionOr<String> scrollSnapOffsets(Element&);
    ExceptionOr<bool> isScrollSnapInProgress(Element&);
    NODELETE void setPlatformMomentumScrollingPredictionEnabled(bool);

    ExceptionOr<String> pathStringWithShrinkWrappedRects(const Vector<double>& rectComponents, double radius);

#if ENABLE(VIDEO)
    void setMediaControlsMaximumRightContainerButtonCountOverride(HTMLMediaElement&, size_t);
    void setMediaControlsHidePlaybackRates(HTMLMediaElement&, bool);
#endif // ENABLE(VIDEO)

    float pageMediaVolume();
    void setPageMediaVolume(float);

#if ENABLE(NSREFRESHCONTROLLER_TESTING)
    void setPageHasRefreshControllerForTesting(bool);
#endif

    String userVisibleString(const DOMURL&);
    void setShowAllPlugins(bool);

    String resourceLoadStatisticsForURL(const DOMURL&);
    NODELETE void setTrackingPreventionEnabled(bool);
    bool isThirdPartyScriptOnStack() const;

    bool isReadableStreamDisturbed(ReadableStream&);
    void observeReadableStreamLifetime(ReadableStream&);
    unsigned observedLiveReadableStreamCount();
    JSC::JSValue cloneArrayBuffer(JSC::JSGlobalObject&, JSC::JSValue, JSC::JSValue, JSC::JSValue);

    String composedTreeAsText(Node&);
    String composedTreeAsTextFromNode(Node& root, Node& startNode);

    bool isProcessingUserGesture();
    double lastHandledUserGestureTimestamp();

    void withUserGesture(Ref<VoidCallback>&&);
    void withoutUserGesture(Ref<VoidCallback>&&);

    bool userIsInteracting();

    bool hasTransientActivation();

    bool consumeTransientActivation();

    NODELETE bool hasHistoryActionActivation();

    bool consumeHistoryActionUserActivation();

    enum class UserInterfaceLayoutDirection : uint8_t { LTR, RTL };
    void setUserInterfaceLayoutDirection(UserInterfaceLayoutDirection);

    bool userPrefersContrast() const;
    bool userPrefersReducedMotion() const;

    NODELETE void reportBacktrace();

    enum class BaseWritingDirection { Natural, Ltr, Rtl };
    void setBaseWritingDirection(BaseWritingDirection);

#if ENABLE(POINTER_LOCK)
    bool pageHasPendingPointerLock() const;
    bool pageHasPointerLock() const;
#endif

    Vector<String> accessKeyModifiers() const;

    void setQuickLookPassword(const String&);

    void setAsRunningUserScripts(Document&);

#if ENABLE(WEBGL)
    // The WebGL functions are static so that WorkerInternals can use them.
    static void simulateEventForWebGLContext(SimulatedWebGLContextEvent, WebGLRenderingContextBase&);
    NODELETE static RequestedGPU requestedGPU(WebGLRenderingContextBase&);
    // The largest drawing buffer width and height, including the limits of the compositor buffers.
    static Vector<int> webglMaxDrawingBufferSize(WebGLRenderingContextBase&);
    // The width and height of the allocated default framebuffer storage, or 0, 0 if it is not allocated.
    static Vector<int> webglDefaultFramebufferAllocatedSize(WebGLRenderingContextBase&);
#if ENABLE(VIDEO)
    enum class WebGLVideoUploadPath : uint8_t { Default, Software, Hardware };
    void setWebGLVideoUploadPath(WebGLRenderingContextBase&, WebGLVideoUploadPath);
    struct WebGLVideoUploadRecord {
        String path;
        String reason;
        String pixelFormat;
        uint64_t sequence { 0 };
    };
    std::optional<WebGLVideoUploadRecord> webglLastVideoUpload(WebGLRenderingContextBase&);
#endif
#endif

    void setPageVisibility(bool isVisible);
    void setPageIsFocused(bool);
    void setPageIsFocusedAndActive(bool);
    void setPageIsInWindow(bool);
    bool isPageActive() const;

#if ENABLE(MEDIA_STREAM)
    void stopObservingRealtimeMediaSource();

    void setMockAudioTrackChannelNumber(MediaStreamTrack&, unsigned short);
    void setCameraMediaStreamTrackOrientation(MediaStreamTrack&, int orientation);
    unsigned long trackAudioSampleCount() const { return m_trackAudioSampleCount; }
    unsigned long trackVideoSampleCount() const { return m_trackVideoSampleCount; }
    void observeMediaStreamTrack(MediaStreamTrack&);
    void mediaStreamTrackVideoFrameRotation(DOMPromiseDeferred<IDLShort>&&);
    void delayMediaStreamTrackSamples(MediaStreamTrack&, float);
    void setMediaStreamTrackMuted(MediaStreamTrack&, bool);
    void removeMediaStreamTrack(MediaStream&, MediaStreamTrack&);
    void simulateMediaStreamTrackCaptureSourceFailure(MediaStreamTrack&);
    void setMediaStreamTrackIdentifier(MediaStreamTrack&, String&& id);
    void setMediaStreamSourceInterrupted(MediaStreamTrack&, bool);
    NODELETE const String& mediaStreamTrackPersistentId(const MediaStreamTrack&);
    size_t audioCaptureSourceCount() const;
    NODELETE bool supportsMultiMicrophoneCaptureWithoutEchoCancellation() const;
    bool isMediaStreamSourceInterrupted(MediaStreamTrack&) const;
    NODELETE bool isMediaStreamSourceEnded(MediaStreamTrack&) const;
    NODELETE bool isMockRealtimeMediaSourceCenterEnabled();
    NODELETE bool shouldAudioTrackPlay(const AudioTrack&);
    void deleteAudioUnit();
#endif // ENABLE(MEDIA_STREAM)
#if ENABLE(WEB_RTC)
    String rtcNetworkInterfaceName() const;
#endif

    NODELETE bool isHardwareVP9DecoderExpected();

#if USE(AUDIO_SESSION)
    using AudioSessionCategory = WebCore::AudioSessionCategory;
    using AudioSessionMode = WebCore::AudioSessionMode;
    using RouteSharingPolicy = WebCore::RouteSharingPolicy;
#else
    enum class AudioSessionCategory : uint8_t {
        None,
        AmbientSound,
        SoloAmbientSound,
        MediaPlayback,
        RecordAudio,
        PlayAndRecord,
        AudioProcessing,
    };

    enum class AudioSessionMode : uint8_t {
        Default,
        VideoChat,
        MoviePlayback,
    };

    enum class RouteSharingPolicy : uint8_t {
        Default,
        LongFormAudio,
        Independent,
        LongFormVideo
    };
#endif

    NODELETE bool supportsAudioSession() const;
    AudioSessionCategory audioSessionCategory() const;
    void systemAudioSessionCategory(DOMPromiseDeferred<IDLEnumeration<AudioSessionCategory>>&&);
    void systemAudioSessionActivationCount(DOMPromiseDeferred<IDLUnsignedLongLong>&&);
    AudioSessionMode audioSessionMode() const;
    RouteSharingPolicy routeSharingPolicy() const;
#if ENABLE(VIDEO)
    NODELETE AudioSessionCategory categoryAtMostRecentPlayback(HTMLMediaElement&) const;
    AudioSessionMode modeAtMostRecentPlayback(HTMLMediaElement&) const;
#endif
    double preferredAudioBufferSize() const;
    double currentAudioBufferSize() const;
    bool audioSessionActive() const;

    void setHistoryTotalStateObjectPayloadLimitOverride(uint32_t);

    void storeRegistrationsOnDisk(DOMPromiseDeferred<void>&&);
    void sendH2Ping(const String& url, DOMPromiseDeferred<IDLDouble>&&);

    void clearCacheStorageMemoryRepresentation(DOMPromiseDeferred<void>&&);
    void cacheStorageEngineRepresentation(DOMPromiseDeferred<IDLDOMString>&&);
    NODELETE void setResponseSizeWithPadding(FetchResponse&, uint64_t size);
    NODELETE uint64_t responseSizeWithPadding(FetchResponse&) const;
    NODELETE const String& responseNetworkLoadMetricsProtocol(const FetchResponse&);

    void updateQuotaBasedOnSpaceUsage();

    void setConsoleMessageListener(RefPtr<StringCallback>&&);
    void configureLoggingChannel(const String& channelName, bool enabled);

    using HasRegistrationPromise = DOMPromiseDeferred<IDLBoolean>;
    void hasServiceWorkerRegistration(const String& clientURL, HasRegistrationPromise&&);
    void terminateServiceWorker(ServiceWorker&, DOMPromiseDeferred<void>&&);
    void whenServiceWorkerIsTerminated(ServiceWorker&, DOMPromiseDeferred<void>&&);
    NO_RETURN_DUE_TO_CRASH void terminateWebContentProcess();
    unsigned getpid() const;

    void numberOfWebSocketChannelsInNetworkProcess(DOMPromiseDeferred<IDLUnsignedLong>&&);

#if ENABLE(APPLE_PAY)
    ExceptionOr<Ref<MockPaymentCoordinator>> mockPaymentCoordinator(Document&);
#endif

    struct ImageOverlayText {
        String text;
        Ref<DOMPointReadOnly> topLeft;
        Ref<DOMPointReadOnly> topRight;
        Ref<DOMPointReadOnly> bottomRight;
        Ref<DOMPointReadOnly> bottomLeft;
        bool hasLeadingWhitespace { true };

        ~ImageOverlayText();
    };

    struct ImageOverlayLine {
        Ref<DOMPointReadOnly> topLeft;
        Ref<DOMPointReadOnly> topRight;
        Ref<DOMPointReadOnly> bottomRight;
        Ref<DOMPointReadOnly> bottomLeft;
        Vector<ImageOverlayText> children;
        bool hasTrailingNewline { true };
        bool isVertical { false };

        ~ImageOverlayLine();
    };

    struct ImageOverlayBlock {
        String text;
        Ref<DOMPointReadOnly> topLeft;
        Ref<DOMPointReadOnly> topRight;
        Ref<DOMPointReadOnly> bottomRight;
        Ref<DOMPointReadOnly> bottomLeft;

        ~ImageOverlayBlock();
    };

    struct ImageOverlayDataDetector {
        Ref<DOMPointReadOnly> topLeft;
        Ref<DOMPointReadOnly> topRight;
        Ref<DOMPointReadOnly> bottomRight;
        Ref<DOMPointReadOnly> bottomLeft;

        ~ImageOverlayDataDetector();
    };

    void installImageOverlay(Element&, Vector<ImageOverlayLine>&&, Vector<ImageOverlayBlock>&& = { }, Vector<ImageOverlayDataDetector>&& = { });
    bool hasActiveDataDetectorHighlight() const;

#if ENABLE(IMAGE_ANALYSIS)
    void requestTextRecognition(Element&, Ref<VoidCallback>&&);
    Element* textRecognitionCandidate() const;
#endif

    bool isSystemPreviewLink(Element&) const;
    bool isSystemPreviewImage(Element&) const;

    void postTask(Ref<VoidCallback>&&);
    ExceptionOr<void> queueTask(ScriptExecutionContext&, const String& source, Ref<VoidCallback>&&);
    ExceptionOr<void> queueTaskToQueueMicrotask(Document&, const String& source, Ref<VoidCallback>&&);
    ExceptionOr<bool> hasSameEventLoopAs(WindowProxy&);

    NODELETE bool usingAppleInternalSDK() const;
    NODELETE bool usingGStreamer() const;

    struct NowPlayingInfoArtwork {
        String src;
        String mimeType;
    };
    struct NowPlayingMetadata {
        String title;
        String artist;
        String album;
        String sourceApplicationIdentifier;
        std::optional<NowPlayingInfoArtwork> artwork;
    };
    std::optional<NowPlayingMetadata> nowPlayingMetadata() const;

    struct NowPlayingState {
        String title;
        double duration;
        double elapsedTime;
        uint64_t uniqueIdentifier;
        bool hasActiveSession;
        bool registeredAsNowPlayingApplication;
        bool haveEverRegisteredAsNowPlayingApplication;
    };
    ExceptionOr<NowPlayingState> nowPlayingState() const;
    ExceptionOr<double> nowPlayingUpdateInterval() const;
    void setNowPlayingUpdateInterval(double);
    ExceptionOr<unsigned> mediaSessionStatusUpdateCount() const;
    ExceptionOr<unsigned> activeMediaElementPageSearchCount() const;

    struct MediaUsageState {
        String mediaURL;
        bool isPlaying;
        bool canShowControlsManager;
        bool canShowNowPlayingControls;
        bool isSuspended;
        bool isInActiveDocument;
        bool isFullscreen;
        bool isMuted;
        bool isMediaDocumentInMainFrame;
        bool isVideo;
        bool isAudio;
        bool hasVideo;
        bool hasAudio;
        bool hasRenderer;
        bool audioElementWithUserGesture;
        bool userHasPlayedAudioBefore;
        bool isElementRectMostlyInMainFrame;
        bool playbackPermitted;
        bool pageMediaPlaybackSuspended;
        bool isMediaDocumentAndNotOwnerElement;
        bool pageExplicitlyAllowsElementToAutoplayInline;
        bool requiresFullscreenForVideoPlaybackAndFullscreenNotPermitted;
        bool isVideoAndRequiresUserGestureForVideoRateChange;
        bool isAudioAndRequiresUserGestureForAudioRateChange;
        bool isVideoAndRequiresUserGestureForVideoDueToLowPowerMode;
        bool isVideoAndRequiresUserGestureForVideoDueToAggressiveThermalMitigation;
        bool noUserGestureRequired;
        bool requiresPlaybackAndIsNotPlaying;
        bool hasEverNotifiedAboutPlaying;
        bool outsideOfFullscreen;
        bool isLargeEnoughForMainContent;
    };
    ExceptionOr<MediaUsageState> mediaUsageState(HTMLMediaElement&) const;

    ExceptionOr<bool> elementShouldDisplayPosterImage(HTMLVideoElement&) const;

#if ENABLE(VIDEO)
    using PlaybackControlsPurpose = MediaElementSession::PlaybackControlsPurpose;
    HTMLMediaElement* bestMediaElementForRemoteControls(PlaybackControlsPurpose);

    // Same values as PlatformMediaSession::State, but re-declared to avoid redefinitions when linking
    // directly with libWebCore (e.g. with non-unified builds)
    enum MediaSessionState {
        Idle,
        Autoplaying,
        Playing,
        Paused,
        Interrupted,
    };
    MediaSessionState mediaSessionState(HTMLMediaElement&);

    NODELETE size_t mediaElementCount() const;

    void setMediaElementVolumeLocked(HTMLMediaElement&, bool);
    String mediaElementViewportVisibility(HTMLMediaElement&);

#if ENABLE(SPEECH_SYNTHESIS)
    NODELETE SpeechSynthesisUtterance* speechSynthesisUtteranceForCue(const VTTCue&);
    ExceptionOr<VTTCue*> mediaElementCurrentlySpokenCue(HTMLMediaElement&);
#endif

    bool elementIsActiveNowPlayingSession(HTMLMediaElement&) const;
    void elementIsActiveNowPlayingSessionInGPUProcess(HTMLMediaElement&, DOMPromiseDeferred<IDLBoolean>&&);
    void elementIsRemoteCommandTargetInGPUProcess(HTMLMediaElement&, DOMPromiseDeferred<IDLBoolean>&&);
    void hostedVideoLayerBoundsInGPUProcess(HTMLMediaElement&, DOMPromiseDeferred<IDLInterface<DOMRect>>&&);

#endif // ENABLE(VIDEO)

    void setCaptureExtraNetworkLoadMetricsEnabled(bool);
    String ongoingLoadsDescriptions() const;

    void reloadWithoutContentExtensions();
    void disableContentExtensionsChecks();

    size_t pluginCount();
    ExceptionOr<unsigned> pluginScrollPositionX(Element&);
    ExceptionOr<unsigned> pluginScrollPositionY(Element&);

    void notifyResourceLoadObserver();

    unsigned primaryScreenDisplayID();

    bool capsLockIsOn();
        
    using HEVCParameterSet = WebCore::HEVCParameters;
    using HEVCParameterCodec = WebCore::HEVCParameters::Codec;
    std::optional<HEVCParameterSet> parseHEVCCodecParameters(StringView);
    String createHEVCCodecParametersString(const HEVCParameterSet& parameters);

    struct DoViParameterSet {
        String codecName;
        uint16_t bitstreamProfileID;
        uint16_t bitstreamLevelID;
    };
    std::optional<DoViParameterSet> parseDoViCodecParameters(StringView);
    String createDoViCodecParametersString(const DoViParameterSet& parameters);

    using VPCodecConfigurationRecord = WebCore::VPCodecConfigurationRecord;
    std::optional<VPCodecConfigurationRecord> parseVPCodecParameters(StringView);

    using AV1ConfigurationProfile = WebCore::AV1ConfigurationProfile;
    using AV1ConfigurationLevel = WebCore::AV1ConfigurationLevel;
    using AV1ConfigurationTier = WebCore::AV1ConfigurationTier;
    using AV1ConfigurationChromaSubsampling = WebCore::AV1ConfigurationChromaSubsampling;
    using AV1ConfigurationRange = WebCore::AV1ConfigurationRange;
    using AV1ConfigurationColorPrimaries = WebCore::AV1ConfigurationColorPrimaries;
    using AV1ConfigurationTransferCharacteristics = WebCore::AV1ConfigurationTransferCharacteristics;
    using AV1ConfigurationMatrixCoefficients = WebCore::AV1ConfigurationMatrixCoefficients;
    using AV1CodecConfigurationRecord = WebCore::AV1CodecConfigurationRecord;
    std::optional<AV1CodecConfigurationRecord> parseAV1CodecParameters(const String&);
    String createAV1CodecParametersString(const AV1CodecConfigurationRecord&);
    bool validateAV1ConfigurationRecord(const String&);
    bool validateAV1PerLevelConstraints(const String&, VideoConfiguration&&);

    struct CookieData {
        String name;
        String value;
        String domain;
        String path;
        // Expiration dates are expressed as milliseconds since the UNIX epoch.
        std::optional<double> expires;
        bool isHttpOnly { false };
        bool isSecure { false };
        bool isSession { false };
        bool isSameSiteNone { false };
        bool isSameSiteLax { false };
        bool isSameSiteStrict { false };

        static CookieData fromCookie(Cookie cookie)
        {
            auto cookieData = CookieData {
                WTF::move(cookie.name),
                WTF::move(cookie.value),
                WTF::move(cookie.domain),
                WTF::move(cookie.path),
                cookie.expires,
                cookie.httpOnly,
                cookie.secure,
                cookie.session,
                cookie.sameSite == Cookie::SameSitePolicy::None,
                cookie.sameSite == Cookie::SameSitePolicy::Lax,
                cookie.sameSite == Cookie::SameSitePolicy::Strict
            };
            ASSERT(!(cookieData.isSameSiteLax && cookieData.isSameSiteStrict) && !(cookieData.isSameSiteLax && cookieData.isSameSiteNone) && !(cookieData.isSameSiteStrict && cookieData.isSameSiteNone));
            return cookieData;
        }

        static Cookie toCookie(CookieData&& cookieData)
        {
            Cookie cookie;
            cookie.name = WTF::move(cookieData.name);
            cookie.value = WTF::move(cookieData.value);
            cookie.domain = WTF::move(cookieData.domain);
            cookie.path = WTF::move(cookieData.path);
            cookie.expires = WTF::move(cookieData.expires);
            if (cookieData.isSameSiteNone)
                cookie.sameSite = Cookie::SameSitePolicy::None;
            else if (cookieData.isSameSiteLax)
                cookie.sameSite = Cookie::SameSitePolicy::Lax;
            else if (cookieData.isSameSiteStrict)
                cookie.sameSite = Cookie::SameSitePolicy::Strict;

            return cookie;
        }
    };

    void setCookie(CookieData&&);
    void deleteCookie(const String& cookieName);
    Vector<CookieData> getCookies() const;

    // In combination with createWebDriverCookieData() this attempts to implement
    // https://w3c.github.io/webdriver/#cookies but that specification is not the clearest.
    struct WebDriverCookieData {
        String name;
        String value;
        String path { "/"_s };
        String domain;
        bool secure { false };
        bool httpOnly { false };
        std::optional<double> expiry { std::nullopt }; // Cookie's expires field in seconds.
        String sameSite { "None"_s };
    };

    Vector<WebDriverCookieData> webDriverGetCookies(Document&) const;

    void setAlwaysAllowLocalWebarchive(bool);
    void processWillSuspend();
    void processDidResume();

    void testDictionaryLogging();

    NODELETE void setMaximumIntervalForUserGestureForwardingForFetch(double);
    NODELETE void setTransientActivationDuration(double seconds);

    void setIsPlayingToAutomotiveHeadUnit(bool);
    
    struct TextIndicatorInfo {
        RefPtr<DOMRectReadOnly> textBoundingRectInRootViewCoordinates;
        RefPtr<DOMRectList> textRectsInBoundingRectCoordinates;
    };
        
    struct TextIndicatorOptions {
        bool useBoundingRectAndPaintAllContentForComplexRanges { false };
        bool computeEstimatedBackgroundColor { false };
        bool respectTextColor { false };
        bool useUserSelectAllCommonAncestor { false };

        OptionSet<WebCore::TextIndicatorOption> coreOptions()
        {
            OptionSet<WebCore::TextIndicatorOption> options;
            if (useBoundingRectAndPaintAllContentForComplexRanges)
                options.add(TextIndicatorOption::UseBoundingRectAndPaintAllContentForComplexRanges);
            if (computeEstimatedBackgroundColor)
                options.add(TextIndicatorOption::ComputeEstimatedBackgroundColor);
            if (respectTextColor)
                options.add(TextIndicatorOption::RespectTextColor);
            if (useUserSelectAllCommonAncestor)
                options.add(TextIndicatorOption::UseUserSelectAllCommonAncestor);
            return options;
        }
    };

    TextIndicatorInfo textIndicatorForRange(const Range&, TextIndicatorOptions);

    void addPrefetchLoadEventListener(HTMLLinkElement&, RefPtr<EventListener>&&);

#if ENABLE(WEB_AUTHN)
    void setMockWebAuthenticationConfiguration(const MockWebAuthenticationConfiguration&);
#endif

#if ENABLE(PHONE_NUMBER_POSSESSION)
    void setMockPhoneNumberPossessionConfiguration(const MockPhoneNumberPossessionConfiguration&);
#endif

    int processIdentifier() const;

    Ref<InternalsSetLike> createInternalsSetLike();
    Ref<InternalsMapLike> createInternalsMapLike();

    bool hasSandboxMachLookupAccessToGlobalName(const String& process, const String& service);
    bool hasSandboxMachLookupAccessToXPCServiceName(const String& process, const String& service);
    bool hasSandboxIOKitOpenAccessToClass(const String& process, const String& ioKitClass);
    // Whether this process can open an IOKit service. Static so that WorkerInternals and ServiceWorkerInternals can use it.
    static bool isIOKitAvailable();
    bool hasSandboxUnixSyscallAccess(const String& process, unsigned syscall) const;

#if ENABLE(LOGD_BLOCKING_IN_WEBCONTENT)
    bool emitWebCoreLogs(unsigned logCount, bool useMainThread) const;
    bool emitLogs(const String& logString, unsigned logCount, bool useMainThread) const;
#endif

    String highlightPseudoElementColor(const AtomString& highlightName, Element&);

    String windowLocationHost(DOMWindow&);

    // Navigation API rate limiter testing
    void setNavigationRateLimiterParameters(DOMWindow&, unsigned maxNavigations, double windowDurationSeconds);
    void resetNavigationRateLimiter(DOMWindow&);

#if ENABLE(GEOLOCATION)
    struct ReceivedGeolocationPosition {
        bool hasPosition { false };
        double latitude { 0 };
        double longitude { 0 };
        double accuracy { 0 };
        std::optional<double> altitude;
        std::optional<double> altitudeAccuracy;
        std::optional<double> heading;
        std::optional<double> speed;
        std::optional<double> floorLevel;
    };
    ReceivedGeolocationPosition lastReceivedGeolocationPosition();
#endif

    ExceptionOr<String> systemColorForCSSValue(const String& cssValue, bool useDarkModeAppearance, bool useElevatedUserInterfaceLevel);

    bool systemHasBattery() const;

    void setSystemHasBatteryForTesting(bool);
    void setSystemHasACForTesting(bool);

    void setHardwareVP9DecoderDisabledForTesting(bool);
    void setVP9DecoderDisabledForTesting(bool);
    void setVP9ScreenSizeAndScaleForTesting(double, double, double);

    int readPreferenceInteger(const String& domain, const String& key);
    String encodedPreferenceValue(const String& domain, const String& key);

    void setPresentationIntentHTMLInterchangeEnabled(bool);

    bool supportsPictureInPicture();

    String focusRingColor();
    String autocorrectionReplacementMarkerColor(Node&);

    double switchAnimationVisuallyOnDuration() const;

    bool isRemoteUIAppForAccessibility();

    ExceptionOr<unsigned> createSleepDisabler(const String& reason, bool display);
    bool destroySleepDisabler(unsigned identifier);

    void setTopDocumentURLForQuirks(const String&);
    void setSubframeURLForQuirks(const String&);
    void setTopDocumentHostForQuirks(const String&);
    Vector<String> activeQuirks() const;
    Vector<String> activeQuirkNames() const;
    ExceptionOr<void> setQuirkTableForTesting(JSDOMGlobalObject&, JSC::JSValue table);

#if ENABLE(APP_HIGHLIGHTS)
    Vector<String> appHighlightContextMenuItemTitles() const;
    unsigned numberOfAppHighlights();
    bool appHighlightsVisible();
#endif

    Vector<GCPersistent<AbstractRange>> textExtractionHighlightRanges() const;

#if ENABLE(WEBXR)
    ExceptionOr<Ref<WebXRTest>> xrTest();
#endif

#if ENABLE(ENCRYPTED_MEDIA)
    NODELETE unsigned mediaKeysInternalInstanceObjectRefCount(const MediaKeys&) const;
    NODELETE unsigned mediaKeySessionInternalInstanceSessionObjectRefCount(const MediaKeySession&) const;
#endif

    enum class ContentSizeCategory { L, XXXL };
    void setContentSizeCategory(ContentSizeCategory);
    void setTextScaleFactor(float);

#if ENABLE(TELEPHONE_NUMBER_DETECTION)
    unsigned telephoneNumberRangesChangedCount() const;
#endif

#if ENABLE(SERVICE_CONTROLS)
    void setHasRelevantSelectionServicesForTesting(bool);
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
#if ENABLE(SERVICE_CONTROLS)
    bool hasImageControls(const HTMLImageElement&) const;
#endif // ENABLE(SERVICE_CONTROLS)
    String attachmentElementShadowUserAgentStyleSheet() const;
#endif // ENABLE(ATTACHMENT_ELEMENT)

#if ENABLE(MEDIA_SESSION)
    ExceptionOr<double> currentMediaSessionPosition(const MediaSession&);
    ExceptionOr<void> sendMediaSessionAction(MediaSession&, const MediaSessionActionDetails&);
#if ENABLE(MEDIA_SESSION_CALL_TO_ACTION)
    std::optional<CallToActionLabel> mediaSessionCallToActionLabel(const MediaSession&);
#endif

#if ENABLE(WEB_CODECS)
    using ArtworkImagePromise = DOMPromiseDeferred<IDLInterface<WebCodecsVideoFrame>>;
    void loadArtworkImage(String&&, ArtworkImagePromise&&);
#endif
    ExceptionOr<Vector<String>> platformSupportedCommands() const;

#if ENABLE(MEDIA_SESSION_COORDINATOR)
    ExceptionOr<void> registerMockMediaSessionCoordinator(ScriptExecutionContext&, Ref<StringCallback>&&);
    ExceptionOr<void> setMockMediaSessionCoordinatorCommandsShouldFail(bool);
#endif

#endif // ENABLE(MEDIA_SESSION)

    enum TreeType : uint8_t { Tree, ShadowIncludingTree, ComposedTree, ComposedTreeIncludingPseudoElements };
    String treeOrder(Node&, Node&, TreeType);
    String treeOrderBoundaryPoints(Node& containerA, unsigned offsetA, Node& containerB, unsigned offsetB, TreeType);
    bool rangeContainsNode(const AbstractRange&, Node&, TreeType);
    bool rangeContainsRange(const AbstractRange&, const AbstractRange&, TreeType);
    bool rangeContainsBoundaryPoint(const AbstractRange&, Node&, unsigned offset, TreeType);
    bool rangeIntersectsNode(const AbstractRange&, Node&, TreeType);
    bool rangeIntersectsRange(const AbstractRange&, const AbstractRange&, TreeType);

    void systemBeep();

    String dumpStyleResolvers();

    enum class AutoplayPolicy : uint8_t {
        Default,
        Allow,
        AllowWithoutSound,
        Deny,
    };
    ExceptionOr<void> setDocumentAutoplayPolicy(Document&, AutoplayPolicy);

    void retainTextIteratorForDocumentContent();

    RefPtr<PushSubscription> createPushSubscription(const String& endpoint, std::optional<EpochTimeStamp> expirationTime, const ArrayBuffer& serverVAPIDPublicKey, const ArrayBuffer& clientECDHPublicKey, const ArrayBuffer& auth);

    bool hasSleepDisabler() const;

    NODELETE void acceptTypedArrays(Int32Array&);

    struct SelectorFilterHashCounts {
        size_t ids { 0 };
        size_t classes { 0 };
        size_t tags { 0 };
        size_t attributes { 0 };
    };
    SelectorFilterHashCounts selectorFilterHashCounts(const String& selector);

    JSC::JSValue dumpJSNodeStatistics();

    bool isVisuallyNonEmpty() const;
        
    bool isUsingUISideCompositing() const;

    String getComputedLabel(Element&) const;
    String getComputedRole(Element&) const;


    struct PDFAnnotationRect {
        float x;
        float y;
        float width;
        float height;
    };

    Vector<PDFAnnotationRect> pdfAnnotationRectsForTesting(Element& pluginElement) const;
    void setPDFTextAnnotationValueForTesting(Element& pluginElement, unsigned pageIndex, unsigned annotationIndex, const String& value);
    void setPDFDisplayModeForTesting(Element&, const String&) const;
    void unlockPDFDocumentForTesting(Element&, const String&) const;
    bool sendEditingCommandToPDFForTesting(Element&, const String& commandName, const String& argument) const;
    Vector<String> pdfContextMenuItemTitlesForTesting(Element&, int x, int y) const;
    Ref<DOMRect> pdfBoundsOnScreenForTesting(Element&) const;
    void registerPDFTest(Ref<VoidCallback>&&, Element&);

    NODELETE String defaultSpatialTrackingLabel() const;

#if ENABLE(VIDEO)
    bool isEffectivelyMuted(const HTMLMediaElement&);
    Ref<EventTarget> addInternalEventTarget(HTMLMediaElement&);
#endif

    using RenderingMode = WebCore::RenderingMode;
    std::optional<RenderingMode> getEffectiveRenderingModeOfNewlyCreatedAcceleratedImageBuffer();

    using ImageBufferResourceLimits = WebCore::ImageBufferResourceLimits;
    using ImageBufferResourceLimitsPromise = DOMPromiseDeferred<IDLDictionary<ImageBufferResourceLimits>>;
    void getImageBufferResourceLimits(ImageBufferResourceLimitsPromise&&);

    void setResourceCachingDisabledByWebInspector(bool);
    bool isNetworkInterceptionConfiguredForTesting(const String& url);
    ExceptionOr<void> lowerAllFrameMemoryMonitorLimits();

#if ENABLE(DAMAGE_TESTING)
    struct FrameDamage {
        unsigned sequenceId { 0 };
        RefPtr<DOMRectReadOnly> bounds;
        Vector<Ref<DOMRectReadOnly>> rects;
    };
    ExceptionOr<Vector<FrameDamage>> getFrameDamageHistory() const;
    ExceptionOr<bool> hasPendingRenderingUpdatesForTesting() const;
#endif

    ExceptionOr<Ref<ReadableStream>> readableStreamFromMessagePort(JSDOMGlobalObject&, MessagePort&);
    ExceptionOr<Ref<WritableStream>> writableStreamFromMessagePort(JSDOMGlobalObject&, MessagePort&);

#if ENABLE(MODEL_ELEMENT)
    void disableModelLoadDelaysForTesting();
    String modelElementState(HTMLModelElement&);
    NODELETE bool isModelElementIntersectingViewport(HTMLModelElement&);
#endif

#if ENABLE(MODEL_PROCESS)
    void modelSceneGraphAsText(Element&, const ModelSceneGraphAsTextOptions&, DOMPromiseDeferred<IDLDOMString>&&);
    void modelLayerTreeAsText(Element&, unsigned, DOMPromiseDeferred<IDLDOMString>&&);
#endif

#if ENABLE(SPATIAL_PORTAL)
    unsigned numberOfHostedModelsInSpatialPortal(Element&);
    unsigned numberOfHostedPromotedChildrenInSpatialPortal(Element&);
    bool establishesSpatialPortal(Element&);
    Element* spatialPortalAnchorForModel(HTMLModelElement&);
    Element* spatialPortalAnchorForPromotedChild(Element&);
    std::optional<Vector<double>> spatialPortalResolvedTransform(Element&);
    String effectiveEnvironmentMap(Element&);
#endif

#if ENABLE(ADAPTIVE_DARK_MODE)
    bool isAXCustomColorModeActive(const Document&);
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    String volumetricScenePresentationMode(Element&);
    void volumetricSceneAsText(Element&, DOMPromiseDeferred<IDLDOMString>&&);
#endif

    ExceptionOr<void> copyImageAtLocation(int x, int y);

    bool hasMediaSessionManager() const;

    NODELETE size_t fileConnectionHandleCount(const FileSystemHandle&) const;

    using IteratorResultPromise = DOMPromiseDeferred<IDLSequence<IDLAny>>;
    void testAsyncIterator(JSDOMGlobalObject&, JSC::JSValue, IteratorResultPromise&&);

#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    MockMediaDeviceRouteController& mockMediaDeviceRouteController();
#endif

private:
    explicit Internals(Document&);

#if ENABLE(MEDIA_STREAM)
    // CheckedPtr interface
    uint32_t checkedPtrCount() const final { return CanMakeCheckedPtr::checkedPtrCount(); }
    uint32_t checkedPtrCountWithoutThreadCheck() const final { return CanMakeCheckedPtr::checkedPtrCountWithoutThreadCheck(); }
    void incrementCheckedPtrCount() const final { CanMakeCheckedPtr::incrementCheckedPtrCount(); }
    void decrementCheckedPtrCount() const final { CanMakeCheckedPtr::decrementCheckedPtrCount(); }
    void setDidBeginCheckedPtrDeletion() final { CanMakeCheckedPtr::setDidBeginCheckedPtrDeletion(); }
#endif // ENABLE(MEDIA_STREAM)

    NODELETE Document* contextDocument() const;
    LocalFrame* frame() const;

    AccessibilityObject* axObjectForElement(Element&) const;

    void updatePageActivityState(OptionSet<ActivityState> statesToChange, bool newValue);

    ExceptionOr<CheckedPtr<RenderedDocumentMarker>> markerAt(Node&, const String& markerType, unsigned index);
    ExceptionOr<ScrollableArea*> scrollableAreaForNode(Node*) const;

#if ENABLE(IMAGE_ANALYSIS)
    static RetainPtr<VKCImageAnalysis> fakeImageAnalysisResultForTesting(const Vector<ImageOverlayLine>&);
#endif

#if ENABLE(DATA_DETECTION)
    static DDScannerResult *fakeDataDetectorResultForTesting();
#endif

    static RefPtr<SharedBuffer> pngDataForTesting();

#if PLATFORM(COCOA)
    static void resetPresentationIntentHTMLInterchangeEnabled();
#endif

    CachedResource* resourceFromMemoryCache(const String& url);

    bool hasMarkerFor(DocumentMarkerType, int from, int length);

    RefPtr<MediaSessionManagerInterface> sessionManager() const;

#if ENABLE(MEDIA_STREAM)
    // RealtimeMediaSourceObserver API
    void videoFrameAvailable(VideoFrame&, VideoFrameTimeMetadata) final;
    // RealtimeMediaSource::AudioSampleObserver API
    void audioSamplesAvailable(const MediaTime&, const PlatformAudioData&, const AudioStreamDescription&, size_t) final { m_trackAudioSampleCount++; }

    OrientationNotifier m_orientationNotifier;
    unsigned long m_trackVideoSampleCount { 0 };
    unsigned long m_trackAudioSampleCount { 0 };
    RefPtr<RealtimeMediaSource> m_trackSource;
    int m_trackVideoRotation { 0 };
#endif
#if ENABLE(MEDIA_SESSION) && ENABLE(WEB_CODECS)
    RefPtr<ArtworkImageLoader> m_artworkLoader;
    std::unique_ptr<ArtworkImagePromise> m_artworkImagePromise;
#endif
    RefPtr<InspectorStubFrontend> m_inspectorFrontend;
    RefPtr<CacheStorageConnection> m_cacheStorageConnection;

    HashMap<unsigned, std::unique_ptr<WebCore::SleepDisabler>> m_sleepDisablers;

    std::unique_ptr<TextIterator> m_textIterator;

#if ENABLE(WEBXR)
    const RefPtr<WebXRTest> m_xrTest;
#endif

#if ENABLE(SPEECH_SYNTHESIS)
    RefPtr<PlatformSpeechSynthesizerMock> m_platformSpeechSynthesizer;
#endif
#if ENABLE(MEDIA_SESSION_COORDINATOR)
    const RefPtr<MockMediaSessionCoordinator> m_mockMediaSessionCoordinator;
#endif
#if ENABLE(VIDEO)
    const std::unique_ptr<CaptionUserPreferencesTestingModeToken> m_testingModeToken;
    RefPtr<MockCaptionDisplaySettingsClientCallback> m_mockCaptionDisplaySettingsClientCallback;
#endif
#if ENABLE(WIRELESS_PLAYBACK_MEDIA_PLAYER)
    RefPtr<MockMediaDeviceRouteController> m_mockMediaDeviceRouteController;
#endif
    WeakHashSet<ReadableStream> m_observedLiveReadableStreams;
    Vector<GCPersistent<GCTestObject>> m_pinnedGCTestObjects;
};

} // namespace WebCore
