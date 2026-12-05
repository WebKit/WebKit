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

#import "config.h"

#if PLATFORM(COCOA)

#import <dlfcn.h>
#import <pal/cocoa/SPIConstants.h>
#import <type_traits>

// pal/cocoa/SPIConstants.h holds WebKit-owned copies of constants that system frameworks
// only export as SPI. These tests look up each original framework symbol at runtime and
// check that the copy still has the same value. Symbols that the framework doesn't export
// on the current OS are skipped.

namespace TestWebKitAPI {

static const void* lookUpSystemSymbol(const char* imagePath, const char* symbolName)
{
    void* image = dlopen(imagePath, RTLD_LAZY | RTLD_LOCAL);
    if (!image)
        return nullptr;
    return dlsym(image, symbolName);
}

static void expectMatchesSystemValue(const char* imagePath, const char* symbolName, CFStringRef copy)
{
    auto* systemValue = static_cast<const CFStringRef*>(lookUpSystemSymbol(imagePath, symbolName));
    if (!systemValue)
        return;
    EXPECT_TRUE(*systemValue && CFEqual(*systemValue, copy)) << symbolName << ": system value is \"" << [(__bridge NSString *)*systemValue UTF8String] << "\" but WebKit's copy is \"" << [(__bridge NSString *)copy UTF8String] << "\"";
}

static void expectMatchesSystemValue(const char* imagePath, const char* symbolName, NSString *copy)
{
    expectMatchesSystemValue(imagePath, symbolName, (__bridge CFStringRef)copy);
}

static void expectMatchesSystemValue(const char* imagePath, const char* symbolName, const char* copy)
{
    auto* systemValue = static_cast<const char* const*>(lookUpSystemSymbol(imagePath, symbolName));
    if (!systemValue)
        return;
    EXPECT_STREQ(*systemValue, copy) << symbolName;
}

template<typename T> requires std::is_arithmetic_v<T>
static void expectMatchesSystemValue(const char* imagePath, const char* symbolName, T copy)
{
    auto* systemValue = static_cast<const T*>(lookUpSystemSymbol(imagePath, symbolName));
    if (!systemValue)
        return;
    EXPECT_EQ(*systemValue, copy) << symbolName;
}

#define EXPECT_MATCHES_SYSTEM_VALUE(imagePath, name) expectMatchesSystemValue(imagePath, #name, PAL::name)

TEST(SPIConstants, ApplePushService)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/ApplePushService.framework/ApplePushService";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, APSEnvironmentProduction);
}

TEST(SPIConstants, AppSSO)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/AppSSO.framework/AppSSO";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, SOAuthorizationOptionInitiatingAction);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, SOAuthorizationOptionInitiatorOrigin);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, SOAuthorizationOptionUserActionInitiated);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, SOErrorDomain);
}

TEST(SPIConstants, AuthenticationServicesCore)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/AuthenticationServicesCore.framework/AuthenticationServicesCore";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, ASCAuthorizationErrorDomain);
}

TEST(SPIConstants, AXRuntime)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/AXRuntime.framework/AXRuntime";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityAcceptedInlineTextCompletion);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityInlineTextCompletion);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenAttachment);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenBlockquoteLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenBold);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenFontFamily);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenFontName);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenFontSize);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenItalic);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenLanguage);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIAccessibilityTokenUnderline);
}

TEST(SPIConstants, CFNetwork)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/CFNetwork.framework/CFNetwork";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _kCFStreamSocketSetNoDelay);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _kCFURLCachePartitionKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _kCFURLConnectionPropertyShouldSniff);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _kCFURLStorageSessionIsPrivate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFHTTPCookieLocalFileDomain);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertyCONNECTAdditionalHeaders);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertyCONNECTProxy);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertyCONNECTProxyHost);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertyCONNECTProxyPort);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertyCONNECTResponse);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamPropertySourceApplication);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFStreamSocketSecurityLevelTLSv1_2);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCFURLRequestAllowAllPOSTCaching);
}

TEST(SPIConstants, CoreGraphics)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGConstrainedDynamicRange);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGContentEDRStrength);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGDataProviderHasHighLatency);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGDataProviderIndeterminateSize);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGGradientInterpolatesPremultiplied);
}

TEST(SPIConstants, CoreText)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/CoreText.framework/CoreText";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontContentSizeCategoryL);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSFamilyCursive);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSFamilyFantasy);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSFamilyMonospace);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSFamilySansSerif);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSFamilySerif);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSWeightAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontCSSWidthAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontDescriptorTextStyleAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontFallbackOptionAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontGradeTrait);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontIgnoreLegibilityWeightAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontPaletteAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontPaletteColorsAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontPostScriptNameAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontReferenceURLAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontSizeCategoryAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontTrackAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUIFontDesignDefault);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUIFontDesignMonospaced);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUIFontDesignRounded);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUIFontDesignSerif);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUIFontDesignTrait);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUnscaledTrackingAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontUserInstalledAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightBlack);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightBold);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightHeavy);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightLight);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightMedium);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightRegular);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightSemibold);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightThin);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWeightUltraLight);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthCondensed);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthExpanded);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthExtraCompressed);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthExtraCondensed);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthExtraExpanded);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthSemiCondensed);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthSemiExpanded);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthStandard);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTFontWidthUltraCompressed);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleBody);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleCaption1);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleCaption2);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleFootnote);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleHeadline);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleShortBody);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleShortCaption1);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleShortFootnote);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleShortHeadline);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleShortSubhead);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleSubhead);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTallBody);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTitle0);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTitle1);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTitle2);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTitle3);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCTUIFontTextStyleTitle4);
}

TEST(SPIConstants, CoreVideo)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/CoreVideo.framework/CoreVideo";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCVPixelBufferPreferRealTimeCacheModeIfEveryoneDoesKey);
}

TEST(SPIConstants, DataDetectorsCore)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/DataDetectorsCore.framework/DataDetectorsCore";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderEmailKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderFlightInformationKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderGenericURLKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderHttpURLKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderMailURLKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderParsecSourceKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderSignatureBlockKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderTrackingNumberKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDBinderWebURLKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, DDScannerCopyResultsOptionsForPassiveUse);
}

TEST(SPIConstants, DataDetectorsUI)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/DataDetectorsUI.framework/DataDetectorsUI";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kDataDetectorsLeadingText);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kDataDetectorsReferenceDateKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kDataDetectorsTrailingText);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kDDContextMenuWantsPreviewKey);
}

TEST(SPIConstants, FrontBoardServices)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/FrontBoardServices.framework/FrontBoardServices";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, FBSActivateForEventOptionTypeBackgroundContentFetching);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, FBSOpenApplicationOptionKeyActivateForEvent);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, FBSOpenApplicationOptionKeyPayloadOptions);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, FBSOpenApplicationOptionKeyPayloadURL);
}

TEST(SPIConstants, GraphicsServices)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/GraphicsServices.framework/GraphicsServices";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kGSEventHardwareKeyboardAvailabilityChangedNotification);
}

TEST(SPIConstants, ImageIO)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/ImageIO.framework/ImageIO";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGImageSourceShouldPreferRGB32);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGImageSourceSkipMetadata);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCGImageSourceUseHardwareAcceleration);
}

TEST(SPIConstants, IOSurfaceAccelerator)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/IOSurfaceAccelerator.framework/IOSurfaceAccelerator";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kIOSurfaceAcceleratorUnwireSurfaceKey);
}

TEST(SPIConstants, libAccessibility)
{
    static constexpr auto imagePath = "/usr/lib/libAccessibility.dylib";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSAccessibilityPreferenceDomain);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSApplicationAccessibilityEnabledNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSDarkenSystemColorsEnabledNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSEnhanceTextLegibilityChangedNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSFullKeyboardAccessEnabledNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSIncreaseButtonLegibilityNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSInvertColorsEnabledNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kAXSReduceMotionChangedNotification);
}

TEST(SPIConstants, libxpc)
{
    static constexpr auto imagePath = "/usr/lib/system/libxpc.dylib";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, XPC_ACTIVITY_RANDOM_INITIAL_DELAY);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, XPC_ACTIVITY_REQUIRE_NETWORK_CONNECTIVITY);
}

TEST(SPIConstants, ManagedConfiguration)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/ManagedConfiguration.framework/ManagedConfiguration";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, MCFeatureDefinitionLookupAllowed);
}

TEST(SPIConstants, MediaExperience)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/MediaExperience.framework/MediaExperience";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, AVController_RouteDescriptionKey_AVAudioRouteName);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, AVController_RouteDescriptionKey_RouteCurrentlyPicked);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, AVController_RouteDescriptionKey_RouteName);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, AVSystemController_PIDToInheritApplicationStateFrom);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, AVSystemController_ServerConnectionDiedNotification);
}

TEST(SPIConstants, MediaRemote)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/MediaRemote.framework/MediaRemote";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoAlbum);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtist);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtworkData);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtworkDataHeight);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtworkDataWidth);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtworkIdentifier);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoArtworkMIMEType);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoDuration);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoElapsedTime);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoPlaybackRate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoTitle);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteNowPlayingInfoUniqueIdentifier);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteOptionPlaybackPosition);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMRMediaRemoteOptionSkipInterval);
}

TEST(SPIConstants, MediaToolbox)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/MediaToolbox.framework/MediaToolbox";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMTSupportNotification_ShouldPlayHDRVideoChanged);
}

TEST(SPIConstants, MobileKeyBag)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/MobileKeyBag.framework/MobileKeyBag";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kMobileKeyBagLockStatusNotifyToken);
}

TEST(SPIConstants, PassKitCore)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/PassKitCore.framework/PassKitCore";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, PKApplePayButtonDefaultCornerRadius);
}

TEST(SPIConstants, QuartzCore)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/QuartzCore.framework/QuartzCore";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAContentsFormatRGBA10XR);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAContextDisplayId);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAContextIgnoresHitTest);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAContextSecure);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorBurnBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorDodgeBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorHueRotate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorMatrix);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorMonochrome);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterColorSaturate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterDarkenBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterDifferenceBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterExclusionBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterGaussianBlur);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterHardLightBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterHueBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterInputColorMatrix);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterLightenBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterLuminosityBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterMultiplyBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterOverlayBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterPlusD);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterPlusL);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterSaturationBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterScreenBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterSoftLightBlendMode);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kCAFilterVibrantColorMatrix);
}

TEST(SPIConstants, QuickLook)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/QuickLook.framework/QuickLook";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kQLPreviewOptionPasswordKey);
}

TEST(SPIConstants, RunningBoardServices)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/RunningBoardServices.framework/RunningBoardServices";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, RBSProcessTimeLimitationNone);
}

TEST(SPIConstants, Security)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/Security.framework/Security";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSecCodeInfoUnique);
}

TEST(SPIConstants, SymptomAnalytics)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/Symptoms.framework/Frameworks/SymptomAnalytics.framework/SymptomAnalytics";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSymptomAnalyticsServiceDomainTrackingClearHistoryBundleIDs);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSymptomAnalyticsServiceDomainTrackingClearHistoryEndDate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSymptomAnalyticsServiceDomainTrackingClearHistoryKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSymptomAnalyticsServiceDomainTrackingClearHistoryStartDate);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kSymptomAnalyticsServiceEndpoint);
}

TEST(SPIConstants, TCC)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/TCC.framework/TCC";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kTCCServiceCamera);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kTCCServiceMicrophone);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kTCCServicePhotos);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kTCCServiceWebKitIntelligentTrackingPrevention);
}

TEST(SPIConstants, UIFoundation)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/UIFoundation.framework/UIFoundation";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSAuthorDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSBaseURLDocumentOption);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSCommentDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSCompanyDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSConvertedDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSCopyrightDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSCreationTimeDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSDisplayNameDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSEditorDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSGeneratorDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSKeywordsDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSModificationTimeDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSNoIndexDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSSubjectDocumentAttribute);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSTextEncodingNameDocumentOption);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSTextSizeMultiplierDocumentOption);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSTimeoutDocumentOption);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSWebPreferencesDocumentOption);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, NSWebResourceLoadDelegateDocumentOption);
}

TEST(SPIConstants, UIKit)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/UIKitCore.framework/UIKitCore";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _UISceneDidCompleteSystemSnapshotSequence);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _UISceneWillBeginSystemSnapshotSequence);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, _UIWindowSceneEnhancedWindowingModeChanged);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIBacklightLevelChangedNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIKeyboardPrivateDidRequestDismissalNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPresentationControllerDismissalTransitionDidEndCompletedKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPresentationControllerDismissalTransitionDidEndNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataAttachmentIndex);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataAttachmentList);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataAttachmentListIsContentManaged);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataDDContext);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataDDResult);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIPreviewDataLink);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UITextEffectsBeneathStatusBarWindowLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIWindowDidMoveToScreenNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIWindowDidRotateNotification);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIWindowNewScreenUserInfoKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, UIWindowWillRotateNotification);
}

TEST(SPIConstants, VideoToolbox)
{
    static constexpr auto imagePath = "/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderCapability_ChromaSubsampling);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderCapability_ColorDepth);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderCodecCapability_PerProfileSupport);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderCodecCapability_SupportedProfiles);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderProfileCapability_IsHardwareAccelerated);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderProfileCapability_MaxDecodeLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderProfileCapability_MaxHDRPlaybackLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDecoderProfileCapability_MaxPlaybackLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDolbyVisionDecoderCapability_IsHardwareAccelerated);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDolbyVisionDecoderCapability_SupportedLevels);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTDolbyVisionDecoderCapability_SupportedProfiles);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTHEVCDecoderCapability_PerProfileSupport);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTHEVCDecoderCapability_SupportedProfiles);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTHEVCDecoderProfileCapability_IsHardwareAccelerated);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTHEVCDecoderProfileCapability_MaxDecodeLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTHEVCDecoderProfileCapability_MaxPlaybackLevel);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTImageRotationPropertyKey_EnableHighSpeedTransfer);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTPixelTransferPropertyKey_EnableHardwareAcceleratedTransfer);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, kVTPixelTransferPropertyKey_EnableHighSpeedTransfer);
}

TEST(SPIConstants, WebPrivacy)
{
    static constexpr auto imagePath = "/System/Library/PrivateFrameworks/WebPrivacy.framework/WebPrivacy";
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, WPNotificationUserInfoResourceTypeKey);
    EXPECT_MATCHES_SYSTEM_VALUE(imagePath, WPResourceDataChangedNotificationName);
}

#undef EXPECT_MATCHES_SYSTEM_VALUE

} // namespace TestWebKitAPI

#endif // PLATFORM(COCOA)
