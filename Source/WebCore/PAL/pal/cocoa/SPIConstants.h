/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <wtf/Platform.h>

#if PLATFORM(COCOA)

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CGBase.h>
#include <limits>
#include <sys/types.h>

#ifdef __OBJC__
#import <Foundation/NSString.h>
#endif

// WebKit-owned copies of constants that system frameworks only export as SPI.
// Using these copies instead of the framework symbols means WebKit doesn't link
// against (or soft-link) SPI just to get at a constant value.
//
// Each copy must keep the exact value of the framework constant it mirrors.
// TestWebKitAPI's SPIConstants test looks up every framework symbol at runtime
// and fails if a copy no longer matches, so update that test when adding,
// changing or removing a constant here.

namespace PAL {

// MARK: - ApplePushService

#ifdef __OBJC__
static NSString * const APSEnvironmentProduction = @"production";
#endif

// MARK: - AppSSO

#ifdef __OBJC__
static NSString * const SOAuthorizationOptionInitiatingAction = @"initiatingAction";
static NSString * const SOAuthorizationOptionInitiatorOrigin = @"initiatorOrigin";
static NSString * const SOAuthorizationOptionUserActionInitiated = @"userActionInitiated";
static NSString * const SOErrorDomain = @"com.apple.AppSSO.AuthorizationError";
#endif

// MARK: - AuthenticationServicesCore

#ifdef __OBJC__
static NSString * const ASCAuthorizationErrorDomain = @"com.apple.AuthenticationServicesCore.AuthorizationError";
#endif

// MARK: - AXRuntime

#ifdef __OBJC__
static NSString * const UIAccessibilityAcceptedInlineTextCompletion = @"UIAccessibilityAcceptedInlineTextCompletion";
static NSString * const UIAccessibilityInlineTextCompletion = @"UIAccessibilityInlineTextCompletion";
static NSString * const UIAccessibilityTokenAttachment = @"UIAccessibilityTokenAttachment";
static NSString * const UIAccessibilityTokenBlockquoteLevel = @"UIAccessibilityTokenBlockquoteLevel";
static NSString * const UIAccessibilityTokenBold = @"UIAccessibilityTokenBold";
static NSString * const UIAccessibilityTokenFontFamily = @"UIAccessibilityTokenFontFamily";
static NSString * const UIAccessibilityTokenFontName = @"UIAccessibilityTokenFontName";
static NSString * const UIAccessibilityTokenFontSize = @"UIAccessibilityTokenFontSize";
static NSString * const UIAccessibilityTokenItalic = @"UIAccessibilityTokenItalic";
static NSString * const UIAccessibilityTokenLanguage = @"UIAccessibilityTokenLanguage";
static NSString * const UIAccessibilityTokenUnderline = @"UIAccessibilityTokenUnderline";
#endif

// MARK: - CFNetwork

static const CFStringRef _kCFStreamSocketSetNoDelay = CFSTR("_kCFStreamSocketSetNoDelay");
static const CFStringRef _kCFURLCachePartitionKey = CFSTR("_kCFURLCachePartitionKey");
static const CFStringRef _kCFURLConnectionPropertyShouldSniff = CFSTR("_kCFURLConnectionPropertyShouldSniff");
static const CFStringRef _kCFURLStorageSessionIsPrivate = CFSTR("kCFURLStorageSessionIsPrivate");
static const CFStringRef kCFHTTPCookieLocalFileDomain = CFSTR(".^filecookies^");
static const CFStringRef kCFStreamPropertyCONNECTAdditionalHeaders = CFSTR("kCFStreamPropertyCONNECTAdditionalHeaders");
static const CFStringRef kCFStreamPropertyCONNECTProxy = CFSTR("kCFStreamPropertyCONNECTProxy");
static const CFStringRef kCFStreamPropertyCONNECTProxyHost = CFSTR("kCFStreamPropertyCONNECTProxyHost");
static const CFStringRef kCFStreamPropertyCONNECTProxyPort = CFSTR("kCFStreamPropertyCONNECTProxyPort");
static const CFStringRef kCFStreamPropertyCONNECTResponse = CFSTR("kCFStreamPropertyCONNECTResponse");
static const CFStringRef kCFStreamPropertySourceApplication = CFSTR("kCFStreamPropertySourceApplication");
static const CFStringRef kCFStreamSocketSecurityLevelTLSv1_2 = CFSTR("kCFStreamSocketSecurityLevelTLSv1_2");
static const CFStringRef kCFURLRequestAllowAllPOSTCaching = CFSTR("kCFURLRequestAllowAllPOSTCaching");

// MARK: - CoreGraphics

static const CFStringRef kCGConstrainedDynamicRange = CFSTR("kCGConstrainedDynamicRange");
static const CFStringRef kCGContentEDRStrength = CFSTR("kCGContentEDRStrength");
static const CFStringRef kCGDataProviderHasHighLatency = CFSTR("kCGDataProviderHasHighLatency");
static constexpr off_t kCGDataProviderIndeterminateSize = std::numeric_limits<off_t>::max();
static const CFStringRef kCGGradientInterpolatesPremultiplied = CFSTR("kCGGradientInterpolatesPremultiplied");

// MARK: - CoreText

static const CFStringRef kCTFontContentSizeCategoryL = CFSTR("UICTContentSizeCategoryL");
static const CFStringRef kCTFontCSSFamilyCursive = CFSTR("cursive");
static const CFStringRef kCTFontCSSFamilyFantasy = CFSTR("fantasy");
static const CFStringRef kCTFontCSSFamilyMonospace = CFSTR("monospace");
static const CFStringRef kCTFontCSSFamilySansSerif = CFSTR("sans-serif");
static const CFStringRef kCTFontCSSFamilySerif = CFSTR("serif");
static const CFStringRef kCTFontCSSWeightAttribute = CFSTR("CTFontCSSWeightAttribute");
static const CFStringRef kCTFontCSSWidthAttribute = CFSTR("CTFontCSSWidthAttribute");
static const CFStringRef kCTFontDescriptorTextStyleAttribute = CFSTR("NSCTFontUIUsageAttribute");
static const CFStringRef kCTFontFallbackOptionAttribute = CFSTR("NSCTFontFallbackOptionAttribute");
static const CFStringRef kCTFontGradeTrait = CFSTR("NSCTFontGradeTrait");
static const CFStringRef kCTFontIgnoreLegibilityWeightAttribute = CFSTR("CTFontIgnoreLegibilityWeightAttribute");
static const CFStringRef kCTFontPaletteAttribute = CFSTR("CTFontPaletteAttribute");
static const CFStringRef kCTFontPaletteColorsAttribute = CFSTR("CTFontPaletteColorsAttribute");
static const CFStringRef kCTFontPostScriptNameAttribute = CFSTR("NSCTFontPostScriptNameAttribute");
static const CFStringRef kCTFontReferenceURLAttribute = CFSTR("NSCTFontReferenceURLAttribute");
static const CFStringRef kCTFontSizeCategoryAttribute = CFSTR("NSCTFontSizeCategoryAttribute");
static const CFStringRef kCTFontTrackAttribute = CFSTR("NSCTFontTrackAttribute");
static const CFStringRef kCTFontUIFontDesignDefault = CFSTR("NSCTFontUIFontDesignDefault");
static const CFStringRef kCTFontUIFontDesignMonospaced = CFSTR("NSCTFontUIFontDesignMonospaced");
static const CFStringRef kCTFontUIFontDesignRounded = CFSTR("NSCTFontUIFontDesignRounded");
static const CFStringRef kCTFontUIFontDesignSerif = CFSTR("NSCTFontUIFontDesignSerif");
static const CFStringRef kCTFontUIFontDesignTrait = CFSTR("NSCTFontUIFontDesignTrait");
static const CFStringRef kCTFontUnscaledTrackingAttribute = CFSTR("NSCTFontUnscaledTrackingAttribute");
static const CFStringRef kCTFontUserInstalledAttribute = CFSTR("NSCTFontUserInstalledAttribute");
static constexpr CGFloat kCTFontWeightBlack = 0.62f;
static constexpr CGFloat kCTFontWeightBold = 0.4f;
static constexpr CGFloat kCTFontWeightHeavy = 0.56f;
static constexpr CGFloat kCTFontWeightLight = -0.4f;
static constexpr CGFloat kCTFontWeightMedium = 0.23f;
static constexpr CGFloat kCTFontWeightRegular = 0;
static constexpr CGFloat kCTFontWeightSemibold = 0.3f;
static constexpr CGFloat kCTFontWeightThin = -0.6f;
static constexpr CGFloat kCTFontWeightUltraLight = -0.8f;
static constexpr CGFloat kCTFontWidthCondensed = -0.2;
static constexpr CGFloat kCTFontWidthExpanded = 0.2;
static constexpr CGFloat kCTFontWidthExtraCompressed = -0.4;
static constexpr CGFloat kCTFontWidthExtraCondensed = -0.3;
static constexpr CGFloat kCTFontWidthExtraExpanded = 0.3;
static constexpr CGFloat kCTFontWidthSemiCondensed = -0.1;
static constexpr CGFloat kCTFontWidthSemiExpanded = 0.1;
static constexpr CGFloat kCTFontWidthStandard = 0;
static constexpr CGFloat kCTFontWidthUltraCompressed = -0.5;
static const CFStringRef kCTUIFontTextStyleBody = CFSTR("UICTFontTextStyleBody");
static const CFStringRef kCTUIFontTextStyleCaption1 = CFSTR("UICTFontTextStyleCaption1");
static const CFStringRef kCTUIFontTextStyleCaption2 = CFSTR("UICTFontTextStyleCaption2");
static const CFStringRef kCTUIFontTextStyleFootnote = CFSTR("UICTFontTextStyleFootnote");
static const CFStringRef kCTUIFontTextStyleHeadline = CFSTR("UICTFontTextStyleHeadline");
static const CFStringRef kCTUIFontTextStyleShortBody = CFSTR("UICTFontTextStyleShortBody");
static const CFStringRef kCTUIFontTextStyleShortCaption1 = CFSTR("UICTFontTextStyleShortCaption1");
static const CFStringRef kCTUIFontTextStyleShortFootnote = CFSTR("UICTFontTextStyleShortFootnote");
static const CFStringRef kCTUIFontTextStyleShortHeadline = CFSTR("UICTFontTextStyleShortHeadline");
static const CFStringRef kCTUIFontTextStyleShortSubhead = CFSTR("UICTFontTextStyleShortSubhead");
static const CFStringRef kCTUIFontTextStyleSubhead = CFSTR("UICTFontTextStyleSubhead");
static const CFStringRef kCTUIFontTextStyleTallBody = CFSTR("UICTFontTextStyleTallBody");
static const CFStringRef kCTUIFontTextStyleTitle0 = CFSTR("UICTFontTextStyleTitle0");
static const CFStringRef kCTUIFontTextStyleTitle1 = CFSTR("UICTFontTextStyleTitle1");
static const CFStringRef kCTUIFontTextStyleTitle2 = CFSTR("UICTFontTextStyleTitle2");
static const CFStringRef kCTUIFontTextStyleTitle3 = CFSTR("UICTFontTextStyleTitle3");
static const CFStringRef kCTUIFontTextStyleTitle4 = CFSTR("UICTFontTextStyleTitle4");

// MARK: - CoreVideo

static const CFStringRef kCVPixelBufferPreferRealTimeCacheModeIfEveryoneDoesKey = CFSTR("PreferRealTimeCacheModeIfEveryoneDoes");

// MARK: - DataDetectorsCore

static const CFStringRef DDBinderEmailKey = CFSTR("Email");
static const CFStringRef DDBinderFlightInformationKey = CFSTR("FlightInformation");
static const CFStringRef DDBinderGenericURLKey = CFSTR("GenericURL");
static const CFStringRef DDBinderHttpURLKey = CFSTR("HttpURL");
static const CFStringRef DDBinderMailURLKey = CFSTR("MailURL");
static const CFStringRef DDBinderParsecSourceKey = CFSTR("Parsec");
static const CFStringRef DDBinderSignatureBlockKey = CFSTR("SignatureBlock");
static const CFStringRef DDBinderTrackingNumberKey = CFSTR("TrackingNumber");
static const CFStringRef DDBinderWebURLKey = CFSTR("WebURL");
static constexpr CFIndex DDScannerCopyResultsOptionsForPassiveUse = 1989;

// MARK: - DataDetectorsUI

#ifdef __OBJC__
static NSString * const kDataDetectorsLeadingText = @"LeadingText";
static NSString * const kDataDetectorsReferenceDateKey = @"ReferenceDate";
static NSString * const kDataDetectorsTrailingText = @"TrailingText";
static NSString * const kDDContextMenuWantsPreviewKey = @"kDDContextMenuWantsPreviewKey";
#endif

// MARK: - FrontBoardServices

#ifdef __OBJC__
static NSString * const FBSActivateForEventOptionTypeBackgroundContentFetching = @"__BGContentFetching";
static NSString * const FBSOpenApplicationOptionKeyActivateForEvent = @"__ActivateForEvent";
static NSString * const FBSOpenApplicationOptionKeyPayloadOptions = @"__PayloadOptions";
static NSString * const FBSOpenApplicationOptionKeyPayloadURL = @"__PayloadURL";
#endif

// MARK: - GraphicsServices

static constexpr const char* kGSEventHardwareKeyboardAvailabilityChangedNotification = "GSEventHardwareKeyboardAttached";

// MARK: - ImageIO

static const CFStringRef kCGImageSourceShouldPreferRGB32 = CFSTR("kCGImageSourceShouldPreferRGB32");
static const CFStringRef kCGImageSourceSkipMetadata = CFSTR("kCGImageSourceSkipMetadata");
static const CFStringRef kCGImageSourceUseHardwareAcceleration = CFSTR("kCGImageSourceUseHardwareAcceleration");

// MARK: - IOSurfaceAccelerator

static const CFStringRef kIOSurfaceAcceleratorUnwireSurfaceKey = CFSTR("UnwireSurface");

// MARK: - libAccessibility

static const CFStringRef kAXSAccessibilityPreferenceDomain = CFSTR("com.apple.Accessibility");
static const CFStringRef kAXSApplicationAccessibilityEnabledNotification = CFSTR("com.apple.accessibility.application.status");
static const CFStringRef kAXSDarkenSystemColorsEnabledNotification = CFSTR("com.apple.accessibility.darken.system.colors");
static const CFStringRef kAXSEnhanceTextLegibilityChangedNotification = CFSTR("com.apple.accessibility.text.legibility.status");
static const CFStringRef kAXSFullKeyboardAccessEnabledNotification = CFSTR("com.apple.accessibility.fullkeyboardaccess.status");
static const CFStringRef kAXSIncreaseButtonLegibilityNotification = CFSTR("com.apple.accessibility.increase.button.legibility");
static const CFStringRef kAXSInvertColorsEnabledNotification = CFSTR("com.apple.accessibility.wob.status");
static const CFStringRef kAXSReduceMotionChangedNotification = CFSTR("com.apple.accessibility.reduce.motion.status");

// MARK: - libxpc

static constexpr const char* XPC_ACTIVITY_RANDOM_INITIAL_DELAY = "RandomInitialDelay";
static constexpr const char* XPC_ACTIVITY_REQUIRE_NETWORK_CONNECTIVITY = "RequireNetworkConnectivity";

// MARK: - ManagedConfiguration

#ifdef __OBJC__
static NSString * const MCFeatureDefinitionLookupAllowed = @"allowDefinitionLookup";
#endif

// MARK: - MediaExperience

#ifdef __OBJC__
static NSString * const AVController_RouteDescriptionKey_AVAudioRouteName = @"AVAudioRouteName";
static NSString * const AVController_RouteDescriptionKey_RouteCurrentlyPicked = @"RouteCurrentlyPicked";
static NSString * const AVController_RouteDescriptionKey_RouteName = @"RouteName";
static NSString * const AVSystemController_PIDToInheritApplicationStateFrom = @"AVSystemController_PIDToInheritApplicationStateFrom";
static NSString * const AVSystemController_ServerConnectionDiedNotification = @"ServerConnectionDiedNotification";
#endif

// MARK: - MediaRemote

static const CFStringRef kMRMediaRemoteNowPlayingInfoAlbum = CFSTR("kMRMediaRemoteNowPlayingInfoAlbum");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtist = CFSTR("kMRMediaRemoteNowPlayingInfoArtist");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtworkData = CFSTR("kMRMediaRemoteNowPlayingInfoArtworkData");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtworkDataHeight = CFSTR("kMRMediaRemoteNowPlayingInfoArtworkDataHeight");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtworkDataWidth = CFSTR("kMRMediaRemoteNowPlayingInfoArtworkDataWidth");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtworkIdentifier = CFSTR("kMRMediaRemoteNowPlayingInfoArtworkIdentifier");
static const CFStringRef kMRMediaRemoteNowPlayingInfoArtworkMIMEType = CFSTR("kMRMediaRemoteNowPlayingInfoArtworkMIMEType");
static const CFStringRef kMRMediaRemoteNowPlayingInfoDuration = CFSTR("kMRMediaRemoteNowPlayingInfoDuration");
static const CFStringRef kMRMediaRemoteNowPlayingInfoElapsedTime = CFSTR("kMRMediaRemoteNowPlayingInfoElapsedTime");
static const CFStringRef kMRMediaRemoteNowPlayingInfoPlaybackRate = CFSTR("kMRMediaRemoteNowPlayingInfoPlaybackRate");
static const CFStringRef kMRMediaRemoteNowPlayingInfoTitle = CFSTR("kMRMediaRemoteNowPlayingInfoTitle");
static const CFStringRef kMRMediaRemoteNowPlayingInfoUniqueIdentifier = CFSTR("kMRMediaRemoteNowPlayingInfoUniqueIdentifier");
static const CFStringRef kMRMediaRemoteOptionPlaybackPosition = CFSTR("kMRMediaRemoteOptionPlaybackPosition");
static const CFStringRef kMRMediaRemoteOptionSkipInterval = CFSTR("kMRMediaRemoteOptionSkipInterval");

// MARK: - MediaToolbox

static const CFStringRef kMTSupportNotification_ShouldPlayHDRVideoChanged = CFSTR("com.apple.coremedia.shouldPlayHDRVideoChanged");

// MARK: - MobileKeyBag

static constexpr const char* kMobileKeyBagLockStatusNotifyToken = "com.apple.mobile.keybagd.lock_status";

// MARK: - PassKitCore

static constexpr CGFloat PKApplePayButtonDefaultCornerRadius = 4;

// MARK: - QuartzCore

#ifdef __OBJC__
static NSString * const kCAContentsFormatRGBA10XR = @"RGBA10XR";
static NSString * const kCAContextDisplayId = @"displayId";
static NSString * const kCAContextIgnoresHitTest = @"ignoresHitTest";
static NSString * const kCAContextSecure = @"secure";
static NSString * const kCAFilterColorBlendMode = @"colorBlendMode";
static NSString * const kCAFilterColorBurnBlendMode = @"colorBurnBlendMode";
static NSString * const kCAFilterColorDodgeBlendMode = @"colorDodgeBlendMode";
static NSString * const kCAFilterColorHueRotate = @"colorHueRotate";
static NSString * const kCAFilterColorMatrix = @"colorMatrix";
static NSString * const kCAFilterColorMonochrome = @"colorMonochrome";
static NSString * const kCAFilterColorSaturate = @"colorSaturate";
static NSString * const kCAFilterDarkenBlendMode = @"darkenBlendMode";
static NSString * const kCAFilterDifferenceBlendMode = @"differenceBlendMode";
static NSString * const kCAFilterExclusionBlendMode = @"exclusionBlendMode";
static NSString * const kCAFilterGaussianBlur = @"gaussianBlur";
static NSString * const kCAFilterHardLightBlendMode = @"hardLightBlendMode";
static NSString * const kCAFilterHueBlendMode = @"hueBlendMode";
static NSString * const kCAFilterInputColorMatrix = @"inputColorMatrix";
static NSString * const kCAFilterLightenBlendMode = @"lightenBlendMode";
static NSString * const kCAFilterLuminosityBlendMode = @"luminosityBlendMode";
static NSString * const kCAFilterMultiplyBlendMode = @"multiplyBlendMode";
static NSString * const kCAFilterOverlayBlendMode = @"overlayBlendMode";
static NSString * const kCAFilterPlusD = @"plusD";
static NSString * const kCAFilterPlusL = @"plusL";
static NSString * const kCAFilterSaturationBlendMode = @"saturationBlendMode";
static NSString * const kCAFilterScreenBlendMode = @"screenBlendMode";
static NSString * const kCAFilterSoftLightBlendMode = @"softLightBlendMode";
static NSString * const kCAFilterVibrantColorMatrix = @"vibrantColorMatrix";
#endif

// MARK: - QuickLookUICore

static const CFStringRef kQLPreviewOptionPasswordKey = CFSTR("Password");

// MARK: - RunningBoardServices

static constexpr CFTimeInterval RBSProcessTimeLimitationNone = -1;

// MARK: - Security

static const CFStringRef kSecCodeInfoUnique = CFSTR("unique");

// MARK: - SymptomAnalytics

#ifdef __OBJC__
static NSString * const kSymptomAnalyticsServiceDomainTrackingClearHistoryBundleIDs = @"clearHistoryBundleIDs";
static NSString * const kSymptomAnalyticsServiceDomainTrackingClearHistoryEndDate = @"clearHistoryEndDate";
static NSString * const kSymptomAnalyticsServiceDomainTrackingClearHistoryKey = @"clearHistory";
static NSString * const kSymptomAnalyticsServiceDomainTrackingClearHistoryStartDate = @"clearHistoryStartDate";
static NSString * const kSymptomAnalyticsServiceEndpoint = @"com.apple.symptom_analytics";
#endif

// MARK: - TCC

static const CFStringRef kTCCServiceCamera = CFSTR("kTCCServiceCamera");
static const CFStringRef kTCCServiceMicrophone = CFSTR("kTCCServiceMicrophone");
static const CFStringRef kTCCServicePhotos = CFSTR("kTCCServicePhotos");
static const CFStringRef kTCCServiceWebKitIntelligentTrackingPrevention = CFSTR("kTCCServiceWebKitIntelligentTrackingPrevention");

// MARK: - UIFoundation

#ifdef __OBJC__
static NSString * const NSAuthorDocumentAttribute = @"NSAuthorDocumentAttribute";
static NSString * const NSBaseURLDocumentOption = @"BaseURL";
static NSString * const NSCommentDocumentAttribute = @"NSCommentDocumentAttribute";
static NSString * const NSCompanyDocumentAttribute = @"NSCompanyDocumentAttribute";
static NSString * const NSConvertedDocumentAttribute = @"Converted";
static NSString * const NSCopyrightDocumentAttribute = @"NSCopyrightDocumentAttribute";
static NSString * const NSCreationTimeDocumentAttribute = @"NSCreationTimeDocumentAttribute";
static NSString * const NSDisplayNameDocumentAttribute = @"NSDisplayNameDocumentAttribute";
static NSString * const NSEditorDocumentAttribute = @"NSEditorDocumentAttribute";
static NSString * const NSGeneratorDocumentAttribute = @"NSGeneratorDocumentAttribute";
static NSString * const NSKeywordsDocumentAttribute = @"NSKeywordsDocumentAttribute";
static NSString * const NSModificationTimeDocumentAttribute = @"NSModificationTimeDocumentAttribute";
static NSString * const NSNoIndexDocumentAttribute = @"NSNoIndexDocumentAttribute";
static NSString * const NSSubjectDocumentAttribute = @"NSSubjectDocumentAttribute";
static NSString * const NSTextEncodingNameDocumentOption = @"TextEncodingName";
static NSString * const NSTextSizeMultiplierDocumentOption = @"TextSizeMultiplier";
static NSString * const NSTimeoutDocumentOption = @"Timeout";
static NSString * const NSWebPreferencesDocumentOption = @"WebPreferences";
static NSString * const NSWebResourceLoadDelegateDocumentOption = @"WebResourceLoadDelegate";
#endif

// MARK: - UIKitCore

static constexpr CGFloat UITextEffectsBeneathStatusBarWindowLevel = 10;

#ifdef __OBJC__
static NSString * const _UISceneDidCompleteSystemSnapshotSequence = @"UISceneDidCompleteSystemSnapshotSequence";
static NSString * const _UISceneWillBeginSystemSnapshotSequence = @"UISceneWillBeginSystemSnapshotSequence";
static NSString * const _UIWindowSceneEnhancedWindowingModeChanged = @"_UIWindowSceneEnhancedWindowingModeChanged";
static NSString * const UIBacklightLevelChangedNotification = @"UIBacklightLevelChangedNotification";
static NSString * const UIKeyboardPrivateDidRequestDismissalNotification = @"UIKeyboardPrivateDidRequestDismissalNotification";
static NSString * const UIPresentationControllerDismissalTransitionDidEndCompletedKey = @"UIPresentationControllerDismissalTransitionDidEndCompletedKey";
static NSString * const UIPresentationControllerDismissalTransitionDidEndNotification = @"UIPresentationControllerDismissalTransitionDidEndNotification";
static NSString * const UIPreviewDataAttachmentIndex = @"UIPreviewDataAttachmentIndex";
static NSString * const UIPreviewDataAttachmentList = @"UIPreviewDataAttachmentList";
static NSString * const UIPreviewDataAttachmentListIsContentManaged = @"UIPreviewDataAttachmentListIsContentManaged";
static NSString * const UIPreviewDataDDContext = @"UIPreviewDataDDContext";
static NSString * const UIPreviewDataDDResult = @"UIPreviewDataDDResult";
static NSString * const UIPreviewDataLink = @"UIPreviewDataLink";
static NSString * const UIWindowDidMoveToScreenNotification = @"UIWindowDidMoveToScreenNotification";
static NSString * const UIWindowDidRotateNotification = @"UIWindowDidRotateNotification";
static NSString * const UIWindowNewScreenUserInfoKey = @"UIWindowNewScreenUserInfoKey";
static NSString * const UIWindowWillRotateNotification = @"UIWindowWillRotateNotification";
#endif

// MARK: - VideoToolbox

static const CFStringRef kVTDecoderCapability_ChromaSubsampling = CFSTR("VTChromaSubsampling");
static const CFStringRef kVTDecoderCapability_ColorDepth = CFSTR("VTColorDepth");
static const CFStringRef kVTDecoderCodecCapability_PerProfileSupport = CFSTR("VTPerProfileSupport");
static const CFStringRef kVTDecoderCodecCapability_SupportedProfiles = CFSTR("VTSupportedProfiles");
static const CFStringRef kVTDecoderProfileCapability_IsHardwareAccelerated = CFSTR("VTIsHardwareAccelerated");
static const CFStringRef kVTDecoderProfileCapability_MaxDecodeLevel = CFSTR("VTMaxDecodeLevel");
static const CFStringRef kVTDecoderProfileCapability_MaxHDRPlaybackLevel = CFSTR("VTMaxHDRPlaybackLevel");
static const CFStringRef kVTDecoderProfileCapability_MaxPlaybackLevel = CFSTR("VTMaxPlaybackLevel");
static const CFStringRef kVTDolbyVisionDecoderCapability_IsHardwareAccelerated = CFSTR("VTDoViIsHardwareAccelerated");
static const CFStringRef kVTDolbyVisionDecoderCapability_SupportedLevels = CFSTR("VTDoViSupportedLevels");
static const CFStringRef kVTDolbyVisionDecoderCapability_SupportedProfiles = CFSTR("VTDoViSupportedProfiles");
static const CFStringRef kVTHEVCDecoderCapability_PerProfileSupport = CFSTR("VTPerProfileSupport");
static const CFStringRef kVTHEVCDecoderCapability_SupportedProfiles = CFSTR("VTSupportedProfiles");
static const CFStringRef kVTHEVCDecoderProfileCapability_IsHardwareAccelerated = CFSTR("VTIsHardwareAccelerated");
static const CFStringRef kVTHEVCDecoderProfileCapability_MaxDecodeLevel = CFSTR("VTMaxDecodeLevel");
static const CFStringRef kVTHEVCDecoderProfileCapability_MaxPlaybackLevel = CFSTR("VTMaxPlaybackLevel");
static const CFStringRef kVTImageRotationPropertyKey_EnableHighSpeedTransfer = CFSTR("RotationEnableHighSpeedTransfer");
static const CFStringRef kVTPixelTransferPropertyKey_EnableHardwareAcceleratedTransfer = CFSTR("EnableHardwareAcceleratedTransfer");
static const CFStringRef kVTPixelTransferPropertyKey_EnableHighSpeedTransfer = CFSTR("EnableHighSpeedTransfer");

// MARK: - WebPrivacy

#ifdef __OBJC__
static NSString * const WPNotificationUserInfoResourceTypeKey = @"ResourceType";
static NSString * const WPResourceDataChangedNotificationName = @"WPResourceDataChangedNotificationName";
#endif

} // namespace PAL

#endif // PLATFORM(COCOA)
