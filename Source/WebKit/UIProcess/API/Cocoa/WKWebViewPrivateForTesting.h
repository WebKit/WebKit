/*
 * Copyright (C) 2019-2026 Apple Inc. All rights reserved.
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

#import <Foundation/Foundation.h>

#if TARGET_OS_IPHONE
#import <WebKit/WKWebViewPrivateForTestingIOS.h>
#else
#import <WebKit/WKWebViewPrivateForTestingMac.h>
#endif

#import <WebKit/_WKRectEdge.h>

NS_ASSUME_NONNULL_BEGIN

typedef enum {
    WKWebViewAudioRoutingArbitrationStatusNone,
    WKWebViewAudioRoutingArbitrationStatusPending,
    WKWebViewAudioRoutingArbitrationStatusActive,
} WKWebViewAudioRoutingArbitrationStatus;

typedef NS_ENUM(NSInteger, _WKNavigationResponseProcessSwapDecision) {
    _WKNavigationResponseProcessSwapDecisionSwap,
    _WKNavigationResponseProcessSwapDecisionResumeLoad,
    _WKNavigationResponseProcessSwapDecisionCancelLoad,
};

struct WKAppPrivacyReportTestingData {
    BOOL hasLoadedAppInitiatedRequestTesting;
    BOOL hasLoadedNonAppInitiatedRequestTesting;
    BOOL didPerformSoftUpdate;
};

@class STWebpageController;

#if TARGET_OS_IPHONE
typedef UIVisualEffectView _WKPlatformVisualEffectView;
#else
typedef NSVisualEffectView _WKPlatformVisualEffectView;
#endif

@class _WKNowPlayingMetadata;
@protocol _WKMediaSessionCoordinator;

// Opt-in additions to the CALayer tree dump. Without options, the dump only has the layer geometry.
typedef NS_OPTIONS(NSUInteger, _WKCALayerTreeAsTextOptions) {
    _WKCALayerTreeAsTextOptionsNone = 0,
    _WKCALayerTreeAsTextOptionsRemoteLayersOnly = 1 << 0,
    _WKCALayerTreeAsTextOptionsIncludeLayerIdentifiers = 1 << 1,
    _WKCALayerTreeAsTextOptionsIncludeLayerClasses = 1 << 2,
    _WKCALayerTreeAsTextOptionsIncludeNames = 1 << 3,
    _WKCALayerTreeAsTextOptionsIncludeTransforms = 1 << 4,
    _WKCALayerTreeAsTextOptionsIncludeVisibility = 1 << 5,
    _WKCALayerTreeAsTextOptionsIncludeContents = 1 << 6,
    _WKCALayerTreeAsTextOptionsIncludeAnimations = 1 << 7,
    _WKCALayerTreeAsTextOptionsIncludePresentationModifiers = 1 << 8,
    _WKCALayerTreeAsTextOptionsIncludeInteractionRegionGroupNames = 1 << 9,
};

// What WebKit's capture permission prompt would show, kept current while it is up.
WK_CLASS_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA))
@interface _WKMediaCapturePermissionPromptForTesting : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@property (nonatomic, readonly, copy) NSString *title;
@property (nonatomic, readonly, copy, nullable) NSString *informativeText;
@property (nonatomic, readonly, copy) NSArray<NSString *> *buttonTitles;
@property (nonatomic, readonly) BOOL showsPreview;

// Each has "id" and "label". Empty without a preview.
@property (nonatomic, readonly, copy) NSArray<NSDictionary<NSString *, NSString *> *> *cameras;
@property (nonatomic, readonly, copy) NSArray<NSDictionary<NSString *, NSString *> *> *microphones;
@property (nonatomic, readonly) BOOL cameraMenuEnabled;
@property (nonatomic, readonly) BOOL microphoneMenuEnabled;
@property (nonatomic, readonly, copy, nullable) NSString *selectedCameraID;
@property (nonatomic, readonly, copy, nullable) NSString *selectedMicrophoneID;

// Zero unless the handler was set with runsPreview.
@property (nonatomic, readonly) NSUInteger audioLevelUpdateCount;
@property (nonatomic, readonly) NSUInteger previewLayerCount;
@property (nonatomic, readonly) BOOL hasPreviewLayer;

- (void)selectCameraAtIndex:(NSUInteger)index;
- (void)selectMicrophoneAtIndex:(NSUInteger)index;

// nil device IDs return the prompt's current selection.
- (void)respondWithButtonIndex:(NSUInteger)index cameraID:(nullable NSString *)cameraID microphoneID:(nullable NSString *)microphoneID;
- (void)dismissWithoutAnswer;

@end

#if !TARGET_OS_IPHONE
WK_CLASS_AVAILABLE(macos(WK_MAC_TBA))
@interface _WKTabCapturePickerForTesting : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
- (void)cancel;

@end
#endif // !TARGET_OS_IPHONE

@interface WKWebView (WKTesting)

@property (nonatomic, readonly) NSString *_caLayerTreeAsText;

- (NSString *)_caLayerTreeAsTextForLayerWithID:(unsigned long long)layerID;
- (NSString *)_caLayerTreeAsTextForLayerWithID:(unsigned long long)layerID options:(_WKCALayerTreeAsTextOptions)options;
- (NSString *)_caLayerTreeAsTextForLayer:(CALayer *)layer;
- (NSString *)_caLayerTreeAsTextWithOptions:(_WKCALayerTreeAsTextOptions)options;
- (NSString *)_caLayerTreeAsTextForLayer:(CALayer *)layer options:(_WKCALayerTreeAsTextOptions)options;

- (void)_enableMirrorLayerTreeForTesting:(void (^)(CALayer * _Nullable mirrorLayer))completionHandler;
- (void)_mirrorLayerWasParentedForTesting;
- (void)_disableMirrorLayerTreeForTesting;

- (NSDictionary<NSString *, id> *)_propertiesOfLayerWithID:(unsigned long long)layerID;

// The transient zoom override on the scrolled-contents layer, empty when there is none. macOS only.
- (NSString *)_delegatedZoomOverrideAsTextForTesting;

- (NSString*)_scrollbarStateForScrollingNodeID:(uint64_t)scrollingNodeID processID:(uint64_t)processID isVertical:(bool)isVertical;

- (void)_addEventAttributionWithSourceID:(uint8_t)sourceID destinationURL:(NSURL *)destination sourceDescription:(NSString *)sourceDescription purchaser:(NSString *)purchaser reportEndpoint:(NSURL *)reportEndpoint optionalNonce:(nullable NSString *)nonce applicationBundleID:(NSString *)bundleID ephemeral:(BOOL)ephemeral WK_API_AVAILABLE(macos(13.0), ios(16.0));

- (void)_setPageScale:(CGFloat)scale withOrigin:(CGPoint)origin;
- (CGFloat)_pageScale;

- (CGFloat)_minMagnification;
- (CGFloat)_maxMagnification;

- (void)_setContinuousSpellCheckingEnabledForTesting:(BOOL)enabled;
- (void)_setGrammarCheckingEnabledForTesting:(BOOL)enabled;
- (void)_setUseDarkAppearanceForTesting:(BOOL)useDarkAppearance;
- (void)_setAppHighlightsVisibleForTesting:(BOOL)visible;
- (NSDictionary *)_contentsOfUserInterfaceItem:(NSString *)userInterfaceItem;

- (void)_requestActiveNowPlayingSessionInfo:(void(^)(BOOL, BOOL, NSString*, double, double, NSInteger, NSUInteger))callback;
- (void)_setNowPlayingMetadataObserver:(void(^)(_WKNowPlayingMetadata *))observer;

- (void)_doAfterNextPresentationUpdateWithoutWaitingForAnimatedResizeForTesting:(void (^)(void))updateBlock;

- (void)_disableBackForwardSnapshotVolatilityForTesting;

- (void)_denyNextUserMediaRequest;
@property (nonatomic, setter=_setMediaCaptureReportingDelayForTesting:) double _mediaCaptureReportingDelayForTesting WK_API_AVAILABLE(macos(12.0), ios(15.0));
@property (nonatomic, setter=_setGeolocationUsageRecentIntervalForTesting:) double _geolocationUsageRecentIntervalForTesting WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));
@property (nonatomic, readonly) BOOL _wirelessVideoPlaybackDisabled;

// Highest end time of the seekable ranges the playback controls manager knows about, NaN when it
// has none. An empty range here is what leaves the fullscreen scrubber disabled.
@property (nonatomic, readonly) double _maximumSeekableTime;
@property (nonatomic, readonly) double _playbackControlsManagerDuration;
@property (nonatomic, readonly) double _playbackControlsManagerVolume;

@property (nonatomic, readonly) CGRect _lastVideoPresentationSetupRectForTesting;

@property (nonatomic, readonly, nullable) NSDictionary<NSString *, id> *_videoProjectionStateForTesting;

- (BOOL)_setSpatialVideoCameraForTesting:(CGFloat)yaw pitch:(CGFloat)pitch fieldOfView:(CGFloat)fieldOfView;

@property (nonatomic, readonly) NSUInteger _textExtractionTextRecognitionCountForTesting;

- (void)_setIndexOfGetDisplayMediaDeviceSelectedForTesting:(nullable NSNumber *)index;
- (void)_setSystemCanPromptForGetDisplayMediaForTesting:(BOOL)canPrompt;
- (void)_setTabPickedForGetDisplayMediaForTesting:(nullable WKWebView *)capturedWebView;
@property (nonatomic, readonly, nullable) NSValue *_tabCaptureCursorLocationForTesting;

// With @runsPreview, the camera preview and microphone meter are active exactly as they are in a real prompt.
- (void)_setMediaCapturePermissionPromptHandlerForTesting:(nullable void (^)(_WKMediaCapturePermissionPromptForTesting *prompt))handler runsPreview:(BOOL)runsPreview WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA));

#if !TARGET_OS_IPHONE
// Shows the tab capture picker as if this web view's page had asked to share a tab.
- (nullable _WKTabCapturePickerForTesting *)_showTabCapturePickerForTesting:(void (^)(WKWebView * _Nullable pickedWebView))completionHandler WK_API_AVAILABLE(macos(WK_MAC_TBA));
#endif

- (BOOL)_beginBackSwipeForTesting;
- (BOOL)_completeBackSwipeForTesting;
- (void)_resetNavigationGestureStateForTesting;
@property (nonatomic, readonly) BOOL _didCallEndSwipeGestureForTesting;

- (void)_setShareSheetCompletesImmediatelyWithResolutionForTesting:(BOOL)resolved;

- (void)_didShowContextMenu;
- (void)_didDismissContextMenu;

- (void)_resetInteraction;

- (BOOL)_shouldBypassGeolocationPromptForTesting;

- (void)_didPresentContactPicker;
- (void)_didDismissContactPicker;
- (void)_dismissContactPickerWithContacts:(NSArray *)contacts;

- (STWebpageController *)_screenTimeWebpageController;
- (_WKPlatformVisualEffectView *)_screenTimeBlurredSnapshot;

- (void)_getRenderTreeAsStringWithCompletionHandler:(NS_SWIFT_UI_ACTOR void (^)(NSString * NS_NULLABLE_RESULT, NSError * _Nullable error))completionHandler WK_API_AVAILABLE(macos(26.4), ios(26.4), visionos(26.4));
- (void)_getSelectionAsAttributedStringForTesting:(void (^)(NSAttributedString * _Nullable))completionHandler;

@property (nonatomic, setter=_setScrollingUpdatesDisabledForTesting:) BOOL _scrollingUpdatesDisabledForTesting;
@property (nonatomic, readonly) NSString *_scrollingTreeAsText;
@property (nonatomic, readonly) NSString *_scrollingTreeIncludingNodeIDsAsText;
@property (nonatomic, readonly) double _rubberbandHyperbolicCoefficientForTesting;

- (void)_findOverlayStatisticsForTesting:(void (^)(NSDictionary<NSString *, NSNumber *> *))completionHandler;
- (void)_setFindOverlayHoldsTilePaintsForTesting:(BOOL)holdsTilePaints;
@property (nonatomic, readonly) NSArray<NSValue *> *_findOverlayHoleRectsForTesting;
@property (nonatomic, readonly) CGRect _findOverlayTextIndicatorRectForTesting;
@property (nonatomic, readonly) NSDictionary<NSNumber *, NSDictionary<NSString *, id> *> *_findMatchRectsByFrameForTesting;
@property (nonatomic, readonly) NSDictionary<NSNumber *, NSNumber *> *_receivedFindOverlayDataCountsByFrameForTesting;

@property (nonatomic, readonly) pid_t _networkProcessIdentifier;

@property (nonatomic, readonly) uint64_t _webPageProxyIdentifierForTesting;

@property (nonatomic, readonly) unsigned long _countOfUpdatesWithLayerChanges;

- (void)_processWillSuspendForTesting:(void (^)(void))completionHandler;
- (void)_processWillSuspendImminentlyForTesting;
- (void)_processDidResumeForTesting;
@property (nonatomic, readonly) BOOL _hasServiceWorkerBackgroundActivityForTesting;
@property (nonatomic, readonly) BOOL _hasServiceWorkerForegroundActivityForTesting;
- (void)_setThrottleStateForTesting:(int)type;
@property (nonatomic, readonly, copy) NSString *_processAssertionTypeForTesting;
- (NSString *)_processAssertionTypeForTestingInProcess:(pid_t)processIdentifier;
@property (nonatomic, readonly) BOOL _hasDropNearSuspendedAssertionTimerForTesting;
- (void)_forceWebProcessToTaskSuspendForTesting:(pid_t)processIdentifier;
- (void)_setJetsamBoostEnabledForTesting:(BOOL)enabled;

- (void)_doAfterProcessingAllPendingMouseEvents:(dispatch_block_t)action;
- (void)_doAfterProcessingAllPendingKeyEvents:(dispatch_block_t)action;

+ (void)_setApplicationBundleIdentifier:(NSString *)bundleIdentifier;
+ (void)_clearApplicationBundleIdentifierTestingOverride;

// Accessibility mode is a single UIProcess-wide value, so these are per-process, not per-view.
+ (BOOL)_isAccessibilityEnabledForTesting;
+ (void)_resetAccessibilityModeForTesting;

- (BOOL)_hasSleepDisabler;
- (WKWebViewAudioRoutingArbitrationStatus)_audioRoutingArbitrationStatus;
- (double)_audioRoutingArbitrationUpdateTime;

- (void)_doAfterActivityStateUpdate:(void (^)(void))completionHandler;

- (BOOL)_hasAudibleMediaActivityForTestingInProcess:(pid_t)processIdentifier;
- (NSNumber *)_suspendMediaPlaybackCounter WK_API_AVAILABLE(macos(12.0), ios(15.0));

- (void)_setPrivateClickMeasurementOverrideTimerForTesting:(BOOL)overrideTimer completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(12.0), ios(15.0));
- (void)_setPrivateClickMeasurementAttributionReportURLsForTesting:(NSURL *)sourceURL destinationURL:(NSURL *)destinationURL completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(12.0), ios(15.0));
- (void)_setPrivateClickMeasurementAttributionTokenPublicKeyURLForTesting:(NSURL *)url completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(12.0), ios(15.0));
- (void)_setPrivateClickMeasurementAttributionTokenSignatureURLForTesting:(NSURL *)url completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(12.0), ios(15.0));
- (void)_setPrivateClickMeasurementAppBundleIDForTesting:(NSString *)appBundleID completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(13.0), ios(16.0));
- (void)_dumpPrivateClickMeasurement:(void(^)(NSString *))completionHandler WK_API_AVAILABLE(macos(13.0), ios(16.0));

- (void)_lastNavigationWasAppInitiated:(void(^)(BOOL))completionHandler;
- (void)_appPrivacyReportTestingData:(void(^)(struct WKAppPrivacyReportTestingData data))completionHandler;
- (void)_clearAppPrivacyReportTestingData:(void(^)(void))completionHandler;

- (void)_createMediaSessionCoordinatorForTesting:(id <_WKMediaSessionCoordinator>)privateCoordinator completionHandler:(void(^)(BOOL))completionHandler;
- (void)_gpuToWebProcessConnectionCountForTesting:(void(^)(NSUInteger))completionHandler WK_API_AVAILABLE(macos(13.0), ios(16.0));
- (void)_runDisplayListDataTestsInGPUProcessWithWebFonts:(NSArray<NSData *> *)webFonts completionHandler:(void(^)(NSArray<NSString *> *failures))completionHandler WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA));

- (void)_isLayerTreeFrozenForTesting:(void (^)(BOOL frozen))completionHandler WK_API_AVAILABLE(macos(13.0), ios(16.0));
- (void)_isLayerTreeFrozenForFrame:(_WKFrameHandle *)frameHandle completionHandler:(void (^)(BOOL frozen))completionHandler WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

- (void)_numberOfLiveDocumentsForTesting:(void (^)(NSUInteger count))completionHandler;
- (void)_enabledJSCTiersForTesting:(void (^)(NSArray<NSString *> *tiers))completionHandler;

- (void)_setDisplayForTesting:(uint32_t)displayID nominalFramesPerSecond:(unsigned)nominalFramesPerSecond;
#if !TARGET_OS_IPHONE
// Behaves as if the refresh rate of the display showing this web view changed. Passing 0 restores the display's actual refresh rate.
- (void)_simulateDisplayRefreshRateChangeForTesting:(unsigned)nominalFramesPerSecond;
#endif
- (void)_preferredRenderingUpdateIntervalsForTesting:(void (^)(NSArray<NSNumber *> *intervalsInMillisecondsForEachWebProcess))completionHandler;

- (void)_computePagesForPrinting:(_WKFrameHandle *)handle completionHandler:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(13.0), ios(16.0));
- (void)_endPrintingForTesting:(void(^)(void))completionHandler;
// Blocks the main thread until the pages have been drawn, as UIKit printing does. Needs printing to have begun.
- (NSData *)_drawPagesToPDFSynchronouslyForTesting:(_WKFrameHandle *)handle pageCount:(NSUInteger)pageCount;
// Waits for the print process with this web view's Lockdown Mode to be ready. Reports 0 if there is no such process.
- (void)_printProcessIdentifierForTesting:(void(^)(pid_t))completionHandler;
- (void)_setPrintProcessIdleTimeoutForTesting:(NSTimeInterval)timeout;
- (void)_setAlwaysUsePrintProcessForRemoteSnapshottingForTesting:(BOOL)alwaysUse;
- (void)_printProcessDrawingCountsForTesting:(void(^)(NSUInteger drawnInPrintProcess, NSUInteger drawnAfterPrintProcessFailed))completionHandler;
@property (nonatomic, readonly, copy) NSString *_printProcessAssertionTypeForTesting;

- (void)_setConnectedToHardwareConsoleForTesting:(BOOL)connected;

- (void)_setSystemPreviewCompletionHandlerForLoadTesting:(void(^)(bool))completionHandler;

@property (nonatomic, readonly) BOOL _isLoggerEnabledForTesting;

- (void)_terminateIdleServiceWorkersForTesting;

- (void)_getNotifyStateForTesting:(NSString *)notificationName completionHandler:(void(^)(NSNumber * _Nullable))completionHandler WK_API_AVAILABLE(macos(15.4), ios(18.4), visionos(2.4));

- (void)_flushScriptSourceProfilerForTesting:(void(^)(void))completionHandler WK_API_AVAILABLE(macos(WK_MAC_TBA), ios(WK_IOS_TBA), visionos(WK_XROS_TBA));

@property (nonatomic, readonly) BOOL _hasAccessibilityActivityForTesting;

+ (NSUInteger)_suspendedRemotePageNetworkActivityCountForTesting;

- (void)_setMediaVolumeForTesting:(float)volume;

- (void)_textFragmentRangesWithCompletionHandlerForTesting:(void(^)(NSArray<NSValue *> *fragmentRanges))completionHandler WK_API_AVAILABLE(macos(26.0), ios(26.0), visionos(26.0));

@property (nonatomic, readonly) CGRect _textIndicatorBoundingRectForTesting;
@property (nonatomic, readonly) NSUInteger _textAnimationIndicatorCountForTesting;
- (void)_setTextIndicatorFadeSuspendedForTesting:(BOOL)suspended;

@property (nonatomic, readonly) _WKRectEdge _fixedContainerEdges;
#if TARGET_OS_IPHONE
@property (nonatomic, readonly) UIColor *_sampledLeftFixedPositionContentColor;
@property (nonatomic, readonly) UIColor *_sampledBottomFixedPositionContentColor;
@property (nonatomic, readonly) UIColor *_sampledRightFixedPositionContentColor;
#else
@property (nonatomic, readonly) NSColor *_sampledLeftFixedPositionContentColor;
@property (nonatomic, readonly) NSColor *_sampledBottomFixedPositionContentColor;
@property (nonatomic, readonly) NSColor *_sampledRightFixedPositionContentColor;
#endif
- (void)_cancelFixedColorExtensionFadeAnimationsForTesting;

- (void)_startMonitoringWheelEventsForTestingWithCompletionHandler:(void(^)(void))completionHandler;
- (void)_waitForWheelEventsToCompleteForTestingWithCompletionHandler:(void(^)(void))completionHandler;
- (void)_waitForWheelEventsAndMomentumToCompleteForTestingWithCompletionHandler:(void(^)(void))completionHandler;

- (unsigned)_forwardedLogsCountForTesting;
- (bool)_receivedLogsDuringLaunchForTesting;

- (void)_modelProcessModelPlayerCountForTesting:(void(^)(NSUInteger))completionHandler;
@property (nonatomic, nullable, copy, setter=_setModelRenderingStrategyForTesting:) NSString *_modelRenderingStrategyForTesting;
- (void)_addModelRenderingStrategyObserverForTesting:(id)observer;
- (void)_removeModelRenderingStrategyObserverForTesting:(id)observer;
@property (nonatomic, readonly) NSArray<NSDictionary<NSString *, id> *> *_modelPresentationsForTesting;

- (NSString *)_webContentProcessVariantForFrame:(nullable _WKFrameHandle *)frameHandle;

#if defined(ENABLE_THREADED_ANIMATIONS) && ENABLE_THREADED_ANIMATIONS
- (NSString *)_animationStackForLayerWithIDInMainFrame:(unsigned long long)layerID;
- (NSString *)_animationStackForLayerWithID:(unsigned long long)layerID processID:(uint64_t)processID;
- (NSString *)_progressBasedTimelinesForScrollingNodeID:(uint64_t)scrollingNodeID processID:(uint64_t)processID;
- (NSString *)_monotonicTimelinesForProcessID:(uint64_t)processID;
- (bool)_schedulesUpdatesForMonotonicAnimations;
#endif
- (bool)_displayLinkWantsHighFrameRate;

- (void)_lastPageLoadNetworkActivityCompletionCodeForTesting:(void(^)(NSNumber * _Nullable completionCode))completionHandler;

// Runs the handler when the UI process decides whether a navigation response swaps processes.
// The handler must call sendReply to send the decision to the network process.
- (void)_setNavigationResponseProcessSwapReplyHandlerForTesting:(NS_SWIFT_UI_ACTOR void (^ _Nullable)(_WKNavigationResponseProcessSwapDecision decision, void (^sendReply)(void)))handler;

- (void)_topDocumentURLsInBackForwardCacheAtIndexForTesting:(NSInteger)relativeIndex completionHandler:(void(^)(NSArray<NSURL *> *topDocumentURLs))completionHandler;

#if TARGET_OS_IPHONE
+ (void)_setVisibilityEndowmentForTesting:(BOOL)isVisible;
#endif

#if defined(ENABLE_HORIZONTAL_BANNER_VIEW_OVERLAYS) && ENABLE_HORIZONTAL_BANNER_VIEW_OVERLAYS
- (void)_enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting;
- (void)_disableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting;
- (void)_clearColorExtensionBehaviorOverridesForHorizontalBannerViewOverlaysForTesting;
#endif

- (void)_setSiteIsolationPageLoadTelemetryDelayForTesting:(NSTimeInterval)delay;
@property (nonatomic, readonly) BOOL _isSiteIsolationPageLoadTelemetryScheduledForTesting;

@end

typedef NS_ENUM(NSInteger, _WKMediaSessionReadyState) {
    WKMediaSessionReadyStateHaveNothing,
    WKMediaSessionReadyStateHaveMetadata,
    WKMediaSessionReadyStateHaveCurrentData,
    WKMediaSessionReadyStateHaveFutureData,
    WKMediaSessionReadyStateHaveEnoughData
};

typedef NS_ENUM(NSInteger, _WKMediaSessionPlaybackState) {
    WKMediaSessionPlaybackStateNone,
    WKMediaSessionPlaybackStatePaused,
    WKMediaSessionPlaybackStatePlaying
};

typedef NS_ENUM(NSInteger, _WKMediaSessionCoordinatorState) {
    WKMediaSessionCoordinatorStateWaiting,
    WKMediaSessionCoordinatorStateJoined,
    WKMediaSessionCoordinatorStateClosed
};

struct _WKMediaPositionState {
    double duration;
    double playbackRate;
    double position;
};

@protocol _WKMediaSessionCoordinatorDelegate <NSObject>
- (void)seekSessionToTime:(double)time withCompletion:(void(^)(BOOL))completionHandler;
- (void)playSessionWithCompletion:(void(^)(BOOL))completionHandler;
- (void)pauseSessionWithCompletion:(void(^)(BOOL))completionHandler;
- (void)setSessionTrack:(NSString*)trackIdentifier withCompletion:(void(^)(BOOL))completionHandler;
- (void)coordinatorStateChanged:(_WKMediaSessionCoordinatorState)state;
@end

@protocol _WKMediaSessionCoordinator <NSObject>
@property (nullable, weak) id <_WKMediaSessionCoordinatorDelegate> delegate;
@property (nonatomic, readonly) NSString * _Nonnull identifier;
- (void)joinWithCompletion:(void(^ _Nonnull)(BOOL))completionHandler;
- (void)leave;
- (void)seekTo:(double)time withCompletion:(void(^ _Nonnull)(BOOL))completionHandler;
- (void)playWithCompletion:(void(^ _Nonnull)(BOOL))completionHandler;
- (void)pauseWithCompletion:(void(^ _Nonnull)(BOOL))completionHandler;
- (void)setTrack:(NSString *_Nonnull)trackIdentifier withCompletion:(void(^ _Nonnull)(BOOL))completionHandler;
- (void)positionStateChanged:(struct _WKMediaPositionState * _Nullable)state;
- (void)readyStateChanged:(_WKMediaSessionReadyState)state;
- (void)playbackStateChanged:(_WKMediaSessionPlaybackState)state;
- (void)trackIdentifierChanged:(NSString *)trackIdentifier;
@end

WK_EXTERN
@interface _WKNowPlayingMetadata : NSObject
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *artist;
@property (nonatomic, copy) NSString *album;
@property (nonatomic, copy) NSString *sourceApplicationIdentifier;
@end

NS_ASSUME_NONNULL_END
