list(APPEND PAL_PUBLIC_HEADERS
    module.modulemap

    avfoundation/MediaTimeAVFoundation.h
    avfoundation/OutputContext.h
    avfoundation/OutputDevice.h

    cf/AudioToolboxSoftLink.h
    cf/CoreAudioExtras.h
    cf/CoreMediaSoftLink.h
    cf/CoreTextSoftLink.h
    cf/OTSVGTable.h
    cf/VideoToolboxSoftLink.h

    cg/CoreGraphicsSoftLink.h

    cocoa/ARKitSoftLink.h
    cocoa/AVFAudioSoftLink.h
    cocoa/AVFoundationSoftLink.h
    cocoa/AVKitSoftLink.h
    cocoa/AccessibilitySoftLink.h
    cocoa/AppSSOSoftLink.h
    cocoa/CompositorServicesSoftLink.h
    cocoa/ContactsSoftLink.h
    cocoa/CoreMLSoftLink.h
    cocoa/CoreMaterialSoftLink.h
    cocoa/CoreTelephonySoftLink.h
    cocoa/CryptoKitPrivateSoftLink.h
    cocoa/DataDetectorsCoreSoftLink.h
    cocoa/EnhancedSecurityCocoa.h
    cocoa/LinkPresentationSoftLink.h
    cocoa/LockdownModeCocoa.h
    cocoa/MediaToolboxSoftLink.h
    cocoa/NaturalLanguageSoftLink.h
    cocoa/OpenGLSoftLinkCocoa.h
    cocoa/PDFKitSoftLink.h
    cocoa/PassKitSoftLink.h
    cocoa/QuartzCoreSoftLink.h
    cocoa/RevealSoftLink.h
    cocoa/ScreenTimeSoftLink.h
    cocoa/SpeechSoftLink.h
    cocoa/TranslationUIServicesSoftLink.h
    cocoa/UsageTrackingSoftLink.h
    cocoa/VisionKitCoreSoftLink.h
    cocoa/VisionSoftLink.h
    cocoa/WebContentAnalysisSoftLink.h
    cocoa/WebContentRestrictionsSoftLink.h
    cocoa/WebPrivacySoftLink.h
    cocoa/WritingToolsUISoftLink.h

    crypto/CryptoAlgorithmAESGCMCocoa.h
    crypto/CryptoAlgorithmAESKWCocoaBridging.h
    crypto/CryptoAlgorithmEd25519CocoaBridging.h
    crypto/CryptoAlgorithmHKDFCocoaBridging.h
    crypto/CryptoAlgorithmHMACCocoaBridging.h
    crypto/CryptoAlgorithmX25519CocoaBridging.h
    crypto/CryptoEDKeyBridging.h
    crypto/PlatformECKey.h

    graphics/cocoa/WebAVContentKeyGrouping.h
    graphics/cocoa/WebAVContentKeyReportGroupExtras.h

    ios/AXRuntimeSoftLink.h
    ios/UIKitSoftLink.h

    mac/DataDetectorsSoftLink.h
    mac/LookupSoftLink.h
    mac/QuickLookUISoftLink.h
    mac/ScreenCaptureKitSoftLink.h

    spi/cf/CFNetworkConnectionCacheSPI.h
    spi/cf/CFNetworkSPI.h
    spi/cf/CFNotificationCenterSPI.h
    spi/cf/CFUtilitiesSPI.h
    spi/cf/CoreAudioSPI.h
    spi/cf/CoreMediaSPI.h
    spi/cf/CoreTextSPI.h
    spi/cf/CoreVideoSPI.h
    spi/cf/MediaAccessibilitySPI.h
    spi/cf/VideoToolboxSPI.h

    spi/cg/CoreGraphicsSPI.h
    spi/cg/ImageIOSPI.h

    spi/cocoa/ARKitSPI.h
    spi/cocoa/AVAssetWriterSPI.h
    spi/cocoa/AVFoundationSPI.h
    spi/cocoa/AVKitSPI.h
    spi/cocoa/AVStreamDataParserSPI.h
    spi/cocoa/AXSpeechManagerSPI.h
    spi/cocoa/AccessibilitySupportSPI.h
    spi/cocoa/AccessibilitySupportSoftLink.h
    spi/cocoa/AppSSOSPI.h
    spi/cocoa/AudioToolboxSPI.h
    spi/cocoa/AuthKitSPI.h
    spi/cocoa/CommonCryptoSPI.h
    spi/cocoa/CompositorServicesSPI.h
    spi/cocoa/ContactsSPI.h
    spi/cocoa/CoreCryptoSPI.h
    spi/cocoa/CoreMaterialSPI.h
    spi/cocoa/CoreMotionSPI.h
    spi/cocoa/CoreServicesSPI.h
    spi/cocoa/CoreTelephonySPI.h
    spi/cocoa/CryptoKitPrivateSPI.h
    spi/cocoa/DataDetectorsCoreDFASPI.h
    spi/cocoa/DataDetectorsCoreSPI.h
    spi/cocoa/FeatureFlagsSPI.h
    spi/cocoa/FilePortSPI.h
    spi/cocoa/FoundationSPI.h
    spi/cocoa/IOKitSPI.h
    spi/cocoa/IOPMLibSPI.h
    spi/cocoa/IOPSLibSPI.h
    spi/cocoa/LaunchServicesSPI.h
    spi/cocoa/LinkPresentationSPI.h
    spi/cocoa/MediaToolboxSPI.h
    spi/cocoa/MetalSPI.h
    spi/cocoa/NEFilterSourceSPI.h
    spi/cocoa/NSAccessibilitySPI.h
    spi/cocoa/NSAttributedStringSPI.h
    spi/cocoa/NSButtonCellSPI.h
    spi/cocoa/NSCalendarDateSPI.h
    spi/cocoa/NSExtensionSPI.h
    spi/cocoa/NSFileManagerSPI.h
    spi/cocoa/NSFileSizeFormatterSPI.h
    spi/cocoa/NSKeyedUnarchiverSPI.h
    spi/cocoa/NSProgressSPI.h
    spi/cocoa/NSStringSPI.h
    spi/cocoa/NSTouchBarSPI.h
    spi/cocoa/NSURLConnectionSPI.h
    spi/cocoa/NSURLDownloadSPI.h
    spi/cocoa/NSURLFileTypeMappingsSPI.h
    spi/cocoa/NSUserDefaultsSPI.h
    spi/cocoa/NSXPCConnectionSPI.h
    spi/cocoa/NetworkSPI.h
    spi/cocoa/NotifySPI.h
    spi/cocoa/PassKitInstallmentsSPI.h
    spi/cocoa/PassKitSPI.h
    spi/cocoa/QuartzCoreSPI.h
    spi/cocoa/RevealSPI.h
    spi/cocoa/SQLite3SPI.h
    spi/cocoa/SecKeyProxySPI.h
    spi/cocoa/ServersSPI.h
    spi/cocoa/SpeechSPI.h
    spi/cocoa/TCCSPI.h
    spi/cocoa/TranslationUIServicesSPI.h
    spi/cocoa/UIFoundationSPI.h
    spi/cocoa/URLFormattingSPI.h
    spi/cocoa/UniformTypeIdentifiersSPI.h
    spi/cocoa/VisionKitCoreSPI.h
    spi/cocoa/WebContentRestrictionsSPI.h
    spi/cocoa/WebFilterEvaluatorSPI.h
    spi/cocoa/WebPrivacySPI.h
    spi/cocoa/WritingToolsSPI.h
    spi/cocoa/WritingToolsUISPI.h
    spi/cocoa/pthreadSPI.h

    spi/ios/BrowserEngineKitSPI.h
    spi/ios/DataDetectorsUISPI.h
    spi/ios/DataDetectorsUISoftLink.h
    spi/ios/GraphicsServicesSPI.h
    spi/ios/MobileGestaltSPI.h
    spi/ios/UIKitSPI.h

    spi/mac/CoreUISPI.h
    spi/mac/DataDetectorsSPI.h
    spi/mac/HIServicesSPI.h
    spi/mac/HIToolboxSPI.h
    spi/mac/IOKitSPIMac.h
    spi/mac/LookupSPI.h
    spi/mac/MediaRemoteSPI.h
    spi/mac/NSAppearanceSPI.h
    spi/mac/NSApplicationSPI.h
    spi/mac/NSCellSPI.h
    spi/mac/NSColorSPI.h
    spi/mac/NSColorWellSPI.h
    spi/mac/NSEventSPI.h
    spi/mac/NSGraphicsSPI.h
    spi/mac/NSImageSPI.h
    spi/mac/NSImmediateActionGestureRecognizerSPI.h
    spi/mac/NSMenuSPI.h
    spi/mac/NSPasteboardSPI.h
    spi/mac/NSPopoverColorWellSPI.h
    spi/mac/NSPopoverSPI.h
    spi/mac/NSResponderSPI.h
    spi/mac/NSScrollViewSPI.h
    spi/mac/NSScrollerImpSPI.h
    spi/mac/NSScrollingInputFilterSPI.h
    spi/mac/NSScrollingMomentumCalculatorSPI.h
    spi/mac/NSSearchFieldCellSPI.h
    spi/mac/NSServicesRolloverButtonCellSPI.h
    spi/mac/NSSharingServicePickerSPI.h
    spi/mac/NSSharingServiceSPI.h
    spi/mac/NSSpellCheckerSPI.h
    spi/mac/NSTextFieldCellSPI.h
    spi/mac/NSTextFinderSPI.h
    spi/mac/NSTextInputContextSPI.h
    spi/mac/NSTextTableSPI.h
    spi/mac/NSUndoManagerSPI.h
    spi/mac/NSViewSPI.h
    spi/mac/NSWindowSPI.h
    spi/mac/PIPSPI.h
    spi/mac/PowerLogSPI.h
    spi/mac/QuarantineSPI.h
    spi/mac/QuickLookMacSPI.h
    spi/mac/TelephonyUtilitiesSPI.h

    system/cocoa/RegexHelper.h
    system/cocoa/SleepDisablerCocoa.h

    system/ios/UserInterfaceIdiom.h

    system/mac/DefaultSearchProvider.h
    system/mac/PopupMenu.h
    system/mac/SystemSleepListenerMac.h
    system/mac/WebPanel.h
)

list(APPEND PAL_UNIFIED_SOURCE_LIST_FILES
    "SourcesCocoa.txt"
)

list(APPEND PAL_PRIVATE_INCLUDE_DIRECTORIES
    "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source"
    "${PAL_DIR}/pal/avfoundation"
    "${PAL_DIR}/pal/cf"
    "${PAL_DIR}/pal/cocoa"
    "${PAL_DIR}/pal/spi/cf"
    "${PAL_DIR}/pal/spi/cg"
    "${PAL_DIR}/pal/spi/cocoa"
    "${PAL_DIR}/pal/spi/mac"
)


if (WEBKIT_SDK_IS_MACOS)

list(APPEND PAL_UNIFIED_SOURCE_LIST_FILES
    "SourcesMac.txt"
)

endif ()

if (WEBKIT_SDK_IS_IOS_FAMILY)


list(APPEND PAL_PUBLIC_HEADERS
    ios/AVSystemRoutingSoftLink.h
    ios/ManagedConfigurationSoftLink.h
    ios/QuickLookSoftLink.h
    ios/SystemStatusSoftLink.h

    spi/ios/AXRuntimeSPI.h
    spi/ios/BarcodeSupportSPI.h
    spi/ios/CelestialSPI.h
    spi/ios/CoreUISPI.h
    spi/ios/IOKitSPIIOS.h
    spi/ios/ManagedConfigurationSPI.h
    spi/ios/MediaPlayerSPI.h
    spi/ios/MobileKeyBagSPI.h
    spi/ios/OpenGLESSPI.h
    spi/ios/QuickLookSPI.h
    spi/ios/SBSStatusBarSPI.h
    spi/ios/SystemPreviewSPI.h

    system/ios/Device.h
)

list(APPEND PAL_SOURCES
    ios/AVSystemRoutingSoftLink.mm
    ios/AXRuntimeSoftLink.mm
    ios/ManagedConfigurationSoftLink.mm
    ios/QuickLookSoftLink.mm
    ios/SystemStatusSoftLink.mm
    ios/UIKitSoftLink.mm

    spi/ios/DataDetectorsUISoftLink.mm

    system/Sound.cpp

    system/ios/Device.cpp
    system/ios/SleepDisablerIOS.mm
    system/ios/UserInterfaceIdiom.mm

    text/KillRing.cpp
)

list(APPEND PAL_PRIVATE_INCLUDE_DIRECTORIES
    "${PAL_DIR}/pal/spi/ios"
    "${PAL_DIR}/pal/system/cocoa"
    "${PAL_DIR}/pal/system/ios"
)

target_compile_options(PAL PRIVATE ${WEBKIT_PRIVATE_FRAMEWORKS_COMPILE_FLAG})

endif ()
